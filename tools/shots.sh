#!/bin/sh
# shots.sh — render every gallery scene to small PNGs for review
#   sh src/fe-mayag/shots.sh [OUTDIR] [DPI]
set -e
here=$(cd "$(dirname "$0")" && pwd)
bin=${ircpp_GALLERY:-$here/../build/ircpp-gallery}
out=${1:-/tmp/ircpp}
dpi=${2:-2}
mkdir -p "$out"
"$bin" --all "$out" --dpi "$dpi"
# mayag writes uncompressed PNGs; recompress them when Pillow is around
py=${PYTHON:-python3}
"$py" - "$out" <<'EOF' 2>/dev/null || true
import sys, glob
from PIL import Image
for f in glob.glob(sys.argv[1] + "/*.png"):
    Image.open(f).convert("RGB").save(f, optimize=True)
EOF
