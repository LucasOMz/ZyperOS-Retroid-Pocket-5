#!/bin/sh
# What the Doom core leaves in Diatom after a game: ten starts of Freedoom's
# first demo (mk/core-init-leak-check.sh). The core built before
# mk/patches/prboom-draw-tables.patch fails it: 2 MB a start.
#
#   sh mk/prboom-check.sh core.so
#
# mk/build-small-cores.sh runs it on the core it builds. The game is DOOM_WAD,
# or the freedoom1.wad of vendor/starter; with neither it says so and passes,
# since the script has already held the core to its sha256.
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
SO=${1:?usage: $0 core.so}
WAD=${DOOM_WAD:-$ROOT/vendor/starter/Doom/freedoom1.wad}
[ -f "$WAD" ] || { echo "  prboom: no WAD to play (DOOM_WAD), what it leaves is not checked"; exit 0; }
exec sh "$ROOT/mk/core-init-leak-check.sh" "$SO" "$WAD"
