// Stage 8C: link with applet.c compiled with -Dmain=probe_main. Keep the
// original TLS, constructor and data relocation checks in every variant.
#include <errno.h>
#include <math.h>
#include <stdbit.h>
#include <stdlib.h>
#ifdef TEST_MUTEKIX
#include <mutekix/time.h>
#endif

extern int probe_main(void);
extern volatile unsigned probe_bss;
static volatile double input = 81.0;
static volatile unsigned long long dividend = 0x123456789abcdef0ULL;
static volatile unsigned divisor = 37;

static void probe_atexit(void) { probe_bss = 2; }

__attribute__((destructor)) static void probe_dtor(void) {
  if (probe_bss != 2)
    __builtin_trap();
  probe_bss = 3;
}

int main(void) {
  int result = probe_main();
  if (result)
    return result;
  if (dividend / divisor != 0x7df47fccd4ac14ULL)
    return 3;
  if (sqrt(input) != 9.0)
    return 4;
  if (stdc_leading_zeros_uc(divisor) != 2 || stdc_bit_width_ul(divisor) != 6 ||
      stdc_bit_width_ull(dividend) != 61)
    return 5;
  // Exercise newlib's native per-thread errno as well as application TLS.
  errno = 0;
  if (strtol("2147483648", NULL, 10) != 2147483647 || errno != ERANGE)
    return 6;
#ifdef TEST_MUTEKIX
  // Query the default scheduler quantum without starting an RTOS thread.
  if (mutekix_time_get_quantum() != 1000)
    return 7;
#endif
  return atexit(probe_atexit) ? 8 : 0;
}
