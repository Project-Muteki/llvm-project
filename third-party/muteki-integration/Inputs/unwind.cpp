// Exercise the SDK unwinder across a real call frame, including a cleanup.
#include <cstdint>

static volatile std::uint32_t state;

extern "C" __attribute__((constructor)) void probe_ctor() { state = 1; }

struct Guard {
  ~Guard() { state = 2; }
};

__attribute__((noinline)) static void raise_error() {
  Guard guard;
  throw static_cast<int>(state);
}

int main() {
  try {
    raise_error();
  } catch (int value) {
    return value != 1 || state != 2;
  }
  return 3;
}
