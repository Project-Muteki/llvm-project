// Compile once as C (caller) and once as C++ (callee), swapping compilers.
#ifndef __cplusplus
typedef __WCHAR_TYPE__ wchar_t;
#define static_assert _Static_assert
#endif

enum Kind { First = 1, Last = 255 };
struct Record {
  unsigned char id;
  enum Kind kind;
  wchar_t value;
};

static_assert(sizeof(struct Record) == 4, "record must fit in one register");
static_assert((wchar_t)-1 > 0, "expected unsigned wchar_t");

#ifdef __cplusplus
extern "C" Record transform(Record r, Kind kind, wchar_t value) {
  if (r.id != 42 || r.kind != Last || r.value != 0x8123 || kind != First ||
      value != 0xfedc)
    return {};
  return {43, kind, value};
}
#else
extern struct Record transform(struct Record, enum Kind, wchar_t);

int main(void) {
  struct Record r = {42, Last, 0x8123};
  r = transform(r, First, 0xfedc);
  return r.id != 43 || r.kind != First || r.value != 0xfedc;
}
#endif
