#!/usr/bin/env python3
"""Local stand-in for internet radio, for testing RadioScan without the internet.

Generates two MP3 test streams (speech-like and music-like), then serves them the way
Icecast/Shoutcast do: endless MP3 with ICY metadata, plus a redirect, a .pls playlist,
a fake radio-browser directory and (optionally) HTTPS with a throwaway CA.

  python3 tools/fake_icecast.py --port 8765 [--tls-port 8766 --certdir DIR]

Endpoints:  /speech.mp3  /music.mp3  /drop.mp3 (4 s, then drops)  /redirect  /list.pls  /json/stations/search?...
            /music.aac  /music.ogg  /music.opus  /plain (with ffmpeg on the path: AAC in ADTS with ICY metadata, and Ogg
            Vorbis and Ogg Opus without, as Icecast serves them; looped, so each loop is a new chained Ogg stream)
            /hls/master.m3u8 (variants: picks /hls/aac.m3u8)  /hls/aac.m3u8 /hls/mp3.m3u8 (live, MPEG-TS)
            /hls/packed.m3u8 (live, packed AAC with ID3)  /hls/enc.m3u8 (live, TS, AES-128)  /hls/vod.m3u8 (ENDLIST)
            /hls/long.m3u8 (live, a list over 16 KB; /hls/long-start says if play began at its live end)
            /hls/stats ("<requests> <connections>": HLS is served with keep-alive, every other path closes)
"""
import argparse
import json
import math
import os
import socketserver
import ssl
import subprocess
import threading
import shutil
import tempfile
import time
from http.server import BaseHTTPRequestHandler

import lameenc
import numpy as np

SR = 44100


def encode(sig):
    enc = lameenc.Encoder()
    enc.set_bit_rate(128)
    enc.set_in_sample_rate(SR)
    enc.set_channels(2)
    enc.set_quality(5)
    pcm = np.clip(sig * 32767, -32768, 32767).astype(np.int16)
    st = np.repeat(pcm[:, None], 2, axis=1).reshape(-1)
    return enc.encode(st.tobytes()) + enc.flush()


CTYPES = {"mp3": "audio/mpeg", "aac": "audio/aac", "ogg": "application/ogg", "opus": "audio/ogg"}


def encode_ffmpeg(sig, ext):
    """AAC, Ogg Vorbis or Ogg Opus through ffmpeg, or None without it."""
    if not shutil.which("ffmpeg"):
        return None
    codec = {"aac": ["-c:a", "aac", "-b:a", "96k", "-f", "adts"], "ogg": ["-c:a", "libvorbis", "-q:a", "3", "-f", "ogg"],
             "opus": ["-c:a", "libopus", "-b:a", "96k", "-f", "ogg"]}[ext]
    pcm = np.clip(sig * 32767, -32768, 32767).astype(np.int16)
    st = np.repeat(pcm[:, None], 2, axis=1).reshape(-1)
    with tempfile.TemporaryDirectory() as d:
        out = os.path.join(d, "out." + ext)
        subprocess.run(["ffmpeg", "-hide_banner", "-loglevel", "error", "-y", "-f", "s16le", "-ar", str(SR), "-ac", "2",
                        "-i", "-", *codec, out], input=st.tobytes(), check=True)
        with open(out, "rb") as f:
            return f.read()


