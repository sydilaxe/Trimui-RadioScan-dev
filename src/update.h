/* Self-update (brickio's appupdate): RadioScan's release, its package (one build for the Brick, Brick Hammer and Brick
 * Pro), and the files that are the player's. */
#ifndef UPDATE_H
#define UPDATE_H

#include "appupdate.h"

/* the version for untagged builds; a release build gets its version from the release tag
 * (make VERSION=x.y.z, which passes -DRS_VERSION). The app offers any newer release. */
#ifndef RS_VERSION
#define RS_VERSION "1.1.1"
#endif

extern const UpdateApp rs_release;

#endif
