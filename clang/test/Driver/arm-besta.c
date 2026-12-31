// REQUIRES: arm-registered-target

// The GNU spelling normalizes to the same vendor triple as the LLVM spelling.
// RUN: %clang --target=arm-none-bestaeabi -print-target-triple | FileCheck %s --check-prefix=TARGET
// RUN: %clang --target=arm-besta-none-eabi -print-target-triple | FileCheck %s --check-prefix=TARGET
// TARGET: arm-besta-none-eabi{{$}}

// RUN: %clang --target=arm-none-bestaeabi -mthumb -print-effective-triple | FileCheck %s --check-prefix=THUMB
// RUN: %clang --target=thumb-none-bestaeabi -print-effective-triple | FileCheck %s --check-prefix=THUMB
// THUMB: thumbv4t-besta-none-eabi{{$}}
// RUN: %clang --target=thumb-besta-none-eabi -marm -print-effective-triple | FileCheck %s --check-prefix=ARM
// RUN: %clang --target=arm-none-bestaeabi -mhard-float -mfloat-abi=soft -print-effective-triple | FileCheck %s --check-prefix=ARM
// RUN: %clang --target=arm-besta-none-eabi -mfloat-abi=softfp -print-effective-triple | FileCheck %s --check-prefix=ARM
// ARM: armv4t-besta-none-eabi{{$}}

// A known vendor must not accidentally select the generic ELF/Linux linker.
// RUN: %clang --target=arm-none-bestaeabi --sysroot= -nostdlib -### %s 2>&1 | FileCheck %s --check-prefix=DRIVER
// RUN: %clang --target=arm-besta-none-eabi --sysroot= -nostdlib -### %s 2>&1 | FileCheck %s --check-prefix=DRIVER
// DRIVER: "-cc1" "-triple" "armv4t-besta-none-eabi"
// DRIVER-SAME: "-target-cpu" "arm7tdmi"
// DRIVER-SAME: "-target-abi" "aapcs"
// DRIVER-SAME: "-msoft-float" "-mfloat-abi" "soft"
// DRIVER: "-Bstatic" "-m" "armelf_besta"
// DRIVER-SAME: "--target2=rel"

// RUN: %clang --target=arm-none-bestaeabi -S -emit-llvm %s -o - | FileCheck %s --check-prefix=IR
// RUN: %clang --target=arm-besta-none-eabi -S -emit-llvm %s -o - | FileCheck %s --check-prefix=IR
// IR: target triple = "armv4t-besta-none-eabi"
// RUN: %clang --target=arm-none-eabi -S -emit-llvm %s -o - | FileCheck %s --check-prefix=PLAIN
// PLAIN: target triple = "armv4t-unknown-none-eabi"

// RUN: not %clang --target=arm-none-bestaeabi -mfloat-abi=hard -fsyntax-only %s 2>&1 | FileCheck %s --check-prefix=HARD
// HARD: error: unsupported option '-mfloat-abi=hard' for target 'arm-besta-none-eabi'
// RUN: not %clang --target=arm-besta-none-eabi -mbig-endian -fsyntax-only %s 2>&1 | FileCheck %s --check-prefix=BIG
// BIG: error: unsupported option '-mbig-endian' for target 'arm-besta-none-eabi'
// RUN: not %clang --target=arm-besta-none-eabi -mabi=apcs-gnu -fsyntax-only %s 2>&1 | FileCheck %s --check-prefix=APCS
// APCS: error: unsupported option '-mabi=apcs-gnu' for target 'arm-besta-none-eabi'
// RUN: not %clang --target=arm-besta-none-eabi -meabi gnu -fsyntax-only %s 2>&1 | FileCheck %s --check-prefix=GNU
// GNU: error: unsupported option '-meabi gnu' for target 'arm-besta-none-eabi'
// RUN: not %clang --target=arm-besta-none-eabihf -fsyntax-only %s 2>&1 | FileCheck %s --check-prefix=HF
// HF: error: unknown target triple 'arm-besta-none-eabihf'

int probe(void) { return 0; }
