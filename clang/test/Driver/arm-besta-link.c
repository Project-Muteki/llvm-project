// REQUIRES: arm-registered-target
// UNSUPPORTED: system-windows
// DEFINE: %{gcc} = %t/sdk/lib/gcc/arm-none-bestaeabi/16.1.0
// DEFINE: %{root} = %t/sdk/arm-none-bestaeabi
// DEFINE: %{link} = %clang -### --target=arm-besta-none-eabi --gcc-toolchain=%t/sdk %t/input.o
// RUN: rm -rf %t && mkdir -p %{gcc} %{root}/lib %{root}/include/c++/16.1.0/arm-none-bestaeabi %t/sdk/bin %t/other/lib
// RUN: touch %{gcc}/libgcc.a %{gcc}/crti.o %{gcc}/crtbegin.o %{gcc}/crtend.o %{gcc}/crtn.o %{gcc}/crtfastmath.o
// RUN: touch %{root}/lib/crt0.o %{root}/lib/libc.a %{root}/lib/libg.a %{root}/lib/libmuteki-osdep.a %{root}/lib/libmuteki-shims.a
// RUN: touch %{root}/lib/libstdc++.a %{root}/lib/libm.a %t/other/lib/crt0.o %t/input.o
// RUN: touch %t/sdk/bin/arm-none-bestaeabi-ld %t/sdk/bin/arm-none-bestaeabi-ld.bfd %t/sdk/bin/arm-none-bestaeabi-gcc %t/sdk/bin/ld.lld
// RUN: touch %t/other/arm-none-bestaeabi-ld %t/other/custom-ld %t/other/crti.o %t/other/ld
// RUN: chmod +x %t/sdk/bin/* %t/other/*ld

// Neither a newer Linux GCC nor a plain EABI compiler is compatible.
// RUN: mkdir -p %t/bad/lib/gcc/arm-linux-gnueabi/99 %t/bad/lib/gcc/arm-none-eabi/99
// RUN: touch %t/bad/ld && chmod +x %t/bad/ld
// RUN: touch %t/bad/lib/gcc/arm-linux-gnueabi/99/libgcc.a %t/bad/lib/gcc/arm-none-eabi/99/libgcc.a
// RUN: touch %t/bad/lib/gcc/arm-linux-gnueabi/99/crtbegin.o %t/bad/lib/gcc/arm-none-eabi/99/crtbegin.o
// RUN: not %clang -### --target=arm-none-bestaeabi --gcc-toolchain=%t/bad %t/input.o 2>&1 | FileCheck %s --check-prefix=MISSING
// MISSING: error: cannot find 'libgcc.a' in the Muteki SDK
// RUN: %clang -### --target=arm-none-bestaeabi --gcc-toolchain=%t/bad -c %s 2>&1 | FileCheck %s --check-prefix=COMPILE --implicit-check-not=error:
// COMPILE: "-cc1" "-triple" "armv4t-besta-none-eabi"
// RUN: env PATH=%t/other %clang -### --target=arm-besta-none-eabi -fuse-ld=ld --gcc-toolchain=%t/bad -nostdlib %t/input.o 2>&1 \
// RUN:   | FileCheck %s --check-prefix=NOHOST
// NOHOST: "{{.*}}/other/arm-none-bestaeabi-ld"
// RUN: not %clang --target=arm-besta-none-eabi --gcc-install-dir=%t/bad/lib/gcc/arm-none-eabi/99 -### -c %s 2>&1 \
// RUN:   | FileCheck %s --check-prefix=WRONG
// WRONG: error: '{{.*}}/arm-none-eabi/99' does not contain a GCC installation
// RUN: %clang --target=thumb-none-bestaeabi --gcc-toolchain=%t/sdk -print-multi-lib | FileCheck %s --check-prefix=MULTI
// MULTI: .;{{$}}

