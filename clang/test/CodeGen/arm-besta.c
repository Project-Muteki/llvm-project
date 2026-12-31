// REQUIRES: arm-registered-target
// RUN: %clang --target=arm-none-bestaeabi -c %s -o %t.o
// RUN: llvm-readobj --arch-specific --relocations --sections %t.o | FileCheck %s --check-prefixes=ARM,TLS,SHORT \
// RUN:   --implicit-check-not=__emutls --implicit-check-not=.note.GNU-stack
// RUN: %clang --target=thumb-besta-none-eabi -O2 -c %s -o %t.thumb.o
// RUN: llvm-readobj --arch-specific --relocations --sections %t.thumb.o | FileCheck %s --check-prefixes=THUMB,TLS,SHORT \
// RUN:   --implicit-check-not=__emutls --implicit-check-not=.note.GNU-stack
// RUN: %clang --target=arm-none-eabi -DWIDE_WCHAR -DWIDE_ENUM -c %s -o %t.plain.o
// RUN: llvm-readobj --arch-specific --sections %t.plain.o | FileCheck %s --check-prefixes=PLAIN,WIDE
// PLAIN: Name: .note.GNU-stack
// RUN: %clang --target=arm-besta-none-eabi -x c++ -fsyntax-only %s
// RUN: %clang --target=thumb-none-bestaeabi -fno-short-wchar -fshort-wchar -fno-short-enums -fshort-enums -fsyntax-only %s
// RUN: %clang --target=arm-besta-none-eabi -fno-short-wchar -DWIDE_WCHAR -fsyntax-only %s
// RUN: %clang --target=arm-besta-none-eabi -fno-short-enums -DWIDE_ENUM -fsyntax-only %s
// RUN: %clang --target=arm-besta-none-eabi -fno-short-wchar -fno-short-enums -DWIDE_WCHAR -DWIDE_ENUM -c %s -o %t.wide.o
// RUN: llvm-readobj --arch-specific %t.wide.o | FileCheck %s --check-prefix=WIDE

// TLS: Name: .tdata
// TLS-NEXT: Type: SHT_PROGBITS
// TLS: SHF_TLS
// TLS: Name: .tbss
// TLS-NEXT: Type: SHT_NOBITS
// TLS: SHF_TLS
// ARM-DAG: R_ARM_CALL __aeabi_read_tp
// THUMB-DAG: R_ARM_THM_CALL __aeabi_read_tp
// TLS-DAG: R_ARM_TLS_LE32 initialized
// TLS-DAG: R_ARM_TLS_LE32 zeroed
// SHORT: TagName: CPU_arch
// SHORT-NEXT: Description: ARM v4T
// SHORT: TagName: ABI_PCS_wchar_t
// SHORT-NEXT: Description: 2-byte
// SHORT: TagName: ABI_enum_size
// SHORT-NEXT: Description: Packed
// WIDE: TagName: ABI_PCS_wchar_t
// WIDE-NEXT: Description: 4-byte
// WIDE: TagName: ABI_enum_size
// WIDE-NEXT: Description: Int32

// Only a non-default wchar_t width needs an IR module flag.
// RUN: %clang --target=arm-besta-none-eabi -S -emit-llvm %s -o - | FileCheck %s --check-prefix=IR --implicit-check-not=wchar_size
// RUN: %clang --target=arm-none-bestaeabi -fno-short-wchar -DWIDE_WCHAR -S -emit-llvm %s -o - | FileCheck %s --check-prefixes=OVERRIDE,IR
// OVERRIDE: !{i32 1, !"wchar_size", i32 4}
// IR: !{i32 1, !"min_enum_size", i32 1}

#ifndef __cplusplus
typedef __WCHAR_TYPE__ wchar_t;
#define static_assert _Static_assert
#endif

enum Kind { First, Last = 255 };
struct Record {
  char tag;
  enum Kind kind;
  wchar_t value;
};

static_assert((wchar_t)-1 > 0, "unsigned wchar_t");
static_assert(sizeof(L'x') == sizeof(wchar_t), "wide character literal");
#ifdef WIDE_WCHAR
static_assert(sizeof(wchar_t) == 4, "full-width wchar_t");
#else
static_assert(sizeof(wchar_t) == 2, "short wchar_t");
#endif
#ifdef WIDE_ENUM
static_assert(sizeof(enum Kind) == 4, "full-width enum");
static_assert(__builtin_offsetof(struct Record, kind) == 4, "aligned enum");
static_assert(sizeof(struct Record) == 12, "full-width record");
#else
static_assert(sizeof(enum Kind) == 1, "short enum");
static_assert(__builtin_offsetof(struct Record, kind) == 1, "packed enum");
static_assert(sizeof(struct Record) == 2 * sizeof(wchar_t), "short-enum record");
#endif

__thread int initialized = 7;
__thread int zeroed;
int read_tls(void) { return initialized + zeroed; }
