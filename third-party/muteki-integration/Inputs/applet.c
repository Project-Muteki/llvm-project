// Stage 1: keep each property observable even with optimization enabled.
#include <stddef.h>

enum small_enum { Small = 1 };
_Static_assert(sizeof(enum small_enum) == 1, "expected AAPCS short enums");
_Static_assert(sizeof(wchar_t) == 2 && (wchar_t)-1 > 0, "expected unsigned 16-bit wchar_t");

const char probe_rodata[] = "Besta";
const char *volatile probe_pointer = probe_rodata;
volatile unsigned probe_bss;
_Thread_local volatile unsigned probe_tdata = 7;
_Thread_local volatile unsigned probe_tbss;

__attribute__((constructor)) static void probe_ctor(void) {
  probe_bss = 1;
}

int main(void) {
  if (probe_bss != 1 || probe_pointer != probe_rodata || probe_pointer[0] != 'B')
    return 1;
  if (probe_tdata != 7 || probe_tbss != 0)
    return 2;
  probe_tbss = ++probe_tdata;
  return probe_tbss != 8;
}
