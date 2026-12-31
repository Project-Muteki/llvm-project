// REQUIRES: arm-registered-target, lld
// Exercise Clang's default Besta linker and script overrides without an SDK.
// RUN: split-file %s %t
// RUN: llvm-mc -triple=armv4t-none-eabi -filetype=obj %t/layout.s -o %t/empty.o
// RUN: llvm-mc -triple=armv4t-none-eabi -filetype=obj -defsym TLS=1 %t/layout.s -o %t/tls.o
// DEFINE: %{link} = %clang --target=arm-none-bestaeabi -nostdlib -Wl,--gc-sections
// RUN: %{link} %t/empty.o -o %t/empty
// RUN: llvm-readelf -s %t/empty | FileCheck %s --check-prefix=EMPTY
// RUN: %{link} %t/tls.o -o %t/tls
// RUN: llvm-readelf -l -r -s -x .init_array %t/tls | FileCheck %s --implicit-check-not=RELA
// RUN: %{link} -T %t/custom.ld %t/empty.o -o %t/custom
// RUN: llvm-readelf -h %t/custom | FileCheck %s --check-prefix=CUSTOM
// RUN: %{link} -Wl,--script=%t/custom.ld %t/empty.o -o %t/custom
// RUN: llvm-readelf -h %t/custom | FileCheck %s --check-prefix=CUSTOM
// RUN: %{link} -Xlinker -T -Xlinker %t/custom.ld %t/empty.o -o %t/custom
// RUN: llvm-readelf -h %t/custom | FileCheck %s --check-prefix=CUSTOM
// CUSTOM: Entry point address: 0x8000

// A partial link needs neither the SDK CRT nor a TLS provider.
// RUN: %clang --target=arm-besta-none-eabi -mthumb -O2 -r %t/applet.c -o %t/partial.o
// RUN: llvm-readelf -h -s %t/partial.o | FileCheck %s --check-prefix=PARTIAL --implicit-check-not=_start
// PARTIAL: Type: REL
// PARTIAL: UND __aeabi_read_tp

// Compile a Thumb applet with the default ABI and link it against tiny Arm
// stand-ins for the SDK entry point and TLS provider. Both calls cross states.
// RUN: llvm-mc -triple=armv4t-none-eabi -filetype=obj %t/crt.s -o %t/crt.o
// RUN: %{link} -mthumb -O2 %t/crt.o %t/applet.c -o %t/mixed
// RUN: llvm-readelf -l -s -r %t/mixed | FileCheck %s --check-prefix=THUMB \
// RUN:   --implicit-check-not=ABSLong --implicit-check-not=unused_data
// The constructor array follows the four initialized TLS bytes. The four
// zero-fill bytes in .tbss occupy no space in the ordinary data image.
// THUMB: TLS {{.*}} 0x00403000 0x00004 0x00008 R 0x4
// THUMB: .tdata .init_array .bss
// THUMB-DAG: R_ARM_CALL {{.*}} main
// THUMB-DAG: R_ARM_THM_CALL {{.*}} __aeabi_read_tp
// THUMB-DAG: R_ARM_TLS_LE32 {{.*}} initialized
// THUMB-DAG: R_ARM_TLS_LE32 {{.*}} zeroed
// THUMB-DAG: 00403004 {{.*}} R_ARM_TARGET1 {{.*}} ctor
// THUMB-DAG: 00403004 0 NOTYPE LOCAL HIDDEN {{.*}} __tdata_end
// THUMB-DAG: 00403004 0 NOTYPE LOCAL HIDDEN {{.*}} __init_array_start
// THUMB-DAG: 00403008 0 NOTYPE LOCAL HIDDEN {{.*}} __init_array_end
// THUMB-DAG: 00403008 4 OBJECT GLOBAL DEFAULT {{.*}} constructed
// THUMB-DAG: __ARMv4PILongBXThunk_main
// THUMB-DAG: __Thumbv4PILongBXThunk___aeabi_read_tp

