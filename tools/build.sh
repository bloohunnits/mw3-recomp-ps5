#!/bin/bash
# Runs inside the container. /repo: this project, /disc.iso: your disc, /work: sources and objects (kept between builds), /out: the result.
set -euo pipefail
export R=/repo W=/work ID=PPSA99134
source $R/tools/versions.sh
A=/out/$ID; LOG=$W/logs; mkdir -p $LOG $W/done $A
trap 'chown -R "${OWNER:-0:0}" /out 2>/dev/null || true' EXIT
step() { printf '\n== %s (%s)\n' "$1" "$(date +%H:%M:%S)"; }
# run <name> <command...>: quiet, with the end of its log when it fails
run() {
  local n=$1 r; shift; set +e; ( set -e; "$@" ) > "$LOG/$n.log" 2>&1; r=$?; set -e
  [ $r = 0 ] || { echo "FAILED: $n"; grep -E 'error|undefined|FAILED' "$LOG/$n.log" | sort | uniq -c | sort -rn | head -20 || true; tail -15 "$LOG/$n.log"; exit 1; }
}
have() { [ -f $W/done/$1 ] && [ "$(cat $W/done/$1)" = "$2" ]; }
mark() { echo "$2" > $W/done/$1; }
cores=$(nproc); room=$(( $(awk '/MemTotal/{print $2}' /proc/meminfo) / 1000000 )); export JOBS=${JOBS:-$(( room < 1 ? 1 : room < cores ? room : cores ))}

step "1/7 Public sources"
source $R/tools/sources.sh

step "2/7 PS5 toolchain"
have sdk $SDK_REV || { run sdk bash $V/tools/setup-native-dependencies.sh; mark sdk $SDK_REV; }
source $R/tools/toolchain.sh

step "3/7 Graphics driver"
if ! have radv "$VULKAN_REV $MESA_REV"; then   # it must find LLVM 18, not the parts of LLVM 20 that the other steps use
  mv /usr/bin/llvm-config-20 /usr/bin/hidden-llvm-config-20; run radv bash $V/tools/build-radv.sh release; mv /usr/bin/hidden-llvm-config-20 /usr/bin/llvm-config-20
  mark radv "$VULKAN_REV $MESA_REV"
fi

step "4/7 Converting your copy of the game"
source $R/tools/game.sh

step "5/7 The app"
source $R/tools/app.sh

step "6/7 The setup"
source $R/tools/setup.sh

step "7/7 App folder"
rm -rf $A; mkdir -p $A/kit $A/sce_sys $A/sce_module
cp $B/eboot.bin $W/setup/setup.bin $A/; cp -r $K/. $A/kit/; cp $W/tool/libc.prx $A/sce_module/; cp $R/sce_sys/param.json $A/sce_sys/
for f in icon0.png pic0.dds pic1.dds snd0.at9; do [ ! -f $R/sce_sys/$f ] || cp $R/sce_sys/$f $A/sce_sys/; done; [ -f $R/sce_sys/pic1.dds ] || cp $A/sce_sys/pic0.dds $A/sce_sys/pic1.dds
python3 $R/tools/check_app.py $A $X/mw3/tu0/default.pe
echo "setup key: $(cat $K/version.txt)"; du -sh $A | cut -f1
