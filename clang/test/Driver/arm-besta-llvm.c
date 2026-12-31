// REQUIRES: arm-registered-target
// UNSUPPORTED: system-windows
// DEFINE: %{root} = %t/llvm/lib/clang-runtimes/arm-besta-none-eabi
// DEFINE: %{lib} = %{root}/lib
// DEFINE: %{gcc} = %t/gnu/lib/gcc/arm-none-bestaeabi/16.1.0
// DEFINE: %{link} = %clang -### --target=arm-besta-none-eabi --sysroot=%{root} %t/input.o
// RUN: rm -rf %t && mkdir -p %{lib} %{root}/include/c++/v1 %t/llvm/bin %t/llvm/include/c++/v9
// RUN: touch %{lib}/besta-llvm %t/input.o %t/llvm/bin/ld.lld && chmod +x %t/llvm/bin/ld.lld

// Header-only bootstrap, partial links and freestanding jobs require no archives.
// RUN: env PATH=%t/llvm/bin %clangxx -### --target=thumb-none-bestaeabi -ccc-install-dir %t/llvm/bin -c -x c++ %s 2>&1 \
// RUN:   | FileCheck %s --check-prefix=HEADERS --implicit-check-not=/v9 --implicit-check-not=error:
// HEADERS: "-triple" "thumbv4t-besta-none-eabi"
// HEADERS-SAME: "-internal-isystem" "{{[^"]*}}/arm-besta-none-eabi/include/c++/v1"
// HEADERS-SAME: "-internal-isystem" "{{[^"]*}}/arm-besta-none-eabi/include"
// RUN: %clangxx -### --target=arm-besta-none-eabi --sysroot=%{root} -nostdinc++ -c -x c++ %s 2>&1 \
// RUN:   | FileCheck %s --check-prefix=C-HEADERS --implicit-check-not=/c++/v1
// C-HEADERS: "-internal-isystem" "{{[^"]*}}/arm-besta-none-eabi/include"
// RUN: %{link} -Wl,-r 2>&1 | FileCheck %s --check-prefix=NONE --implicit-check-not=/crt --implicit-check-not=--start-group
// RUN: %{link} -nostdlib 2>&1 | FileCheck %s --check-prefix=NONE --implicit-check-not=/crt --implicit-check-not=--start-group
// NONE: "-m" "armelf_besta"
// RUN: touch %{lib}/crtbegin.o %{lib}/crt0.o %{lib}/crtend.o
// RUN: %{link} -nodefaultlibs 2>&1 | FileCheck %s --check-prefix=CRT --implicit-check-not=--start-group
// CRT: /crtbegin.o" "{{[^"]*}}/crt0.o"
// CRT-SAME: /crtend.o"
// RUN: touch %{lib}/libclang_rt.builtins-armv4t.a %{lib}/libunwind.a %{lib}/libc.a %{lib}/libmuteki-osdep.a %{lib}/libmuteki-shims.a
// RUN: %{link} -g -ffast-math 2>&1 | FileCheck %s --check-prefix=C-LINK --implicit-check-not=-lg --implicit-check-not=crtfastmath --implicit-check-not=libc++
// C-LINK: "--start-group" "{{[^"]*}}/libclang_rt.builtins-armv4t.a" "{{[^"]*}}/libunwind.a"
// C-LINK-SAME: "{{[^"]*}}/libc.a" "{{[^"]*}}/libmuteki-osdep.a" "{{[^"]*}}/libmuteki-shims.a" "--end-group"
// RUN: %{link} -nostartfiles 2>&1 | FileCheck %s --check-prefix=C-LINK --implicit-check-not=/crt
// RUN: %{link} -nolibc 2>&1 | FileCheck %s --check-prefix=NOLIBC --implicit-check-not=libmuteki
// NOLIBC: /libunwind.a" "--end-group"
// RUN: %{link} --rtlib=none 2>&1 | FileCheck %s --check-prefix=NORT --implicit-check-not=libunwind
// NORT: "--start-group" "{{[^"]*}}/libc.a"
// RUN: %{link} --unwindlib=none 2>&1 | FileCheck %s --check-prefix=NOUNW
// NOUNW: /libclang_rt.builtins-armv4t.a" "{{[^"]*}}/libc.a"
// RUN: %clangxx -### --target=arm-none-bestaeabi --sysroot=%{root} -nostdlib++ %t/input.o 2>&1 | FileCheck %s --check-prefix=C-LINK
// RUN: %clang --target=thumbv4t-none-bestaeabi --sysroot=%{root} --print-libgcc-file-name | FileCheck %s --check-prefix=BUILTINS
// BUILTINS: /arm-besta-none-eabi/lib/libclang_rt.builtins-armv4t.a
// RUN: %clang --target=arm-besta-none-eabi --sysroot=%{root} -print-multi-lib | FileCheck %s --check-prefix=MULTI
// MULTI: {{^\.;$}}
// RUN: touch %{lib}/libc++.a %{lib}/libc++abi.a %{lib}/libm.a

