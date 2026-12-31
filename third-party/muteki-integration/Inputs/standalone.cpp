// Stage 8D: link with the Stage 8C probes, renaming their entry points.
#include <cstdint>
#include <cwchar>
#include <cstdio>
#include <exception>
#include <memory_resource>
#include <string>
#include <typeinfo>

extern "C" int check_c();
static volatile int state;
static thread_local int tls = 7;

struct Lifetime {
  int id;
  explicit Lifetime(int n) : id(n) {
    if (state != n - 1)
      __builtin_trap();
    state = n;
  }
  ~Lifetime() {
    if (state != id || tls != 11)
      __builtin_trap();
    state = id - 1;
  }
};
static Lifetime global(1);
__attribute__((noinline)) static Lifetime &local() {
  static Lifetime instance(2);
  return instance;
}

// Runs after both registered C++ destructors, before TLS teardown.
extern "C" __attribute__((destructor)) void check_destroyed() {
  if (state != 0)
    __builtin_trap();
}

struct Base {
  virtual ~Base() = default;
};
struct Derived : Base {
  int value = 42;
};
struct Cleanup {
  ~Cleanup() { tls += 3; }
};
__attribute__((noinline)) static void raise_exception() {
  Cleanup cleanup;
  throw Derived();
}
__attribute__((noinline)) static void rethrow_exception() {
  try {
    raise_exception();
  } catch (const Base &b) {
    if (!dynamic_cast<const Derived *>(&b) || typeid(b) != typeid(Derived) || tls != 10)
      __builtin_trap();
    ++tls;
    throw;
  }
}

int main() {
  int result = check_c();
  if (result)
    return result;
  if (state != 1 || tls != 7 || local().id != 2 || local().id != 2 || state != 2)
    return 9;
  static_assert(sizeof(wchar_t) == 2);
  std::wstring wide(40, L'\u03bb');
  if (std::wcslen(wide.c_str()) != 40 || wide.back() != L'\u03bb')
    return 10;
  auto *resource = std::pmr::get_default_resource();
  if (std::pmr::set_default_resource(nullptr) != resource)
    return 11;
  void *p = resource->allocate(17, 64);
  if (reinterpret_cast<std::uintptr_t>(p) % 64)
    return 12;
  resource->deallocate(p, 17, 64);
  try {
    rethrow_exception();
  } catch (const Derived &d) {
    return d.value == 42 && tls == 11 && !std::uncaught_exceptions() ? 0 : 13;
  }
  return 14;
}
