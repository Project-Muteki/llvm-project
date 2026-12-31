#!/usr/bin/env bash
# Test explicit inputs, driver-selected runtimes, or a relocatable SDK.
set -euo pipefail

suite=$(cd "$(dirname "$0")" && pwd)
driver=false
link_only=false
if [[ ${1:-} == --installed && $# == 3 ]]; then
  # Exercise automatic sysroot discovery without conversion or emulation.
  driver=true
  link_only=true
  sdk=$(cd "$2" && pwd)
  bin=$sdk/bin
  sys=$sdk/lib/clang-runtimes/arm-besta-none-eabi
  out=$3
  for tool in clang clang++ ld.lld llvm-readelf; do
    [[ -x $bin/$tool ]] || { echo "Missing $bin/$tool" >&2; exit 1; }
  done
else
  if [[ ${1:-} == --driver ]]; then
    driver=true
    shift
  fi
  if (( $# != 1 )); then
    echo "usage: $0 [--driver] <SDK build directory> | --installed <prefix> <output>" >&2
    exit 2
  fi
  bin=$(cd "${BUILD:-$suite/../../../build-besta}/bin" && pwd)
  out=$(cd "$1" && pwd)
  sys=$out/sysroot
fi
lib=$sys/lib
python=${BESTA_PYTHON:-python3}
export PATH="$bin:$PATH" LC_ALL=C
unset CPATH C_INCLUDE_PATH CPLUS_INCLUDE_PATH LIBRARY_PATH
cases=(arm thumb arm-gc thumb-gc arm-mutekix arm-fast)
dir=$out/applets
if $driver; then
  cases+=(arm-cxx thumb-cxx arm-cxx-gc thumb-cxx-gc)
  dir=$out/driver-applets
fi
mkdir -p "$dir"
cd "$dir"

for name in "${cases[@]}"; do
  mode=${name%%-*}
  target=arm-besta-none-eabi
  if $driver && [[ $mode == thumb ]]; then target=arm-none-bestaeabi; fi
  flags=(--target="$target" "-m$mode" -O2 -Werror)
  if ! $link_only; then flags+=(--sysroot="$sys"); fi
  libs=()
  link=(-Wl,-Map="$name.map",--why-extract="$name.why")
  case $name in
    *-gc) link+=(-Wl,--gc-sections) ;;
    *-mutekix)
      flags+=(-DTEST_MUTEKIX)
      if $driver; then libs+=(-lmutekix); else libs+=("$lib/libmutekix.a"); fi
      ;;
    *-fast) flags+=(-ffast-math) ;;
  esac
  clang "${flags[@]}" -MD -Dmain=probe_main -c "$suite/Inputs/applet.c" -o "$name-base.o"
  objects=("$name-base.o")
  run=--standalone
  if [[ $name == *-cxx* ]]; then
    clang "${flags[@]}" -MD -fno-builtin-sqrt -Dmain=check_c -c "$suite/Inputs/standalone.c" -o "$name-c.o"
    clang++ "${flags[@]}" -MD -std=c++17 -c "$suite/Inputs/standalone.cpp" -o "$name.o"
    objects+=("$name-c.o" "$name.o")
    cmd=(clang++)
    run=--standalone-cxx
  else
    clang "${flags[@]}" -MD -fno-builtin-sqrt -c "$suite/Inputs/standalone.c" -o "$name.o"
    objects+=("$name.o")
    cmd=(clang)
    if $driver; then libs+=(-lm); fi
  fi
  if $driver; then
    cmd+=("${flags[@]}" "${link[@]}" "${objects[@]}" "${libs[@]}" -o "$name.elf")
    "${cmd[@]}" -### 2> "$name.driver"
    "${cmd[@]}"
  else
    clang "${flags[@]}" -nostdlib "${link[@]}" "$lib/crtbegin.o" "$lib/crt0.o" "${objects[@]}" \
      -Wl,--start-group "${libs[@]}" "$lib/libm.a" "$lib/libclang_rt.builtins-armv4t.a" \
      "$lib/libunwind.a" "$lib/libc.a" "$lib/libmuteki-osdep.a" "$lib/libmuteki-shims.a" \
      -Wl,--end-group "$lib/crtend.o" -o "$name.elf"
  fi
  "$python" -B "$suite/Inputs/check-c-link.py" "$lib" "$name.map"
  if $link_only; then
    llvm-readelf -h -l -r "$name.elf" > "$name.readelf"
    continue
  fi
  elf2bestape --deterministic "$name.elf" -o "$name.exe" > "$name.convert" 2>&1 || {
    tail -20 "$name.convert" >&2; exit 1;
  }
  "$python" -B "$suite/Inputs/verify.py" "$name.elf" "$name.exe"
  "$python" -B "$suite/Inputs/run-applet.py" "$run" "$name.elf" "$name.exe"
done
