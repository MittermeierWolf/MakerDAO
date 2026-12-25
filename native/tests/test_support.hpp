#pragma once

// Shared harness for the native test executables.
//
// Failure protocol: CHECK / CHECK_MSG / CHECK_NEAR throw Failure with
// "<file>:<line>: check failed: ..." so a test function stops at the first
// failing assertion (or a named case list continues with the next case). The
// run() wrappers catch Failure and any unexpected exception, print one
// standardized "FAIL <suite>: ..." line to stderr, and return a non-zero exit
// code. Successful runs print "<suite> tests passed" and return 0.

#include <cmath>
#include <cstdio>
#include <exception>
#include <initializer_list>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace dao::test {

struct Failure : std::runtime_error {
  explicit Failure(std::string message) : std::runtime_error(std::move(message)) {}
};

struct Skip {
  std::string reason;
};

[[noreturn]] inline void fail_message(std::string_view message, const char* file, int line) {
  throw Failure(std::string(file) + ":" + std::to_string(line) + ": " + std::string(message));
}

[[noreturn]] inline void fail_check(std::string_view expression, const char* file, int line) {
  fail_message("check failed: CHECK(" + std::string(expression) + ")", file, line);
}

[[noreturn]] inline void fail_check_message(std::string_view expression, std::string_view message,
                                            const char* file, int line) {
  fail_message("check failed: CHECK(" + std::string(expression) + "): " + std::string(message),
               file, line);
}

[[noreturn]] inline void fail_text(std::string_view actual, std::string_view expected,
                                   std::string_view actual_expression,
                                   std::string_view expected_expression, std::string_view message,
                                   const char* file, int line) {
  std::ostringstream out;
  out << "check failed: CHECK_TEXT(" << actual_expression << ", " << expected_expression
      << "): " << message << " (got \"" << actual << "\", wanted \"" << expected << "\")";
  fail_message(out.str(), file, line);
}

[[noreturn]] inline void fail_near(std::string_view actual_expression,
                                   std::string_view expected_expression,
                                   std::string_view tolerance_expression, double actual,
                                   double expected, double tolerance, const char* file, int line,
                                   std::string_view message = {}) {
  std::ostringstream out;
  out << "check failed: CHECK_NEAR(" << actual_expression << ", " << expected_expression << ", "
      << tolerance_expression << ") (got " << actual << ", expected " << expected << ", tolerance "
      << tolerance;
  if (!message.empty()) {
    out << "): " << message;
  } else {
    out << ')';
  }
  fail_message(out.str(), file, line);
}

[[noreturn]] inline void skip(std::string_view reason) { throw Skip{std::string(reason)}; }

using TestFunction = void (*)();

struct TestCase {
  std::string_view name;
  TestFunction function;
};

inline void print_failure(std::string_view suite, std::string_view message) {
  std::fprintf(stderr, "FAIL %.*s: %s\n", static_cast<int>(suite.size()), suite.data(),
               std::string(message).c_str());
}

template <typename Body>
int run(std::string_view suite, Body&& body) {
  try {
    body();
  } catch (const Skip& skipped) {
    std::printf("SKIP %.*s: %s\n", static_cast<int>(suite.size()), suite.data(),
                skipped.reason.c_str());
    return 0;
  } catch (const Failure& failure) {
    print_failure(suite, failure.what());
    return 1;
  } catch (const std::exception& error) {
    print_failure(suite, std::string("unexpected exception: ") + error.what());
    return 1;
  } catch (...) {
    print_failure(suite, "unknown exception");
    return 1;
  }
  std::printf("%.*s tests passed\n", static_cast<int>(suite.size()), suite.data());
  return 0;
}

inline int run(std::string_view suite, std::initializer_list<TestCase> cases) {
  std::size_t failed = 0;
  for (const auto& test : cases) {
    try {
      test.function();
    } catch (const Skip& skipped) {
      std::printf("SKIP %.*s/%.*s: %s\n", static_cast<int>(suite.size()), suite.data(),
                  static_cast<int>(test.name.size()), test.name.data(), skipped.reason.c_str());
      continue;
    } catch (const Failure& failure) {
      ++failed;
      std::fprintf(stderr, "FAIL %.*s/%.*s: %s\n", static_cast<int>(suite.size()), suite.data(),
                   static_cast<int>(test.name.size()), test.name.data(), failure.what());
      continue;
    } catch (const std::exception& error) {
      ++failed;
      std::fprintf(stderr, "FAIL %.*s/%.*s: unexpected exception: %s\n",
                   static_cast<int>(suite.size()), suite.data(), static_cast<int>(test.name.size()),
                   test.name.data(), error.what());
      continue;
    } catch (...) {
      ++failed;
      std::fprintf(stderr, "FAIL %.*s/%.*s: unknown exception\n", static_cast<int>(suite.size()),
                   suite.data(), static_cast<int>(test.name.size()), test.name.data());
      continue;
    }
  }
  if (failed != 0) {
    std::fprintf(stderr, "%.*s: %zu of %zu test(s) failed\n", static_cast<int>(suite.size()),
                 suite.data(), failed, cases.size());
    return 1;
  }
  std::printf("%.*s: all %zu tests passed\n", static_cast<int>(suite.size()), suite.data(),
              cases.size());
  return 0;
}

}  // namespace dao::test

#define CHECK(condition)                                       \
  do {                                                         \
    if (!(condition)) {                                        \
      ::dao::test::fail_check(#condition, __FILE__, __LINE__); \
    }                                                          \
  } while (false)

#define CHECK_MSG(condition, message)                                             \
  do {                                                                            \
    if (!(condition)) {                                                           \
      ::dao::test::fail_check_message(#condition, (message), __FILE__, __LINE__); \
    }                                                                             \
  } while (false)

#define CHECK_TEXT(actual, expected, message)                                                   \
  do {                                                                                          \
    const std::string dao_test_actual = (actual);                                               \
    const std::string dao_test_expected = (expected);                                           \
    if (dao_test_actual != dao_test_expected) {                                                 \
      ::dao::test::fail_text(dao_test_actual, dao_test_expected, #actual, #expected, (message), \
                             __FILE__, __LINE__);                                               \
    }                                                                                           \
  } while (false)

#define CHECK_NEAR(actual, expected, tolerance)                                                  \
  do {                                                                                           \
    const double dao_test_actual = static_cast<double>(actual);                                  \
    const double dao_test_expected = static_cast<double>(expected);                              \
    const double dao_test_tolerance = static_cast<double>(tolerance);                            \
    if (!(std::fabs(dao_test_actual - dao_test_expected) <= dao_test_tolerance)) {               \
      ::dao::test::fail_near(#actual, #expected, #tolerance, dao_test_actual, dao_test_expected, \
                             dao_test_tolerance, __FILE__, __LINE__);                            \
    }                                                                                            \
  } while (false)

#define CHECK_NEAR_MSG(actual, expected, tolerance, message)                                     \
  do {                                                                                           \
    const double dao_test_actual = static_cast<double>(actual);                                  \
    const double dao_test_expected = static_cast<double>(expected);                              \
    const double dao_test_tolerance = static_cast<double>(tolerance);                            \
    if (!(std::fabs(dao_test_actual - dao_test_expected) <= dao_test_tolerance)) {               \
      ::dao::test::fail_near(#actual, #expected, #tolerance, dao_test_actual, dao_test_expected, \
                             dao_test_tolerance, __FILE__, __LINE__, (message));                 \
    }                                                                                            \
  } while (false)
