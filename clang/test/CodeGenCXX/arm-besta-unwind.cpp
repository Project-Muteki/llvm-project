// REQUIRES: arm-registered-target
// RUN: %clang --target=arm-besta-none-eabi -O2 -c %s -o %t.o
// RUN: llvm-readobj --relocations --unwind %t.o | FileCheck %s

// The SDK uses Arm EHABI. A cleanup and a typed catch need an unwind index,
// a personality routine and a TARGET2 reference to the exception typeinfo.
// CHECK-DAG: R_ARM_CALL __cxa_throw
// CHECK-DAG: R_ARM_CALL _ZN5GuardD1Ev
// CHECK-DAG: R_ARM_CALL __cxa_end_cleanup
// CHECK-DAG: R_ARM_CALL __cxa_begin_catch
// CHECK-DAG: R_ARM_CALL __cxa_end_catch
// CHECK-DAG: R_ARM_PREL31 __gxx_personality_v0
// CHECK-DAG: R_ARM_TARGET2 _ZTIi
// CHECK: UnwindIndexTable {
// CHECK: SectionName: .ARM.exidx
// CHECK-DAG: FunctionName: _Z11catch_errori
// CHECK-DAG: FunctionName: _ZL11raise_errori
// CHECK-DAG: ExceptionHandlingTable: .ARM.extab
// CHECK-DAG: ExceptionHandlingTable: .ARM.extab

struct Guard {
  ~Guard() noexcept;
};

__attribute__((noinline)) static void raise_error(int value) {
  Guard guard;
  throw value;
}

int catch_error(int value) {
  try {
    raise_error(value);
  } catch (int error) {
    return error;
  }
  return 0;
}
