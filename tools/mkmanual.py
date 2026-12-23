#!/usr/bin/env python3
"""RadioScan's manual as a PDF, made from README.md (and docs/MIDI.md) so it says what the README says.

  python3 tools/mkmanual.py [--version 1.2.3] [--out build/RadioScan-manual.pdf]

The README's sections for players go in (what it is, the screen, installing, the controls, MIDI, the link, live
input, routing, Wi-Fi sync, clock out, settings, logs, limitations, credits, license), with the MIDI chart after
them; the ones for building and testing the app stay out. It is laid out as HTML and printed to PDF by headless
Chrome or Chromium ($CHROME, else the first one found). Needs: pip install markdown.
"""
import argparse
import datetime
import html
import os
import re
import shutil
import subprocess
import sys
import tempfile

import markdown

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
REPO = "https://github.com/sydilaxe/Trimui-RadioScan-dev"
# the README's top-level sections left out: they are for building and changing the app, not playing it
LEAVE_OUT = {"Building", "Performance", "Fidelity and headroom", "No clicks"}


def version_from_source():
    with open(os.path.join(ROOT, "src", "update.h")) as f:
        m = re.search(r'#define RS_VERSION "([^"]+)"', f.read())
    return m.group(1) if m else "?"


def sections(text):
    """the README split at its "## " headings: [(title, text)], the part before the first one titled ''"""
    out, title, cur, fence = [], "", [], False
    for line in text.splitlines(keepends=True):
        if line.startswith("```"):
            fence = not fence
        if not fence and line.startswith("## "):
            out.append((title, "".join(cur)))
            title, cur = line[3:].strip(), []
        cur.append(line)
    out.append((title, "".join(cur)))
    return out


def slug(title):
    """GitHub's anchor for a heading, so the README's own links work in the PDF"""
    t = re.sub(r"<[^>]+>", "", title).strip().lower()
    t = re.sub(r"[^\w\- ]", "", t)
    return t.replace(" ", "-")


LIST = re.compile(r"^(\s*)([-*+]|\d+\.) ")


def gfm_lists(md):
    """GitHub's lists as python-markdown reads them: a list may start right under a paragraph (a blank line goes in
    before it), and inside a list everything is indented two spaces a level (made four)"""
    out, prev, fence, in_list = [], "", False, False
    for line in md.split("\n"):
        if line.startswith("```"):
            fence = not fence
        item = not fence and LIST.match(line)
        if item and prev.strip() and not LIST.match(prev):
            out.append("")  # after a paragraph (or an item's paragraph), else it would be read as more of it
        if item:
            in_list = True
        elif in_list and line.strip() and not line.startswith(" ") and not item:
            in_list = False  # a line at the margin that isn't an item: the list has ended
        if in_list and line.strip():
            n = len(line) - len(line.lstrip(" "))
            line = " " * (n * 2) + line[n:]
        out.append(line)
        prev = line
    return "\n".join(out)


def fix_links(md):
    """the README's links that only work on GitHub, made whole"""
    md = md.replace("../../releases", REPO + "/releases")
    md = re.sub(r"\]\((?!https?:|#|mailto:)(docs/[^)]+\.md)\)", lambda m: "](%s/blob/main/%s)" % (REPO, m.group(1)), md)
    md = re.sub(r"\]\((?!https?:|#|mailto:|docs/)([^)]+)\)", lambda m: "](%s/blob/main/%s)" % (REPO, m.group(1)), md)
    return md


def find_chrome():
    for c in [os.environ.get("CHROME"), "google-chrome", "google-chrome-stable", "chromium", "chromium-browser",
              "/opt/pw-browsers/chromium-1243/chrome-linux64/chrome"]:
        if c and (shutil.which(c) or os.path.isfile(c)):
            return shutil.which(c) or c
    for d in sorted(os.listdir("/opt/pw-browsers")) if os.path.isdir("/opt/pw-browsers") else []:
        for sub in ("chrome-linux64/chrome", "chrome-linux/chrome"):
            p = os.path.join("/opt/pw-browsers", d, sub)
            if os.path.isfile(p):
                return p
    sys.exit("mkmanual: no Chrome or Chromium found (set CHROME)")


