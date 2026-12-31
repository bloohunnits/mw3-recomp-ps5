#!/bin/bash
[ -n "$LOCKED" ] || { export LOCKED=1; exec flock /b/build.lock bash "$0" "$@"; }   # one build at a time in this tree
# In the container: compiles, never links with CMake (link.sh does). build.sh [ninja targets]
source /ps5/p8_port/sdk/toolchain/prospero.sh; unset DESTDIR
# The runtime compiled for what real play does (pgo/mw3.proftext, recorded on the Mac; src/CMakeLists.txt, MW3_PROFILE). NOPROFILE=1 leaves it out.
WANT=; if [ -z "${NOPROFILE:-}" ] && [ -f /ps5/mw3/pgo/mw3.proftext ]; then WANT=/b/profile-$(md5sum < /ps5/mw3/pgo/mw3.proftext | cut -c1-10).profdata; [ -f $WANT ] || llvm-profdata-20 merge -o $WANT /ps5/mw3/pgo/mw3.proftext; fi
grep -q "^MW3_PROFILE:STRING=$WANT\$" /b/out/CMakeCache.txt || $CMAKE -DMW3_PROFILE=$WANT /b/out > /b/profile.log 2>&1 || tail -5 /b/profile.log
[ $# -gt 0 ] || { ninja -C /b/out build.ninja > /dev/null 2>&1   # picks up new files before the list is made
python3 - <<'P' > /b/list.txt
import json
print("\n".join(sorted({x["output"] for x in json.load(open("/b/out/compile_commands.json")) if "CMakeFiles/mw2.dir" in x["output"]})))
P
set -- $(cat /b/list.txt) ppc_recomp gsc_engine ffmpeg_xma SDL3-static; }
nice ninja -C /b/out -k 0 -j 4 "$@" > /b/build.log 2>&1; echo "exit $?"; grep -E "^\[[0-9]+/" /b/build.log | tail -1 | cut -c1-120
grep "^FAILED" /b/build.log | cut -c1-140; grep -E "error:" /b/build.log | sed 's/^.*mw3\/src\///' | sort | uniq -c | sort -rn | head -60 | cut -c1-220
