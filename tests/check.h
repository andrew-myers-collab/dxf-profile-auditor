// check.h - a small header-only test runner. No test framework download.
// Usage: TEST(name) { CHECK(expr); }  Run all tests, or one test by name.
#pragma once

#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

namespace check {

struct Case {
  const char* name;
  void (*fn)();
};

inline std::vector<Case>& cases() {
  static std::vector<Case> c;
  return c;
}
inline int& failures() {
  static int f = 0;
  return f;
}
inline int& checks() {
  static int n = 0;
  return n;
}

struct Registrar {
  Registrar(const char* name, void (*fn)()) { cases().push_back(Case{name, fn}); }
};

// argv[1] = test name; no argument runs every test.
inline int run_all(int argc, char** argv) {
  int ran = 0;
  for (const Case& c : cases()) {
    if (argc > 1 && std::strcmp(argv[1], c.name) != 0) continue;
    int before = failures();
    c.fn();
    ++ran;
    std::printf("%s %s\n", failures() == before ? "PASS" : "FAIL", c.name);
  }
  if (ran == 0) {
    std::printf("no test named %s\n", argc > 1 ? argv[1] : "(any)");
    return 1;
  }
  std::printf("%d test(s), %d check(s), %d failure(s)\n", ran, checks(), failures());
  return failures() == 0 ? 0 : 1;
}

}  // namespace check

#define TEST(name)                                          \
  static void name();                                       \
  static check::Registrar name##_registrar(#name, &name);   \
  static void name()

#define CHECK(expr)                                                              \
  do {                                                                           \
    ++check::checks();                                                           \
    if (!(expr)) {                                                               \
      ++check::failures();                                                       \
      std::printf("%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #expr);       \
    }                                                                            \
  } while (0)

#define CHECK_NEAR(a, b, eps) CHECK(std::fabs((a) - (b)) <= (eps))