def speech_like(seconds=30, seed=1):
    """Syllable bursts (~4/s) of a glottal pulse train through moving formants, with pauses and fricatives."""
    rng = np.random.default_rng(seed)
    n = SR * seconds
    out = np.zeros(n)
    t = 0
    while t < n:
        if rng.random() < 0.15:          # pause between phrases
            t += int(SR * rng.uniform(0.25, 0.6))
            continue
        dur = int(SR * rng.uniform(0.12, 0.25))
        seg = np.arange(dur) / SR
        f0 = rng.uniform(100, 180)
        src = (np.sin(2 * np.pi * f0 * seg) > 0.97).astype(float)  # pulse train
        if rng.random() < 0.3:          # fricative
            src = rng.normal(0, 0.3, dur)
        y = np.zeros(dur)
        for fc in (rng.uniform(300, 800), rng.uniform(900, 2200), rng.uniform(2400, 3200)):
            y += np.sin(2 * np.pi * fc * seg) * np.convolve(src, np.ones(20) / 20, "same")
        env = np.sin(np.pi * np.arange(dur) / dur) ** 2
        end = min(n, t + dur)
        out[t:end] += (y * env)[: end - t]
        t += dur + int(SR * rng.uniform(0.02, 0.08))
    return 0.5 * out / (np.max(np.abs(out)) + 1e-9)


