// REQUIRES: arm-registered-target
// RUN: %clang --target=arm-none-bestaeabi -E -dM %s | FileCheck %s --implicit-check-not=_GNU_SOURCE
// RUN: %clang --target=arm-besta-none-eabi -x c++ -E -dM %s | FileCheck %s --implicit-check-not=_GNU_SOURCE
// RUN: %clang --target=arm-none-bestaeabi -mthumb -E -dM %s | FileCheck %s --check-prefixes=CHECK,THUMB

// CHECK: #define __ARM_ARCH_4T__ 1
// CHECK: #define __ARM_EABI__ 1
// CHECK: #define __ARM_SIZEOF_MINIMAL_ENUM 1
// CHECK: #define __ARM_SIZEOF_WCHAR_T 2
// CHECK: #define __CHAR_UNSIGNED__ 1
// CHECK: #define __ELF__ 1
// CHECK: #define __GXX_TYPEINFO_EQUALITY_INLINE 0
// CHECK: #define __SIZEOF_WCHAR_T__ 2
// CHECK: #define __SOFTFP__ 1
// CHECK: #define __USES_INITFINI__ 1
// CHECK: #define __WCHAR_TYPE__ unsigned short
// CHECK: #define __WCHAR_UNSIGNED__ 1
// CHECK: #define __bestaeabi__ 1
// CHECK: #define __bestartos__ 1
// THUMB: #define __thumb__ 1

// RUN: %clang --target=arm-besta-none-eabi -mcpu=arm926ej-s -E -dM %s | FileCheck %s --check-prefix=V5
// RUN: %clang --target=arm-none-bestaeabi -march=armv5te -E -dM %s | FileCheck %s --check-prefix=V5
// V5: #define __ARM_ARCH 5
// V5: #define __bestaeabi__ 1

// RUN: %clang --target=arm-none-eabi -x c++ -E -dM %s | FileCheck %s --check-prefix=PLAIN \
// RUN:   --implicit-check-not=__besta --implicit-check-not=__USES_INITFINI__ \
// RUN:   --implicit-check-not=__GXX_TYPEINFO_EQUALITY_INLINE
// PLAIN: #define _GNU_SOURCE 1
// PLAIN: #define __ARM_EABI__ 1
// PLAIN: #define __ARM_SIZEOF_MINIMAL_ENUM 4
// PLAIN: #define __ARM_SIZEOF_WCHAR_T 4
// PLAIN: #define __WCHAR_TYPE__ unsigned int