// EMPTY-DAG: 00403000 0 NOTYPE LOCAL HIDDEN {{.*}} __tdata_start
// EMPTY-DAG: 00403000 0 NOTYPE LOCAL HIDDEN {{.*}} __tdata_end
// EMPTY-DAG: 00403000 0 NOTYPE LOCAL HIDDEN {{.*}} __tbss_start
// EMPTY-DAG: 00403000 0 NOTYPE LOCAL HIDDEN {{.*}} __tbss_end

// CHECK: Elf file type is EXEC
// CHECK: Entry point 0x401004
// CHECK: There are 4 program headers
// CHECK: LOAD 0x001000 0x00401000 {{.*}} R E 0x1000
// CHECK-NEXT: LOAD 0x002000 0x00402000 {{.*}} R 0x1000
// CHECK-NEXT: LOAD 0x003000 0x00403000 {{.*}} RW 0x1000
// CHECK-NEXT: TLS 0x003000 0x00403000 0x00403000 0x00004 0x00028 R 0x20
// CHECK: .init .text .fini
// CHECK: .tdata .preinit_array .init_array .fini_array .data .bss
// CHECK: .tdata .tbss
// CHECK: Relocation section '.rel.data'
// CHECK: 00403014 {{.*}} R_ARM_ABS32 00402000 ro
// CHECK: Symbol table '.symtab'
// CHECK-DAG: 00000000 0 TLS LOCAL DEFAULT {{.*}} initialized
// CHECK-DAG: 00000020 0 TLS LOCAL DEFAULT {{.*}} zero
// CHECK-DAG: 00403000 0 NOTYPE LOCAL HIDDEN {{.*}} __tdata_start
// CHECK-DAG: 00403004 0 NOTYPE LOCAL HIDDEN {{.*}} __tdata_end
// The 28-byte gap before .tbss belongs to neither the zero-fill size nor .data.
// CHECK-DAG: 00403004 0 NOTYPE LOCAL HIDDEN {{.*}} __tbss_start
// CHECK-DAG: 0040300c 0 NOTYPE LOCAL HIDDEN {{.*}} __tbss_end
// CHECK-DAG: 00403018 12 OBJECT GLOBAL DEFAULT {{[0-9]+}} common
// CHECK: Hex dump of section '.init_array'
// CHECK: 0x00403008 08104000 0c104000

//--- layout.s
.section .init,"ax",%progbits
.word 0
.section .fini,"ax",%progbits
.word 0
.text
.global _start
_start:
  .word __tdata_start, __tdata_end, __tbss_start, __tbss_end
  .word pointer, common
.ifdef TLS
  .word initialized(tpoff), zero(tpoff)
.section .tdata,"awT",%progbits
initialized: .word 42
.section .tbss,"awT",%nobits
.p2align 5
zero: .space 8
.endif
.comm common, 12, 4
.section .rodata,"a",%progbits
.global ro
ro: .word 1
.data
pointer: .word ro
.section .init_array.200,"aw",%init_array
.word _start+8
.section .init_array.100,"aw",%init_array
.word _start+4
.section .preinit_array,"aw",%preinit_array
.word _start
.section .fini_array,"aw",%fini_array
.word _start

//--- crt.s
.arch armv4t
.arm
.global _start, __aeabi_read_tp
_start:
  bl main
.type __aeabi_read_tp, %function
__aeabi_read_tp:
  bx lr
  .word __tdata_end, __init_array_start, __init_array_end

//--- applet.c
int unused_data = 1;
volatile int constructed;
_Thread_local int initialized = 7;
_Thread_local int zeroed;

__attribute__((constructor)) void ctor(void) { constructed = 1; }

int main(void) { return constructed + initialized + zeroed; }

//--- custom.ld
ENTRY(_start)
SECTIONS {
  .text 0x8000 : { *(.text) }
  __tdata_start = 0;
  __tdata_end = 0;
  __tbss_start = 0;
  __tbss_end = 0;
}
