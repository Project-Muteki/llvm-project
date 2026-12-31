// REQUIRES: arm-registered-target
// RUN: %clang --target=arm-none-bestaeabi -S -emit-llvm %s -o - | FileCheck %s --check-prefixes=BESTA,CALLER
// RUN: %clang --target=arm-besta-none-eabi -x c++ -S -emit-llvm %s -o - | FileCheck %s --check-prefixes=BESTA,CALLEE
// RUN: %clang --target=arm-none-eabi -S -emit-llvm %s -o - | FileCheck %s --check-prefix=PLAIN

// The C caller and C++ callee must agree on a single register for Record in
// each direction, and zero-extend both narrow arguments. The constants 255
// and 0xfedc print as -1 and -292 in i8 and i16 IR. Plain Arm EABI uses a
// larger record and returns it indirectly.
// BESTA: %struct.Record = type { i8, i8, i16 }
// CALLER: call i32 @transform([1 x i32] {{[^,]+}}, i8 noundef zeroext -1, i16 noundef zeroext -292)
// CALLEE: define {{.*}}i32 @transform([1 x i32] {{[^,]+}}, i8 noundef zeroext {{[^,]+}}, i16 noundef zeroext
// PLAIN: %struct.Record = type { i8, i32, i32 }
// PLAIN: call void @transform(ptr {{.*}}sret(%struct.Record){{[^,]*}}, [3 x i32] {{[^,]+}}, i32 noundef 255, i32 noundef 65244)

#ifndef __cplusplus
typedef __WCHAR_TYPE__ wchar_t;
#endif

enum Kind { First = 1, Last = 255 };
struct Record {
  unsigned char id;
  enum Kind kind;
  wchar_t value;
};

#ifdef __cplusplus
extern "C" Record transform(Record r, Kind kind, wchar_t value) {
  return {r.id, kind, value};
}
#else
extern struct Record transform(struct Record, enum Kind, wchar_t);
struct Record call(struct Record r) { return transform(r, Last, 0xfedc); }
#endif
