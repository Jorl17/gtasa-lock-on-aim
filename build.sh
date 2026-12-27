#!/bin/sh
# Requires llvm-mingw (i686) in PATH.
set -e
cd "$(dirname "$0")"
i686-w64-mingw32-clang -O2 -Wall -Wextra -shared -static -s -o AppRecipes.LockOnAim.asi lock_on_aim.c
i686-w64-mingw32-clang -O1 -Wall -Wextra -static -Wl,--image-base=0x400000,--no-dynamicbase -s -o test_lock_on_aim.exe test_lock_on_aim.c
