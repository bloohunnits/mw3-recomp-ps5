#!/usr/bin/env bash
# MW3 Recomp for PS5: builds the app folder, in one step.
#
#   ./build.sh                       uses the .iso in the disc/ folder
#   ./build.sh /path/to/mw3.iso      or a disc image anywhere
#   ./build.sh /path/to/folder       or a folder with the unpacked disc (default.xex is in it)
#
# Needs Docker. The result is out/PPSA99134: copy that folder to your PS5. Nothing in it comes from your disc.
# JOBS=4 ./build.sh uses fewer processor cores.
set -euo pipefail
repo=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
full() { (cd -- "$(dirname -- "$1")" && printf '%s/%s\n' "$PWD" "$(basename -- "$1")"); }
stop() { echo "$*" >&2; exit 2; }
iso=
while [ $# -gt 0 ]; do
  case $1 in
    -h|--help) sed -n '2,9p' "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'; exit;;
    -*) stop "unknown option $1";;
    *) iso=$1; shift;;
  esac
done
if [ -z "$iso" ]; then
  for f in "$repo"/disc/*.iso "$repo"/disc/*.ISO; do [ -f "$f" ] && iso=$f && break; done
  [ -n "$iso" ] || stop "No disc image found. Put the .iso of your own disc in the disc/ folder, or run: ./build.sh /path/to/mw3.iso"
fi
[ -f "$iso" ] || [ -f "$iso/default.xex" ] || stop "no disc image, or folder with default.xex, at: $iso"
[ -f "$repo/clang/ps5-clang.zip" ] || stop "clang/ps5-clang.zip is missing. clang/README.txt says where to get it."
command -v docker >/dev/null || stop "Docker was not found. Install Docker Desktop (Windows, Mac) or Docker Engine (Linux) first."
docker info >/dev/null 2>&1 || stop "Docker is installed but not running. Start it and try again."
memory=$(docker info --format '{{.MemTotal}}')
[ "$memory" -ge 7500000000 ] || stop "Docker has less than 8 GB of memory. Raise it in Docker's settings, then try again."
image=mw3-recomp-ps5-builder:$(cksum < "$repo/docker/Dockerfile" | cut -d' ' -f1); volume=mw3-recomp-ps5-work; out=$repo/out   # the tools are made again when their list changes
mkdir -p "$out"
echo "Disc: $iso"
docker image inspect "$image" >/dev/null 2>&1 || { echo "== Tools (only the first time, downloads about 1 GB)"; docker build -q -t "$image" "$repo/docker" >/dev/null; }
at=/disc.iso; [ -f "$iso" ] || at=/disc
docker run --rm -v "$repo":/repo:ro -v "$(full "$iso")":$at:ro -v "$volume":/work -v "$out":/out -e OWNER="$(id -u):$(id -g)" -e JOBS="${JOBS:-}" "$image" \
  bash -c '[ -f /repo/tools/build.sh ] || { echo "Docker cannot see this folder. Share it in the settings of Docker (or Colima), then try again."; exit 2; }; exec bash /repo/tools/build.sh'
echo "Done: $out/PPSA99134"
echo "Copy that folder to /data/homebrew/ on your PS5. When updating, leave the user folder on the PS5 alone: it holds your saves."
