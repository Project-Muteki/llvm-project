#!/usr/bin/env bash
# Stage 8A: record the current libgcc link, without installing any runtimes.
set -euo pipefail
export LC_ALL=C
inputs=$(cd "$(dirname "$0")/Inputs" && pwd)
out=${1:-$(dirname "$inputs")/out/runtime}
clang=${CLANG:-clang}
if [[ $clang == */* && $clang != /* ]]; then clang=$PWD/$clang; fi
mkdir -p "$out"
cd "$out"

target=--target=arm-besta-none-eabi
nm=arm-none-bestaeabi-nm
libgcc=$(arm-none-bestaeabi-gcc -print-libgcc-file-name)
libstdcxx=$(arm-none-bestaeabi-g++ -print-file-name=libstdc++.a)

# Whole-archive inventories are not the set of symbols needed by a given link.
"$nm" -A -g --defined-only "$libgcc" > libgcc.defs
"$nm" -A -u "$libstdcxx" | awk '$NF ~ /^(__aeabi_unwind|__gnu_unwind|_Unwind_)/' > libstdcxx.unwind

"$clang" "$target" -O2 -c "$inputs/applet.c" -o arm.o
"$clang" "$target" -O2 -mthumb -c "$inputs/applet.c" -o thumb.o
"$clang" "$target" -O2 -c "$inputs/unwind.cpp" -o unwind.o

# Since Stage 8D the driver rejects an LLVM runtime override in the GNU SDK.
for arch in arm thumb; do
  "$clang" --target="$arch-besta-none-eabi" --rtlib=compiler-rt --unwindlib=libunwind \
    -### "$arch.o" 2> "$arch-compiler-rt.txt" ||
    grep -q 'incompatible with the GNU Besta SDK' "$arch-compiler-rt.txt"
done

link_pair() {
  local probe=$1 obj=$2 linker name
  shift 2
  local -a flags cmd
  for linker in gnu lld; do
    name=$probe-$linker
    flags=(-fuse-ld=ld)
    if [[ $linker == lld ]]; then
      flags=(-fuse-ld=lld "-Wl,--why-extract=$name.why")
    fi
    # Avoid --trace-symbol: it can change LLD's output symbol ordering.
    cmd=("$clang" "$target" "$@" "${flags[@]}" "$obj" -o "$name.elf"
         "-Wl,-Map=$name.map,--cref,-t,-t")
    "${cmd[@]}" -### 2> "$name.driver"
    "${cmd[@]}" > "$name.trace" 2>&1 || { cat "$name.trace" >&2; return 1; }
    "$nm" --defined-only "$name.elf" > "$name.defs"

    # GNU ld -t -t prints (archive)member; LLD prints archive(member).
    # Ignore archive searches without a member. Section GC happens
    # after extraction: use the map and final ELF to check what survived.
    awk '
      /^\(.*\.a\)/ { sub(/^\(/, ""); sub(/\.a\)/, ".a("); $0 = $0 ")" }
      /\.a\([^)]+\)$/ { sub(/^.*\//, ""); print }
    ' "$name.trace" | sort -u > "$name.members"
    grep '^libgcc\.a(' "$name.members" > "$name.libgcc" || {
      echo "No libgcc members found for $name; check $name.trace" >&2
      return 1
    }
    printf '%s: %d libgcc members, %d total archive members\n' "$name" \
      "$(wc -l < "$name.libgcc")" "$(wc -l < "$name.members")"
  done
}

# Reuse exactly the same input for both linkers and for the GC comparison.
link_pair arm arm.o
link_pair thumb thumb.o -mthumb
link_pair gc arm.o -Wl,--gc-sections
link_pair unwind unwind.o --driver-mode=g++
