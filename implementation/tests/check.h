// Minimal test helper for CTest executables (no extra test framework).
#pragma once

#include <cstdio>

namespace testing_min {
inline int& failures() {
  static int n = 0;
  return n;
}
}  // namespace testing_min

#define CHECK(cond)                                                              \
  do {                                                                           \
    if (!(cond)) {                                                               \
      std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); \
      ++testing_min::failures();                                                 \
    }                                                                            \
  } while (0)

#define RUN(test)                                   \
  do {                                              \
    std::fprintf(stderr, "[ RUN  ] %s\n", #test);   \
    test();                                         \
  } while (0)

#define TEST_RESULT()                                                         \
  (std::fprintf(stderr, testing_min::failures() ? "FAILED (%d)\n" : "PASSED\n", \
                testing_min::failures()),                                     \
   testing_min::failures() ? 1 : 0)
