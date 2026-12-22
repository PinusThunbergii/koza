#ifndef KOZA_TESTS_CHECK_H
#define KOZA_TESTS_CHECK_H
// Checks for the host tests: on failure, the file, the line, the expression
// and, for comparisons, both values; then abort, so ctest marks the test
// failed and the sanitizers' stack trace follows. Active whatever NDEBUG says.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define CHECK(cond)                                                                                \
    do {                                                                                           \
        if (!(cond)) {                                                                             \
            fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #cond);               \
            abort();                                                                               \
        }                                                                                          \
    } while (0)

// Integers, enums and booleans, compared as long long.
#define CHECK_EQ(a, b)                                                                             \
    do {                                                                                           \
        const long long check_a_ = (long long)(a), check_b_ = (long long)(b);                      \
        if (check_a_ != check_b_) {                                                                \
            fprintf(stderr, "%s:%d: CHECK_EQ(%s, %s): %lld (%#llx) != %lld (%#llx)\n", __FILE__,   \
                    __LINE__, #a, #b, check_a_, (unsigned long long)check_a_, check_b_,            \
                    (unsigned long long)check_b_);                                                 \
            abort();                                                                               \
        }                                                                                          \
    } while (0)

// Floating point: |a - b| <= tolerance.
#define CHECK_NEAR(a, b, tolerance)                                                                \
    do {                                                                                           \
        const double check_a_ = (double)(a), check_b_ = (double)(b);                               \
        if (!(fabs(check_a_ - check_b_) <= (double)(tolerance))) {                                 \
            fprintf(stderr, "%s:%d: CHECK_NEAR(%s, %s, %s): %g and %g differ by %g\n", __FILE__,   \
                    __LINE__, #a, #b, #tolerance, check_a_, check_b_, fabs(check_a_ - check_b_));  \
            abort();                                                                               \
        }                                                                                          \
    } while (0)
#endif
