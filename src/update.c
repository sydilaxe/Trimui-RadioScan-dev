#include "update.h"

#include <string.h>

/* the settings, the log, the audio choices, the routing, the MIDI map, the scenes, the
 * pads, the recordings, the stations added, and the station list once there is one (a first install gets the package's) */
static int mine(const char *rel, int exists)
{
    return !strcmp(rel, "settings.cfg") || !strcmp(rel, "log.txt") || !strcmp(rel, "audio.txt") ||
           !strcmp(rel, "routing.txt") || !strcmp(rel, "midimap.txt") || !strcmp(rel, "scenes.txt") ||
           !strcmp(rel, "stations-added.txt") || !strncmp(rel, "pads/", 5) || !strncmp(rel, "rec/", 4) ||
           (!strcmp(rel, "stations.txt") && exists);
}

const UpdateApp rs_release = {
    .repo = "sydilaxe/Trimui-RadioScan-dev",
    .version = RS_VERSION,
    .asset = "RadioScan-mustardos.muxapp",
    .folder = "RadioScan/",
    .binary = "radioscan",
    .api_env = "RS_UPDATE_API",
    .mine = mine,
};