// The GNU directory name is independent of the input spelling and ISA.
// RUN: %{link} 2>&1 | FileCheck %s --check-prefix=LINK --implicit-check-not=-lgloss --implicit-check-not=warning:
// RUN: %clang -### --target=arm-none-bestaeabi --gcc-install-dir=%{gcc} %t/input.o 2>&1 | FileCheck %s --check-prefix=LINK
// RUN: %clang -### --target=thumbv4t-none-bestaeabi --sysroot=%{root} %t/input.o 2>&1 | FileCheck %s --check-prefix=LINK
// RUN: %clang -### --target=arm-besta-none-eabi -ccc-install-dir %t/sdk/bin %t/input.o 2>&1 | FileCheck %s --check-prefix=LINK
// RUN: env PATH=%t/sdk/bin %clang -### --target=arm-none-bestaeabi -ccc-install-dir %t/other %t/input.o 2>&1 | FileCheck %s --check-prefix=LINK
// RUN: %clang -### --target=arm-none-bestaeabi -B%t/sdk/bin %t/input.o 2>&1 | FileCheck %s --check-prefix=LINK
// RUN: %{link} -fuse-ld=lld -resource-dir %t/resource 2>&1 | FileCheck %s --check-prefix=LINK --implicit-check-not=--default-script
// LINK: "/{{.*}}/sdk/bin/ld.lld" "--sysroot={{.*}}/sdk/arm-none-bestaeabi"
// LINK-SAME: "-Bstatic" "-m" "armelf_besta" "--emit-relocs" "--pic-veneer" "-z" "max-page-size=0x1000" "-z" "separate-code" "-EL"
// LINK-SAME: "{{[^"]*}}/lib/gcc/arm-none-bestaeabi/16.1.0/crti.o" "{{[^"]*}}/crtbegin.o" "{{[^"]*}}/arm-none-bestaeabi/lib/crt0.o"
// LINK-SAME: "-L{{[^"]*}}/lib/gcc/arm-none-bestaeabi/16.1.0" "-L{{[^"]*}}/arm-none-bestaeabi/lib" "{{[^"]*}}/input.o"
// LINK-SAME: "--start-group" "-lgcc" "-lc" "-lmuteki-osdep" "-lmuteki-shims" "--end-group"
// LINK-SAME: "{{[^"]*}}/crtend.o" "{{[^"]*}}/crtn.o" "--target2=rel"

// RUN: %clangxx --target=arm-none-bestaeabi --gcc-toolchain=%t/sdk -### -x c++ %s 2>&1 | FileCheck %s --check-prefix=CXX
// CXX: "-internal-isystem" "{{[^"]*}}/arm-none-bestaeabi/include/c++/16.1.0"
// CXX-SAME: "-internal-isystem" "{{[^"]*}}/include/c++/16.1.0/arm-none-bestaeabi"
// CXX-SAME: "-internal-isystem" "{{[^"]*}}/arm-none-bestaeabi/include"
// CXX: "-lstdc++" "-lm" "--start-group" "-lgcc" "-lc" "-lmuteki-osdep" "-lmuteki-shims" "--end-group"
// RUN: %{link} -g -ffast-math -fuse-ld=bfd 2>&1 | FileCheck %s --check-prefix=VARIANT
// VARIANT: /sdk/bin/arm-none-bestaeabi-ld.bfd"
// VARIANT-SAME: /crtfastmath.o" "{{[^"]*}}/crti.o"
// VARIANT-SAME: "-lgcc" "-lg" "-lc"
// RUN: %{link} -fuse-ld=ld -B%t/other --sysroot=%t/other -nodefaultlibs 2>&1 | FileCheck %s --check-prefix=OVERRIDE
// OVERRIDE: /other/arm-none-bestaeabi-ld" "--sysroot={{.*}}/other"
// OVERRIDE-SAME: /other/crti.o" "{{[^"]*}}/crtbegin.o" "{{[^"]*}}/other/lib/crt0.o"
// RUN: %{link} --ld-path=%t/other/custom-ld 2>&1 | FileCheck %s --check-prefix=CUSTOM
// CUSTOM: /other/custom-ld"
// CUSTOM-SAME: "-m" "armelf_besta" "--emit-relocs" "--pic-veneer"

