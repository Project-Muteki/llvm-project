# REQUIRES: arm
# RUN: llvm-mc -triple=armv4t-none-eabi -filetype=obj %s -o %t.o
# RUN: ld.lld -m armelf_besta %t.o -o %t
# RUN: llvm-readelf -r -s -x .rodata -x .init_array -x .data %t | FileCheck %s
# RUN: ld.lld -m armelf_besta --gc-sections %t.o -o %t.gc
# RUN: llvm-readelf -r -s -x .rodata -x .init_array -x .data %t.gc | FileCheck %s

## elf2bestape needs the final address of each absolute pointer as well as
## its REL record. The constructor is live only through .init_array, and its
## address must retain the Thumb bit. An undefined weak pointer stays null.
# CHECK: Relocation section '.rel.rodata'
# CHECK: 00402004 {{.*}} R_ARM_TARGET2 00402000 rodata
# CHECK: Relocation section '.rel.init_array'
# CHECK: 00403000 {{.*}} R_ARM_TARGET1 00401011 ctor
# CHECK: Relocation section '.rel.data'
# CHECK: 00403004 {{.*}} R_ARM_ABS32 00402000 rodata
# CHECK-NEXT: 00403008 {{.*}} R_ARM_ABS32 00000000 optional
# CHECK: Symbol table '.symtab'
# CHECK-DAG: 00403000 0 NOTYPE LOCAL HIDDEN {{.*}} __init_array_start
# CHECK-DAG: 00403004 0 NOTYPE LOCAL HIDDEN {{.*}} __init_array_end
# CHECK-DAG: 00403004 0 NOTYPE GLOBAL DEFAULT {{.*}} pointer
# CHECK-DAG: 00000000 0 NOTYPE WEAK DEFAULT UND optional

## TARGET2 (as used for exception typeinfo) is relative, not a PE fixup:
## 0x402000 - 0x402004 = -4. TARGET1 and ABS32 are absolute.
# CHECK: Hex dump of section '.rodata':
# CHECK-NEXT: 0x00402000 2a000000 fcffffff
# CHECK: Hex dump of section '.init_array':
# CHECK-NEXT: 0x00403000 11104000
# CHECK: Hex dump of section '.data':
# CHECK-NEXT: 0x00403004 00204000 00000000

.text
.globl _start, ctor, rodata, pointer
_start:
  bx lr
  .word pointer, __init_array_start, __init_array_end

.section .text.ctor,"ax",%progbits
.thumb
.thumb_func
ctor:
  bx lr

.section .rodata,"a",%progbits
rodata:
  .word 42
  .word rodata(target2)

.section .init_array,"aw",%init_array
  .word ctor(target1)

.data
.weak optional
pointer:
  .word rodata, optional
