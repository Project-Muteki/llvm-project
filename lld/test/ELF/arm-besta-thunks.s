# REQUIRES: arm
# RUN: llvm-mc -triple=armv4t-none-eabi -filetype=obj %s -o %t.o
# RUN: ld.lld -m armelf_besta --gc-sections %t.o -o %t
# RUN: llvm-readelf -l %t | FileCheck %s --check-prefix=LOAD
# RUN: llvm-objdump -dr --no-show-raw-insn %t | FileCheck %s
# RUN: ld.lld -m armelf --gc-sections %t.o -o %t.plain
# RUN: llvm-objdump -d %t.plain | FileCheck %s --check-prefix=PLAIN

## The converter requires a writable load even after collecting .data.
# LOAD:      LOAD 0x001000 0x00401000 {{.*}} R E 0x1000
# LOAD-NEXT: LOAD 0x002000 0x00402000 {{.*}} 0x00004 0x00004 RW 0x1000

## Link without --pic-veneer. Synthetic literals have no input relocation for
## the converter to rebase, so both transitions must use PC-relative offsets.
# CHECK:      bl {{.*}} <__ARMv4PILongBXThunk_thumb_fn>
# CHECK-NEXT: R_ARM_CALL thumb_fn
# CHECK:      bl {{.*}} <__Thumbv4PILongBXThunk_arm_fn>
# CHECK-NEXT: R_ARM_THM_CALL arm_fn

## Thumb address 0x401009 - (0x401010 + 8).
# CHECK-LABEL: <__ARMv4PILongBXThunk_thumb_fn>:
# CHECK:       401010: add r12, pc, r12
# CHECK-NEXT:  bx r12
# CHECK-NEXT:  .word 0xfffffff1

## Arm address 0x401004 - (0x401024 + 8).
# CHECK-LABEL: <__Thumbv4PILongBXThunk_arm_fn>:
# CHECK-NEXT:  bx pc
# CHECK:       401024: add pc, r12, pc
# CHECK-NEXT:  .word 0xffffffd8

# PLAIN: <__ARMv4ABSLongBXThunk_thumb_fn>:
# PLAIN: <__Thumbv4ABSLongBXThunk_arm_fn>:

.arch armv4t
.arm
.global _start, arm_fn, thumb_fn
_start:
  bl thumb_fn
.type arm_fn, %function
arm_fn:
  bx lr
.thumb
.thumb_func
thumb_fn:
  bl arm_fn
.data
  .word _start