CSS = """
@page { size: A4; margin: 18mm 16mm 20mm 16mm;
        @bottom-center { content: "RadioScan " var(--v) "  ·  " counter(page); font: 9pt sans-serif; color: #777; } }
@page :first { @bottom-center { content: none; } }
:root { --v: ""; }
body { font: 10.5pt/1.45 "DejaVu Sans", "Liberation Sans", Arial, sans-serif; color: #1a1a1a; }
.cover { height: 250mm; display: flex; flex-direction: column; justify-content: center; page-break-after: always; }
.cover h1 { font-size: 40pt; margin: 0; border: 0; }
.cover .sub { font-size: 15pt; color: #444; margin-top: 6mm; }
.cover .ver { font-size: 12pt; color: #666; margin-top: 14mm; }
.cover img { width: 120mm; margin-top: 12mm; border: 1px solid #ccc; }
nav.toc { page-break-after: always; }
nav.toc h2 { border: 0; }
nav.toc ul { list-style: none; padding-left: 0; }
nav.toc ul ul { padding-left: 6mm; font-size: 9.5pt; }
nav.toc a { color: #1a1a1a; text-decoration: none; }
h1 { font-size: 22pt; border-bottom: 2px solid #333; padding-bottom: 2mm; }
h2 { font-size: 16pt; border-bottom: 1px solid #999; padding-bottom: 1mm; margin-top: 9mm; page-break-after: avoid; }
h2.chapter { page-break-before: always; margin-top: 0; }
h3 { font-size: 12.5pt; margin-top: 6mm; page-break-after: avoid; }
table { border-collapse: collapse; width: 100%; margin: 3mm 0; font-size: 9.2pt; page-break-inside: auto; }
tr { page-break-inside: avoid; }
th, td { border: 1px solid #bbb; padding: 1.2mm 2mm; vertical-align: top; text-align: left; }
th { background: #eee; }
code { font: 9pt "DejaVu Sans Mono", monospace; background: #f3f3f3; padding: 0 1px; }
pre { background: #f3f3f3; padding: 2.5mm; font-size: 8.6pt; white-space: pre-wrap; page-break-inside: avoid; }
pre code { background: none; }
img { max-width: 100%; }
td img { width: 100%; }
a { color: #0b57a3; }
"""


def build(version, out):
    with open(os.path.join(ROOT, "README.md")) as f:
        readme = f.read()
    secs = sections(readme)
    intro = secs[0][1]
    intro = re.sub(r"^# RadioScan\s*\n", "", intro)
    intro = re.sub(r"\*\*Latest release:\*\*.*?\n\n", "", intro, flags=re.S)  # the PDF is that release's
    body = ["## About RadioScan\n\n" + intro]
    for title, text in secs[1:]:
        if title not in LEAVE_OUT:
            body.append(text)
    with open(os.path.join(ROOT, "docs", "MIDI.md")) as f:
        midi = f.read()
    midi = re.sub(r"^# .*\n", "## MIDI implementation chart\n", midi, count=1)
    midi = re.sub(r"^## (?!MIDI implementation chart)", "### ", midi, flags=re.M)
    body.append(midi)
    md = gfm_lists(fix_links("\n\n".join(body)))

    conv = markdown.Markdown(extensions=["tables", "fenced_code", "toc", "sane_lists"],
                             extension_configs={"toc": {"slugify": lambda v, sep: slug(v), "toc_depth": "2-3"}})
    content = conv.convert(md)
    content = content.replace("<h2 ", '<h2 class="chapter" ', 1)
    content = re.sub(r"<h2 (?=id=)", '<h2 class="chapter" ', content)
    # links to sections left out (building, testing) point at the README instead
    ids = set(re.findall(r'id="([^"]+)"', content))
    content = re.sub(r'href="#([^"]+)"', lambda m: m.group(0) if m.group(1) in ids else 'href="%s#%s"' % (REPO, m.group(1)), content)

    toc = conv.toc.replace('<div class="toc">', '<nav class="toc"><h2>Contents</h2>').replace("</div>", "</nav>")
    today = datetime.date.today().isoformat()
    page = """<!DOCTYPE html><html><head><meta charset="utf-8"><title>RadioScan %(v)s manual</title>
<style>%(css)s :root { --v: "%(v)s"; }</style></head><body>
<section class="cover"><h1>RadioScan</h1>
<div class="sub">An internet-radio synthesizer for the TrimUI Brick, Brick Hammer and Brick Pro (MustardOS)</div>
<div class="ver">Manual for version %(v)s · %(d)s</div>
<img src="docs/play.png" alt="PLAY"></section>
%(toc)s
%(content)s
</body></html>""" % {"v": html.escape(version), "d": today, "css": CSS, "toc": toc, "content": content}

    os.makedirs(os.path.dirname(os.path.abspath(out)), exist_ok=True)
    with tempfile.NamedTemporaryFile("w", suffix=".html", dir=ROOT, delete=False) as f:
        f.write(page)
        page_path = f.name
    try:
        chrome = find_chrome()
        subprocess.run([chrome, "--headless", "--no-sandbox", "--disable-gpu", "--no-pdf-header-footer",
                        "--disable-background-networking", "--disable-component-update", "--no-first-run",
                        "--allow-file-access-from-files", "--print-to-pdf=" + os.path.abspath(out),
                        "file://" + page_path], check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                       timeout=180)
    finally:
        if os.environ.get("MKMANUAL_KEEP_HTML"):
            shutil.copy(page_path, os.path.splitext(out)[0] + ".html")
        os.unlink(page_path)
    if not os.path.isfile(out) or os.path.getsize(out) < 20000:
        sys.exit("mkmanual: %s wasn't made" % out)
    print("mkmanual: %s (%d KB, version %s)" % (out, os.path.getsize(out) // 1024, version))


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("--version", default="")
    ap.add_argument("--out", default=os.path.join(ROOT, "build", "RadioScan-manual.pdf"))
    a = ap.parse_args()
    build(a.version or version_from_source(), a.out)