// A GNU SDK on PATH must not change either explicit or adjacent LLVM selection.
// RUN: mkdir -p %{gcc} %t/gnu/bin %t/gnu/arm-none-bestaeabi/lib
// RUN: touch %{gcc}/libgcc.a %{gcc}/crtbegin.o %{gcc}/crtend.o %{gcc}/crti.o %{gcc}/crtn.o %t/gnu/arm-none-bestaeabi/lib/crt0.o
// RUN: touch %t/gnu/bin/arm-none-bestaeabi-gcc %t/gnu/bin/arm-none-bestaeabi-ld && chmod +x %t/gnu/bin/*
// RUN: env PATH=%t/gnu/bin %clangxx -### --target=arm-besta-none-eabi --sysroot=%{root} %t/input.o 2>&1 \
// RUN:   | FileCheck %s --check-prefix=CXX --implicit-check-not=/gnu/ --implicit-check-not=-lgcc
// RUN: env PATH=%t/gnu/bin %clangxx -### --target=arm-none-bestaeabi -mthumb -ccc-install-dir %t/llvm/bin -stdlib=libc++ --rtlib=compiler-rt --unwindlib=libunwind %t/input.o 2>&1 \
// RUN:   | FileCheck %s --check-prefix=CXX --implicit-check-not=/gnu/ --implicit-check-not=warning:
// CXX: ld.lld" "--sysroot={{[^"]*}}/clang-runtimes/arm-besta-none-eabi"
// CXX-SAME: "{{[^"]*}}/lib/crtbegin.o" "{{[^"]*}}/lib/crt0.o" "-L{{[^"]*}}/lib" "{{[^"]*}}/input.o"
// CXX-SAME: "--start-group" "{{[^"]*}}/libc++.a" "{{[^"]*}}/libc++abi.a" "{{[^"]*}}/libm.a" "{{[^"]*}}/libclang_rt.builtins-armv4t.a" "{{[^"]*}}/libunwind.a"
// CXX-SAME: "--end-group" "{{[^"]*}}/lib/crtend.o" "--target2=rel"
// RUN: env PATH=%t/gnu/bin %{link} -fuse-ld=ld -T custom.ld 2>&1 | FileCheck %s --check-prefix=GNU-LD
// GNU-LD: /gnu/bin/arm-none-bestaeabi-ld"
// GNU-LD-SAME: "-T" "custom.ld"
// GNU-LD-SAME: /libclang_rt.builtins-armv4t.a"
// RUN: %clang -### --target=arm-besta-none-eabi -ccc-install-dir %t/llvm/bin --gcc-toolchain=%t/gnu %t/input.o 2>&1 \
// RUN:   | FileCheck %s --check-prefix=GNU --implicit-check-not=clang-runtimes
// GNU: "--start-group" "-lgcc" "-lc"
// RUN: %clang -### --target=arm-none-eabi --sysroot=%{root} -nostdlib %t/input.o 2>&1 | FileCheck %s --check-prefix=GENERIC --implicit-check-not=armelf_besta
// GENERIC: "-m" "armelf"

// Never satisfy a missing component from another SDK, -B or -L.
// RUN: not %{link} --gcc-toolchain=%t/gnu 2>&1 | FileCheck %s --check-prefix=MIX
// RUN: not %{link} --rtlib=libgcc 2>&1 | FileCheck %s --check-prefix=MIX
// RUN: not %{link} --unwindlib=libgcc 2>&1 | FileCheck %s --check-prefix=MIX
// RUN: not %clangxx --target=arm-besta-none-eabi --sysroot=%{root} -stdlib=libstdc++ -c -x c++ %s -### 2>&1 | FileCheck %s --check-prefix=MIX
// MIX: error: argument '{{.*}}' is incompatible with the LLVM Besta SDK
// RUN: not %clang --target=arm-besta-none-eabi --gcc-toolchain=%t/gnu --rtlib=compiler-rt %t/input.o -### 2>&1 | FileCheck %s --check-prefix=MIX-GNU
// MIX-GNU: error: argument '--rtlib=compiler-rt' is incompatible with the GNU Besta SDK
// RUN: rm %{lib}/libc++abi.a && touch %t/gnu/lib/libc++abi.a
// RUN: not %clangxx -### --target=arm-besta-none-eabi --sysroot=%{root} -L%t/gnu/lib %t/input.o 2>&1 | FileCheck %s --check-prefix=NOABI
// NOABI: error: cannot find '{{.*}}/arm-besta-none-eabi/lib/libc++abi.a'
// RUN: rm %{lib}/libclang_rt.builtins-armv4t.a
// RUN: env PATH=%t/gnu/bin not %{link} 2>&1 | FileCheck %s --check-prefix=NOBUILTINS
// NOBUILTINS: error: cannot find '{{.*}}/arm-besta-none-eabi/lib/libclang_rt.builtins-armv4t.a'
// RUN: rm %{lib}/crtbegin.o
// RUN: not %{link} -B%{gcc} 2>&1 | FileCheck %s --check-prefix=NOCRT
// NOCRT: error: cannot find '{{.*}}/arm-besta-none-eabi/lib/crtbegin.o'
