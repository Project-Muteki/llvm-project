# REQUIRES: arm
# RUN: split-file %s %t
# RUN: llvm-mc -triple=armv4t-none-eabi -filetype=obj %t/main.s -o %t/main.o
# RUN: ld.lld -m armelf_besta --build-id %t/main.o -o %t/a
# RUN: llvm-readelf -h -S -l -s -r %t/a | FileCheck %s --implicit-check-not=RELA
# RUN: ld.lld -m armelf_besta -r %t/main.o -o %t/partial
# RUN: llvm-readelf -h -s %t/partial | FileCheck %s --check-prefix=PARTIAL
# RUN: ld.lld -m armelf_besta -T %t/extra.ld %t/main.o -o %t/extra
# RUN: llvm-readelf -l -s %t/extra | FileCheck %s --check-prefix=EXTRA
# RUN: ld.lld -m armelf_besta -T %t/insert.ld %t/main.o -o %t/insert
# RUN: llvm-readelf -l %t/insert | FileCheck %s --check-prefix=INSERT
# RUN: not ld.lld -m armelf_besta -pie %t/main.o -o %t/pie 2>&1 | FileCheck %s --check-prefix=PIE

## The converter expects little-endian ELF32 with EABI5 soft-float flags.
# CHECK: Class: ELF32
# CHECK: Data: 2's complement, little endian
# CHECK: Machine: ARM
# CHECK: Flags: 0x5000200

## No header-only load, PT_NOTE (even with --build-id), GNU_STACK or RELRO.
# CHECK: Elf file type is EXEC
# CHECK: Entry point 0x401000
# CHECK: There are 5 program headers
# CHECK: LOAD 0x001000 0x00401000 {{.*}} R E 0x1000
# CHECK-NEXT: LOAD 0x002000 0x00402000 {{.*}} R 0x1000
# CHECK-NEXT: LOAD 0x003000 0x00403000 {{.*}} RW 0x1000
# CHECK-NEXT: TLS 0x003000 0x00403000 0x00403000 0x00000 0x00008 R 0x4
## One unwind index entry plus its sentinel. The SDK looks up the same range
## through the boundary symbols rather than reading the program headers.
# CHECK-NEXT: EXIDX {{0x[0-9a-f]+}} 0x[[#%x,EXIDX:]] {{0x[0-9a-f]+}} 0x00010 0x00010 R 0x4
# CHECK: Relocation section '.rel.data'
# CHECK: R_ARM_ABS32 00401000 _start
# CHECK: Symbol table '.symtab'
# CHECK-DAG: [[#%.8x,EXIDX]] 0 NOTYPE LOCAL HIDDEN {{.*}} __exidx_start
# CHECK-DAG: [[#%.8x,EXIDX+16]] 0 NOTYPE LOCAL HIDDEN {{.*}} __exidx_end
## Empty TLS templates and empty arrays must refer to mapped memory, not
## the unmapped header. .tbss consumes no regular data addresses.
# CHECK-DAG: 00403000 0 NOTYPE LOCAL HIDDEN {{.*}} __tdata_start
# CHECK-DAG: 00403000 0 NOTYPE LOCAL HIDDEN {{.*}} __tdata_end
# CHECK-DAG: 00403000 0 NOTYPE LOCAL HIDDEN {{.*}} __tbss_start
# CHECK-DAG: 00403008 0 NOTYPE LOCAL HIDDEN {{.*}} __tbss_end
# CHECK-DAG: 00403000 0 NOTYPE LOCAL HIDDEN {{.*}} __preinit_array_start
# CHECK-DAG: 00403000 0 NOTYPE LOCAL HIDDEN {{.*}} __preinit_array_end
# CHECK-DAG: 00401000 0 NOTYPE LOCAL HIDDEN {{.*}} __executable_start
# CHECK-DAG: 00403000 0 NOTYPE GLOBAL DEFAULT {{.*}} __data_start
# CHECK-DAG: 00403004 0 NOTYPE LOCAL HIDDEN {{.*}} __bss_start__
# CHECK-DAG: 00403008 0 NOTYPE LOCAL HIDDEN {{.*}} __bss_end__

# PARTIAL: Type: REL
# PARTIAL: UND __tbss_end
# EXTRA: Entry point 0x401000
# EXTRA: 00403008 0 NOTYPE LOCAL HIDDEN {{.*}} __tbss_end
# EXTRA: 0000002a 0 NOTYPE GLOBAL DEFAULT ABS extra
# INSERT: Entry point 0x401000
# INSERT: .tdata .data .besta_marker .bss
# PIE: error: armelf_besta requires a static executable

#--- main.s
.text
.global _start
_start:
  .fnstart
  bx lr
  .cantunwind
  .fnend
  .word __tdata_start, __tdata_end, __tbss_start, __tbss_end
  .word __preinit_array_start, __preinit_array_end
  .word __exidx_start, __exidx_end
  .word __executable_start, __data_start, __bss_start__, __bss_end__
.section .tbss,"awT",%nobits
.p2align 2
.space 8
.data
.word _start
.bss
.space 1

#--- extra.ld
extra = 42;

#--- insert.ld
SECTIONS { .besta_marker : { LONG(0x12345678) } } INSERT AFTER .data;