def music_like(seconds=30):
    """Sustained chords with a steady pulse: dense, low-gap material."""
    n = SR * seconds
    t = np.arange(n) / SR
    chords = [(220, 277, 330), (196, 247, 294), (175, 220, 262), (165, 208, 247)]
    out = np.zeros(n)
    for i, ch in enumerate(chords * (seconds // 8 + 1)):
        a, b = int(i * 2 * SR), min(n, int((i + 1) * 2 * SR))
        if a >= n:
            break
        for f in ch:
            out[a:b] += np.sin(2 * np.pi * f * t[a:b]) + 0.3 * np.sin(4 * np.pi * f * t[a:b])
    beat = (np.sin(2 * np.pi * 2 * t) > 0.9) * np.sin(2 * np.pi * 60 * t)  # kick-ish pulse
    out = out / 6 + 0.4 * beat + 0.02 * np.random.default_rng(2).normal(size=n)
    return 0.6 * out / np.max(np.abs(out))


STREAMS = {}
META_INT = 16000

# ---------------------------------------------------------------- HLS: a live window of 2 s segments
SEG_SEC = 2
HLS_T0 = time.time()
HLS_KEY = bytes(range(16))


def crc32_mpeg(data):
    crc = 0xFFFFFFFF
    for b in data:
        crc ^= b << 24
        for _ in range(8):
            crc = ((crc << 1) ^ 0x04C11DB7) & 0xFFFFFFFF if crc & 0x80000000 else (crc << 1) & 0xFFFFFFFF
    return crc


def ts_packet(pid, payload, pusi, cc):
    """one 188-byte packet; a short payload is padded with adaptation-field stuffing"""
    short = len(payload) < 184
    head = bytes([0x47, (0x40 if pusi else 0) | (pid >> 8), pid & 0xFF, (0x30 if short else 0x10) | (cc & 15)])
    if not short:
        return head + payload[:184]
    af_len = 183 - len(payload)
    return head + bytes([af_len]) + (b"\x00" + b"\xff" * (af_len - 1) if af_len > 0 else b"") + payload


def psi(table):
    sec = table + crc32_mpeg(table).to_bytes(4, "big")
    return b"\x00" + sec + b"\xff" * (183 - len(sec))


def ts_segment(audio, stream_type, k):
    pat = psi(bytes([0x00, 0xB0, 0x0D, 0x00, 0x01, 0xC1, 0x00, 0x00, 0x00, 0x01, 0xE1, 0x00]))
    pmt = psi(bytes([0x02, 0xB0, 0x12, 0x00, 0x01, 0xC1, 0x00, 0x00, 0xE1, 0x01, 0xF0, 0x00,
                     stream_type, 0xE1, 0x01, 0xF0, 0x00]))
    out = ts_packet(0, pat, True, k) + ts_packet(0x100, pmt, True, k)
    cc = 0
    for i in range(0, len(audio), 2000):
        part = audio[i:i + 2000]
        pts = (k * SEG_SEC * 90000 + i) & 0x1FFFFFFFF
        ptsb = bytes([0x21 | ((pts >> 29) & 0x0E), (pts >> 22) & 0xFF, 0x01 | ((pts >> 14) & 0xFE), (pts >> 7) & 0xFF,
                      0x01 | ((pts << 1) & 0xFE)])
        pes = b"\x00\x00\x01\xC0" + (len(part) + 8).to_bytes(2, "big") + b"\x80\x80\x05" + ptsb + part
        first = True
        while pes:
            out += ts_packet(0x101, pes[:184], first, cc)
            pes, first, cc = pes[184:], False, cc + 1
    return out


def seg_audio(name, k):
    data = STREAMS[name]
    n = (128000 if name.endswith("mp3") else 96000) // 8 * SEG_SEC
    a = (k * n) % len(data)
    part = data[a:a + n]
    return part + data[: n - len(part)]


def hls_live_seq():
    return 100 + int((time.time() - HLS_T0) / SEG_SEC)


LONG_FIRST = []  # /hls/long.m3u8: the first segment asked for, and how far it was from the live end


def hls_body(path):
    """(body bytes, content type) for /hls/..., or None"""
    kinds = {"aac": "music.aac", "mp3": "music.mp3", "packed": "music.aac", "enc": "music.aac", "long": "music.aac"}
    if path == "/hls/long-start":  # "live" if the player started near the live end of the long list
        if not LONG_FIRST:
            return b"none", "text/plain"
        return (b"live" if LONG_FIRST[0] <= 4 else f"behind {LONG_FIRST[0]}".encode()), "text/plain"
    if path == "/hls/master.m3u8":
        return ("#EXTM3U\n"
                '#EXT-X-STREAM-INF:BANDWIDTH=48000,CODECS="mp4a.40.5"\nlo/aac.m3u8\n'
                '#EXT-X-STREAM-INF:BANDWIDTH=130000,CODECS="avc1.4d401f,mp4a.40.2",RESOLUTION=640x360\nvideo.m3u8\n'
                '#EXT-X-STREAM-INF:BANDWIDTH=128000,CODECS="mp4a.40.2"\naac.m3u8?token=1\n').encode(), "application/vnd.apple.mpegurl"
    if path == "/hls/vod.m3u8":
        body = "#EXTM3U\n#EXT-X-TARGETDURATION:2\n#EXT-X-MEDIA-SEQUENCE:0\n"
        for k in range(3):
            body += f"#EXTINF:2.0,\nmp3/{k}.ts\n"
        return (body + "#EXT-X-ENDLIST\n").encode(), "application/vnd.apple.mpegurl"
    parts = path.split("/")
    if len(parts) == 3 and parts[2].endswith(".m3u8") and parts[2][:-5] in kinds:
        kind = parts[2][:-5]
        if kinds[kind] not in STREAMS:
            return None
        now = hls_live_seq()
        back = 1200 if kind == "long" else 4  # long: 40 minutes of segments, a list over 16 KB
        body = f"#EXTM3U\n#EXT-X-VERSION:3\n#EXT-X-TARGETDURATION:{SEG_SEC}\n#EXT-X-MEDIA-SEQUENCE:{now - back}\n"
        if kind == "enc":
            body += '#EXT-X-KEY:METHOD=AES-128,URI="/hls/key"\n'
        for k in range(now - back, now + 1):
            body += f"#EXTINF:{SEG_SEC}.0,\n{kind}/{k}.{'aac' if kind == 'packed' else 'ts'}\n"
        return body.encode(), "application/vnd.apple.mpegurl"
    if path == "/hls/key":
        return HLS_KEY, "application/octet-stream"
    if len(parts) == 4 and parts[2] in kinds and kinds[parts[2]] in STREAMS:
        kind, k = parts[2], int(parts[3].split(".")[0])
        if kind == "long" and not LONG_FIRST:
            LONG_FIRST.append(hls_live_seq() - k)
        audio = seg_audio(kinds[kind], k)
        if kind == "packed":
            tag = b"com.apple.streaming.transportStreamTimestamp\x00" + (k * SEG_SEC * 90000).to_bytes(8, "big")
            frame = b"PRIV" + len(tag).to_bytes(4, "big") + b"\x00\x00" + tag
            return b"ID3\x04\x00\x00" + bytes([0, 0, 0, len(frame)]) + frame + audio, "audio/aac"
        seg = ts_segment(audio, 0x03 if kind == "mp3" else 0x0F, k)
        if kind == "enc":
            iv = k.to_bytes(16, "big")
            seg = subprocess.run(["openssl", "enc", "-aes-128-cbc", "-K", HLS_KEY.hex(), "-iv", iv.hex()], input=seg,
                                 capture_output=True, check=True).stdout
        return seg, "video/mp2t"
    return None


HLS_SEEN = {"requests": 0, "conns": set()}
CONN_NO, CONN_LOCK = [0], threading.Lock()  # /hls/stats: how many HLS requests came over how many connections


class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"  # kept open for /hls/ (keep-alive); every other reply closes the connection

    def log_message(self, *a):
        pass

    def setup(self):  # each connection numbered, for /hls/stats
        super().setup()
        with CONN_LOCK:
            CONN_NO[0] += 1
            self.conn_no = CONN_NO[0]

    def send_body(self, body, ctype):
        self.send_response(200)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        path = self.path.split("?")[0]
        if not path.startswith("/hls/"):
            self.close_connection = True
        if path == "/hls/stats":
            self.send_body(f"{HLS_SEEN['requests']} {len(HLS_SEEN['conns'])}\n".encode(), "text/plain")
            return
        if path.startswith("/hls/") and path != "/hls/long-start":
            HLS_SEEN["requests"] += 1
            HLS_SEEN["conns"].add(self.conn_no)
        if path == "/redirect":
            self.send_response(302)
            self.send_header("Location", "/music.mp3")
            self.end_headers()
            return
        if path == "/list.pls":
            host = self.headers.get("Host")
            body = f"[playlist]\nNumberOfEntries=1\nFile1=http://{host}/speech.mp3\nTitle1=Speech\n".encode()
            self.send_body(body, "audio/x-scpls")
            return
        if path.startswith("/hls/"):
            got = hls_body(path)
            if not got:
                self.send_error(404)
                return
            self.send_body(*got)
            return
        if path.startswith("/json/stations/search"):
            host = self.headers.get("Host")
            data = [
                {"name": "Fake Talk é", "url": "x", "url_resolved": f"http://{host}/speech.mp3", "codec": "MP3",
                 "bitrate": 128, "tags": "talk,news", "countrycode": "NZ"},
                {"name": "Fake Music", "url_resolved": f"http://{host}/music.mp3", "codec": "MP3", "bitrate": 128,
                 "tags": "ambient", "countrycode": "IS", "votes": 3, "geo": {"lat": 1.5}},
                {"name": "Fake AAC", "url_resolved": f"http://{host}/music.aac", "codec": "AAC", "bitrate": 96},
                {"name": "FLAC skip", "url_resolved": f"http://{host}/x.flac", "codec": "FLAC", "bitrate": 900},
            ]
            body = json.dumps(data).encode()
            self.send_response(200)
            self.send_header("Content-Type", "application/json")
            self.send_header("Transfer-Encoding", "chunked")
            self.end_headers()
            for i in range(0, len(body), 100):  # chunked, to exercise the decoder
                part = body[i:i + 100]
                self.wfile.write(b"%x\r\n" % len(part) + part + b"\r\n")
            self.wfile.write(b"0\r\n\r\n")
            return
        if path == "/drop.mp3":  # plays 4 s of music, then the connection drops: RadioScan reconnects
            self.send_response(200)
            self.send_header("Content-Type", "audio/mpeg")
            self.end_headers()
            data = STREAMS["music.mp3"]
            try:
                self.wfile.write(data[: 128000 // 8 * 4])
            except (BrokenPipeError, ConnectionResetError):
                pass
            return
        name = path.strip("/")
        if name not in STREAMS:
            self.send_error(404)
            return
        ext = name.rsplit(".", 1)[-1]
        icy = self.headers.get("Icy-MetaData") == "1" and ext in ("mp3", "aac")
        self.send_response(200)
        self.send_header("Content-Type", CTYPES.get(ext, "audio/mpeg"))  # /plain: AAC sent as audio/mpeg
        self.send_header("icy-name", name)
        self.send_header("icy-br", "128")
        if icy:
            self.send_header("icy-metaint", str(META_INT))
        self.end_headers()
        data = STREAMS[name]
        pos, until, song = 0, META_INT, 0
        bytes_per_sec = 128000 // 8
        start = time.time()
        sent = 0
        try:
            while True:
                n = min(4096, until if icy else 4096)
                chunk = data[pos:pos + n]
                if len(chunk) < n:
                    chunk += data[: n - len(chunk)]
                pos = (pos + n) % len(data)
                self.wfile.write(chunk)
                sent += n
                if icy:
                    until -= n
                    if until == 0:
                        song += 1
                        meta = f"StreamTitle='{name} test tone {song}';".encode()
                        pad = (16 - len(meta) % 16) % 16
                        meta += b"\0" * pad
                        self.wfile.write(bytes([len(meta) // 16]) + meta)
                        until = META_INT
                # pace a little faster than real time after a 3 s burst, like real servers
                ahead = sent / bytes_per_sec - (time.time() - start) - 3
                if ahead > 0:
                    time.sleep(min(ahead, 0.2))
        except (BrokenPipeError, ConnectionResetError):
            pass


class Server(socketserver.ThreadingMixIn, socketserver.TCPServer):
    allow_reuse_address = True
    daemon_threads = True


def make_certs(d):
    os.makedirs(d, exist_ok=True)
    run = lambda *a: subprocess.run(a, check=True, capture_output=True)
    run("openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-keyout", f"{d}/ca.key", "-out", f"{d}/ca.pem",
        "-days", "2", "-subj", "/CN=RadioScan Test CA")
    run("openssl", "req", "-newkey", "rsa:2048", "-nodes", "-keyout", f"{d}/srv.key", "-out", f"{d}/srv.csr",
        "-subj", "/CN=localhost")
    with open(f"{d}/ext.cnf", "w") as f:
        f.write("subjectAltName=DNS:localhost\n")
    run("openssl", "x509", "-req", "-in", f"{d}/srv.csr", "-CA", f"{d}/ca.pem", "-CAkey", f"{d}/ca.key",
        "-CAcreateserial", "-out", f"{d}/srv.pem", "-days", "2", "-extfile", f"{d}/ext.cnf")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", type=int, default=8765)
    ap.add_argument("--tls-port", type=int, default=0)
    ap.add_argument("--certdir", default="/tmp/radioscan-certs")
    a = ap.parse_args()
    STREAMS["speech.mp3"] = encode(speech_like())
    STREAMS["music.mp3"] = encode(music_like())
    for ext in ("aac", "ogg", "opus"):
        data = encode_ffmpeg(music_like(10), ext)
        if data:
            STREAMS["music." + ext] = data
    if "music.aac" in STREAMS:  # a URL that says nothing, from a server that says MP3: RadioScan has to hear it's AAC
        STREAMS["plain"] = STREAMS["music.aac"]
    srv = Server(("127.0.0.1", a.port), Handler)
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    if a.tls_port:
        make_certs(a.certdir)
        tls = Server(("127.0.0.1", a.tls_port), Handler)
        ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        ctx.load_cert_chain(f"{a.certdir}/srv.pem", f"{a.certdir}/srv.key")
        tls.socket = ctx.wrap_socket(tls.socket, server_side=True)
        threading.Thread(target=tls.serve_forever, daemon=True).start()
    print("ready", flush=True)
    while True:
        time.sleep(3600)


if __name__ == "__main__":
    main()
