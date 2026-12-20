/*
 * PicoOS unit-test harness. Header-only, C11, no dependencies beyond libc.
 * The same test sources run on the host (tools/run_host_tests.py) and on the
 * device (a component's selftest entry point).
 *
 *   POS_TEST(mq_put_get) {
 *       POS_REQUIRE(q != NULL);          // stops this case on failure
 *       POS_EXPECT_EQ_INT(n, 3);         // records the failure, keeps going
 *   }
 *   static const PosTestCase k_cases[] = { POS_CASE(mq_put_get), ... };
 *   const PosTestSuite pos_core_suite_mq = POS_SUITE("mq", k_cases);
 *
 * Output, one line per case:
 *   TEST mq.mq_put_get PASS
 *   TEST mq.mq_put_get FAIL pos_mq_test.c:41 n == 3 (got 2, want 3)
 * and one summary line:
 *   TESTS run=12 failed=0
 */
#pragma once

#include <stdio.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int failures;          // failed expectations in the current case
    char first[160];       // text of the first failure in the current case
} PosTestCtx;

typedef struct {
    const char* name;
    void (*fn)(PosTestCtx* pos_test_ctx_);
} PosTestCase;

typedef struct {
    const char* name;
    const PosTestCase* cases;
    int count;
} PosTestSuite;

typedef struct {
    int run;
    int failed;
} PosTestResult;

#define POS_TEST(name) static void name(PosTestCtx* pos_test_ctx_)
#define POS_CASE(name) { #name, name }
#define POS_SUITE(name, cases) { name, cases, (int)(sizeof(cases) / sizeof((cases)[0])) }

static inline const char* pos_test_basename_(const char* path) {
    const char* base = path;
    for (const char* p = path; *p != '\0'; p++) {
        if (*p == '/' || *p == '\\') base = p + 1;
    }
    return base;
}

static inline void pos_test_fail_(PosTestCtx* ctx, const char* file, int line, const char* expr,
                                  long got, long want, int has_values) {
    if (ctx->failures++ == 0) {
        if (has_values) {
            snprintf(ctx->first, sizeof(ctx->first), "%s:%d %s (got %ld, want %ld)",
                     pos_test_basename_(file), line, expr, got, want);
        } else {
            snprintf(ctx->first, sizeof(ctx->first), "%s:%d %s", pos_test_basename_(file), line, expr);
        }
    }
}

#define POS_EXPECT(cond) \
    do { \
        if (!(cond)) pos_test_fail_(pos_test_ctx_, __FILE__, __LINE__, #cond, 0, 0, 0); \
    } while (0)

#define POS_REQUIRE(cond) \
    do { \
        if (!(cond)) { \
            pos_test_fail_(pos_test_ctx_, __FILE__, __LINE__, #cond, 0, 0, 0); \
            return; \
        } \
    } while (0)

#define POS_EXPECT_EQ_INT(got, want) \
    do { \
        const long pos_test_g_ = (long)(got); \
        const long pos_test_w_ = (long)(want); \
        if (pos_test_g_ != pos_test_w_) { \
            pos_test_fail_(pos_test_ctx_, __FILE__, __LINE__, #got " == " #want, pos_test_g_, pos_test_w_, 1); \
        } \
    } while (0)

/// Runs every case of every suite. `only` filters by suite name when not NULL.
static inline PosTestResult pos_test_run(const PosTestSuite* const* suites, int suite_count,
                                         const char* only) {
    PosTestResult res = { 0, 0 };
    for (int s = 0; s < suite_count; s++) {
        const PosTestSuite* suite = suites[s];
        if (only != NULL && strcmp(only, suite->name) != 0) continue;
        for (int c = 0; c < suite->count; c++) {
            PosTestCtx ctx;
            ctx.failures = 0;
            ctx.first[0] = '\0';
            suite->cases[c].fn(&ctx);
            res.run++;
            if (ctx.failures == 0) {
                printf("TEST %s.%s PASS\n", suite->name, suite->cases[c].name);
            } else {
                res.failed++;
                printf("TEST %s.%s FAIL %s\n", suite->name, suite->cases[c].name, ctx.first);
            }
            fflush(stdout);
        }
    }
    printf("TESTS run=%d failed=%d\n", res.run, res.failed);
    fflush(stdout);
    return res;
}

#ifdef __cplusplus
}
#endif
