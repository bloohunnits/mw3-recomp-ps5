#!/bin/bash
# In the container: the setup's own last step with the PS5 compiler's pieces: game_code.so from /b/gm18 with the kit's files, against the app's needs.
set -e; K=/b/pack/kit; cd /b/gm18; [ $(ls *.o | wc -l) = 143 ]
/usr/bin/ld.lld-18 -m elf_x86_64 -shared -s -z max-page-size=0x4000 -z now --hash-style=both --no-gc-sections -T $K/game.ld -soname game_code.so --version-script=$K/game.map -o /b/gm18/game_code.so $K/game_glue.o *.o
ls -la game_code.so; N=/usr/lib/llvm-20/bin/llvm-nm
$N -D --undefined-only game_code.so | awk '{print $NF}' | sort -u > /tmp/want; strings -a /b/split/pie.elf | sort -u > /tmp/have; echo "asked of the app: $(wc -l < /tmp/want), not offered: $(comm -23 /tmp/want /tmp/have | tr '\n' ' ')"
cmp /b/split/game_glue.o $K/game_glue.o && echo "both halves are from the same build"
