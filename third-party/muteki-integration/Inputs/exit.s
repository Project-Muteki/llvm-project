@ Linux user-mode exit for the freestanding QEMU calling convention test.
.text
.global _start
_start:
  bl main
  mov r7, #1
  svc #0