// The SDK linker can still be selected explicitly, with GNU-specific flags.
// RUN: %{link} -fuse-ld=lld -fuse-ld=ld 2>&1 | FileCheck %s --check-prefix=GNU
// GNU: /sdk/bin/arm-none-bestaeabi-ld"
// GNU-SAME: "-Bstatic" "-m" "armelf_besta" "-X" "-d" "-q" "--pic-veneer" "-z" "max-page-size=0x1000" "-z" "separate-code" "-EL"
// RUN: %{link} -fuse-ld=ld -r 2>&1 | FileCheck %s --check-prefix=PARTIAL --implicit-check-not=--pic-veneer --implicit-check-not='"-q"'
// RUN: %{link} -fuse-ld=lld -r 2>&1 | FileCheck %s --check-prefix=LLD-R --implicit-check-not=--default-script \
// RUN:   --implicit-check-not=--emit-relocs --implicit-check-not=--pic-veneer --implicit-check-not='"-z"' --implicit-check-not=/crt --implicit-check-not=--start-group
// LLD-R: /sdk/bin/ld.lld"
// LLD-R-SAME: "-m" "armelf_besta" "-EL"
// LLD-R-SAME: /input.o" "-r" "--target2=rel"
// RUN: %clang -### --target=arm-none-eabi -fuse-ld=lld --ld-path=%t/sdk/bin/ld.lld -nostdlib %t/input.o 2>&1 \
// RUN:   | FileCheck %s --check-prefix=PLAIN --implicit-check-not=--default-script --implicit-check-not=--emit-relocs --implicit-check-not=--pic-veneer
// PLAIN: /sdk/bin/ld.lld"
// PLAIN-SAME: "-m" "armelf"

// RUN: %{link} -nostartfiles 2>&1 | FileCheck %s --check-prefix=LIBS --implicit-check-not=/crt
// LIBS: "--start-group" "-lgcc" "-lc" "-lmuteki-osdep" "-lmuteki-shims" "--end-group"
// RUN: %{link} -nodefaultlibs 2>&1 | FileCheck %s --check-prefix=CRTS --implicit-check-not=--start-group
// CRTS: /crt0.o"
// CRTS-SAME: /crtend.o"
// RUN: %{link} -nolibc 2>&1 | FileCheck %s --check-prefix=NOLIBC
// NOLIBC: "--start-group" "-lgcc" "--end-group"
// RUN: %{link} -nostdlib 2>&1 | FileCheck %s --check-prefix=NONE --implicit-check-not=/crt --implicit-check-not=--start-group
// NONE: "--emit-relocs"
// NONE-SAME: /input.o"
// RUN: %{link} -r --driver-mode=g++ 2>&1 | FileCheck %s --check-prefix=PARTIAL --implicit-check-not=/crt \
// RUN:   --implicit-check-not=--start-group --implicit-check-not=-lstdc++ --implicit-check-not='"-q"' --implicit-check-not='"-d"' --implicit-check-not='"-z"'
// RUN: %{link} -Wl,-r 2>&1 | FileCheck %s --check-prefix=PARTIAL --implicit-check-not=/crt --implicit-check-not=--start-group
// PARTIAL: /input.o" "-r" "--target2=rel"

// RUN: not %{link} -s 2>&1 | FileCheck %s --check-prefix=REJECT -DFLAG=-s
// RUN: not %{link} -Wl,--strip-all 2>&1 | FileCheck %s --check-prefix=REJECT -DFLAG=-Wl,--strip-all
// RUN: not %{link} -pie 2>&1 | FileCheck %s --check-prefix=REJECT -DFLAG=-pie
// RUN: not %{link} -static-pie 2>&1 | FileCheck %s --check-prefix=REJECT -DFLAG=-static-pie
// RUN: not %{link} -shared 2>&1 | FileCheck %s --check-prefix=REJECT -DFLAG=-shared
// RUN: not %{link} -pg 2>&1 | FileCheck %s --check-prefix=REJECT -DFLAG=-pg
// REJECT: error: unsupported option '[[FLAG]]' for target 'arm-besta-none-eabi'
// RUN: rm %t/sdk/bin/arm-none-bestaeabi-ld
// RUN: not env PATH=%t/bad COMPILER_PATH=%t/bad %{link} -fuse-ld=ld -ccc-install-dir %t/bad 2>&1 | FileCheck %s --check-prefix=NOLD
// NOLD: error: cannot find 'arm-none-bestaeabi-ld' in the Muteki SDK
// RUN: rm %{root}/lib/crt0.o
// RUN: not %{link} 2>&1 | FileCheck %s --check-prefix=NOCRT
// NOCRT: error: cannot find 'crt0.o' in the Muteki SDK
