// The launcher's program on POSIX systems: GXNovaRun (core/main.cpp) in an executable of its own, beside the game's.

#include "gxnova.h"

extern "C" int GXNovaRun(const GXNovaStart* start);

int main() {
  const GXNovaStart start{sizeof(GXNovaStart), 0};
  return GXNovaRun(&start);
}
