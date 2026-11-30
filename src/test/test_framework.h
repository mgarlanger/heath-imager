//! \file test_framework.h
//!
//! Minimal self-contained unit test framework.
//!
//! Usage:
//!
//!     TEST(decode_roundtrip)
//!     {
//!         CHECK(x == 1);           // records failure, continues
//!         CHECK_EQ(a, b);          // records failure with both values, continues
//!         REQUIRE(ptr != nullptr); // records failure, aborts this test
//!         SKIP("no sample images");// marks the test skipped and returns
//!     }
//!
//! Tests register themselves at static-init time; test_main.cpp runs them.
//!

#ifndef __TEST_FRAMEWORK_H__
#define __TEST_FRAMEWORK_H__

#include <cstdint>
#include <functional>
#include <sstream>
#include <string>
#include <vector>

namespace test
{

//! thrown by REQUIRE to abort the current test
struct AbortTest {};

//! thrown by SKIP to mark the current test as skipped
struct SkipTest
{
    std::string reason;
};

struct TestCase
{
    const char           *name;
    const char           *file;
    int                   line;
    std::function<void()> fn;
};

std::vector<TestCase> &registry();

//! record a failed check for the currently running test
void reportFailure(const char *file, int line, const std::string &message);

//! true if --verbose was passed
bool verbose();

struct Registrar
{
    Registrar(const char *name, const char *file, int line, std::function<void()> fn)
    {
        registry().push_back({ name, file, line, fn });
    }
};

//! print helper that shows uint8_t as a number rather than a character
template <typename T>
inline void printValue(std::ostream &os, const T &v) { os << v; }
inline void printValue(std::ostream &os, const uint8_t &v) { os << (unsigned) v; }
inline void printValue(std::ostream &os, const int8_t &v) { os << (int) v; }
inline void printValue(std::ostream &os, const char &v) { os << (int) v; }

template <typename A, typename B>
inline std::string formatEq(const char *exprA, const char *exprB, const A &a, const B &b)
{
    std::ostringstream os;
    os << "CHECK_EQ(" << exprA << ", " << exprB << ") failed: ";
    printValue(os, a);
    os << " != ";
    printValue(os, b);
    return os.str();
}

} // namespace test


#define TEST_CONCAT2(a, b) a##b
#define TEST_CONCAT(a, b)  TEST_CONCAT2(a, b)

#define TEST(name)                                                              \
    static void TEST_CONCAT(test_fn_, name)();                                  \
    static test::Registrar TEST_CONCAT(test_reg_, name)(#name, __FILE__,        \
                                                        __LINE__,               \
                                                        TEST_CONCAT(test_fn_, name)); \
    static void TEST_CONCAT(test_fn_, name)()

#define CHECK(cond)                                                             \
    do {                                                                        \
        if (!(cond))                                                            \
        {                                                                       \
            test::reportFailure(__FILE__, __LINE__, "CHECK(" #cond ") failed"); \
        }                                                                       \
    } while (0)

#define CHECK_MSG(cond, msg)                                                    \
    do {                                                                        \
        if (!(cond))                                                            \
        {                                                                       \
            std::ostringstream test_os_;                                        \
            test_os_ << "CHECK(" #cond ") failed: " << msg;                     \
            test::reportFailure(__FILE__, __LINE__, test_os_.str());            \
        }                                                                       \
    } while (0)

#define CHECK_EQ(a, b)                                                          \
    do {                                                                        \
        const auto test_a_ = (a);                                               \
        const auto test_b_ = (b);                                               \
        if (!(test_a_ == test_b_))                                              \
        {                                                                       \
            test::reportFailure(__FILE__, __LINE__,                             \
                                test::formatEq(#a, #b, test_a_, test_b_));      \
        }                                                                       \
    } while (0)

#define REQUIRE(cond)                                                           \
    do {                                                                        \
        if (!(cond))                                                            \
        {                                                                       \
            test::reportFailure(__FILE__, __LINE__, "REQUIRE(" #cond ") failed"); \
            throw test::AbortTest();                                            \
        }                                                                       \
    } while (0)

#define SKIP(reason)                                                            \
    do {                                                                        \
        std::ostringstream test_os_;                                            \
        test_os_ << reason;                                                     \
        throw test::SkipTest{ test_os_.str() };                                 \
    } while (0)

#endif
