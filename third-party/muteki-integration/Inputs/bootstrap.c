// Freestanding Stage 8B probe. No SDK startup, libc, OS services or libgcc.
#include <muteki/loader.h>
#include <newlib.h>
#include <osdep/utls.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/tsrctl.h>
#include <unwind.h>

#if !defined(__bestaeabi__) || !defined(__ARM_ARCH_4T__) || !defined(__SOFTFP__)
#error Expected the Besta Armv4T soft-float ABI
#endif
#if !defined(_WANT_REENT_THREAD_LOCAL) || !defined(_HAVE_INITFINI_ARRAY)
#error Expected generated Muteki newlib headers
#endif
_Static_assert(sizeof(wchar_t) == 2 && (wchar_t)-1 > 0, "Besta wchar_t");
_Static_assert(sizeof(enum { Small }) == 1, "Besta short enums");

// These are the only libc dependencies of the selected runtime members.
void *memcpy(void *dst, const void *src, size_t n) {
  for (size_t i = 0; i < n; ++i)
    ((unsigned char *)dst)[i] = ((const unsigned char *)src)[i];
  return dst;
}

void *memset(void *dst, int value, size_t n) {
  for (size_t i = 0; i < n; ++i)
    ((unsigned char *)dst)[i] = value;
  return dst;
}

void abort(void) { __builtin_trap(); }

struct trace {
  uintptr_t caller;
  unsigned frames;
};

static _Unwind_Reason_Code visit(struct _Unwind_Context *ctx, void *arg) {
  struct trace *trace = arg;
  uint64_t value;
  // Arm7TDMI has no VFP: even explicit register access must not execute VFP.
  if (_Unwind_VRS_Get(ctx, _UVRSC_VFP, 0, _UVRSD_DOUBLE, &value) !=
      _UVRSR_FAILED)
    return _URC_FAILURE;
  if (++trace->frames == 1)
    return _URC_NO_REASON;
  return _Unwind_GetIP(ctx) == trace->caller ? _URC_NORMAL_STOP : _URC_FAILURE;
}

__attribute__((noinline)) static int walk(void) {
  struct trace trace = {(uintptr_t)__builtin_return_address(0) & ~1u, 0};
  return _Unwind_Backtrace(visit, &trace) == _URC_NORMAL_STOP &&
         trace.frames == 2;
}

// Volatile inputs prevent constant folding of the calls under test.
static volatile uint32_t dividend = 0xfedcba98, divisor = 37;
static volatile int32_t negative = -1000;
static volatile uint64_t wide = 0x123456789abcdef0ULL, factor = 0x12345;
static volatile double x = 7.5, y = 2.0;
static volatile float f = 1.25f;

__attribute__((noinline)) static int probe(void) {
  uint32_t a = dividend, b = divisor;
  int32_t s = negative;
  if (a / b != 0x6e35efd || a % b != 7 || s / (int)b != -27 || s % (int)b != -1)
    return 1;
  uint64_t c = wide, d = factor;
  if (c / d != 0x100005b00205ULL || c % d != 42135 ||
      -(int64_t)c / (int64_t)d != -0x100005b00205LL)
    return 2;
  double lhs = x, rhs = y;
  float single = f;
  if ((int)((lhs + rhs) * rhs) != 19 || lhs / rhs != 3.75 ||
      single * single != 1.5625f)
    return 3;
  return walk() ? 0 : 4;
}

// Always enter the PE in Arm state, including for a Thumb-1 caller.
__attribute__((target("arm"))) int _start(void) { return probe(); }
