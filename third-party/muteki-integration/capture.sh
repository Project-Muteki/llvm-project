#!/usr/bin/env bash
# Run from anywhere with the installed Muteki SDK and elf2bestape on PATH.
set -euo pipefail
export LC_ALL=C
suite=$(cd "$(dirname "$0")" && pwd)
output=${1:-$suite/out}
mkdir -p "$output"
cd "$output"

cc=arm-none-bestaeabi-gcc
cxx=arm-none-bestaeabi-g++
ld=arm-none-bestaeabi-ld
reader=${LLVM_READELF:-llvm-readelf}
if [[ -z ${LLVM_READELF:-} ]] && ! command -v "$reader" >/dev/null; then
  reader=arm-none-bestaeabi-readelf
fi

{
  "$cc" -v 2>&1
  "$ld" -V
  "$reader" --version
  elf2bestape --version
  for opt in -dumpmachine -print-sysroot -print-multi-lib -print-libgcc-file-name; do
    echo "=== $opt ==="
    "$cc" "$opt"
  done
  for f in crti.o crtbegin.o crt0.o crtend.o crtn.o crtfastmath.o libc.a libm.a \
           libmuteki-osdep.a libmuteki-shims.a libstdc++.a libg.a libc_p.a; do
    echo "=== -print-file-name=$f ==="
    "$cc" -print-file-name="$f"
  done
} > sdk.txt
"$cc" -Q --help=target > target.txt
"$cc" -dM -E -x c /dev/null | sort > macros-c.txt
"$cxx" -dM -E -x c++ /dev/null | sort > macros-cxx.txt
"$cc" -dM -E -x c -include newlib.h /dev/null | sort > macros-newlib.txt
"$ld" --verbose -d -q -z max-page-size=0x1000 -z separate-code > linker.txt

compile=(-std=c11 -O2 -Wall -Wextra -c "$suite/Inputs/applet.c" -o applet.o)
link=(applet.o -Wl,-Map=applet.map -o applet.elf)
"$cc" -### "${compile[@]}" 2> compile.txt
"$cc" "${compile[@]}"
"$cc" -### "${link[@]}" 2> link.txt
"$cxx" -### "${link[@]}" 2> link-cxx.txt
"$cc" "${link[@]}"
"$reader" -W -h -A -S -s -r applet.o > object.readelf
"$reader" -W -h -A -l -S -s -r applet.elf > applet.readelf
elf2bestape --deterministic applet.elf -o applet.exe 2>&1 | tee convert.log

# A pip/uv installation of the converter already has pyelftools and pefile.
python=${BESTA_PYTHON:-$(dirname "$(realpath "$(command -v elf2bestape)")")/python}
if [[ ! -x $python && -z ${BESTA_PYTHON:-} ]]; then python=python3; fi
"$python" -B "$suite/Inputs/verify.py" applet.elf applet.exe | tee verification.txt
