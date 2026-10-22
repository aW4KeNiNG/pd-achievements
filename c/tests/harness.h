#ifndef PDA_TEST_HARNESS_H
#define PDA_TEST_HARNESS_H
#include <stdio.h>
#include <string.h>
#include "fake_pd.h"

#ifndef TEST_TEARDOWN
#define TEST_TEARDOWN ((void)0)
#endif

static int harness_failures = 0;
static int harness_tests = 0;
static int harness_current_failed = 0;

#define TEST(name) static void name(void)

#define FAIL_AT(msg) do { printf("    FAIL %s:%d: %s\n", __FILE__, __LINE__, msg); harness_current_failed = 1; return; } while (0)
#define ASSERT_TRUE(c) do { if (!(c)) FAIL_AT("expected true: " #c); } while (0)
#define ASSERT_FALSE(c) do { if (c) FAIL_AT("expected false: " #c); } while (0)
#define ASSERT_NULL(p) do { if ((p) != NULL) FAIL_AT("expected NULL: " #p); } while (0)
#define ASSERT_NOT_NULL(p) do { if ((p) == NULL) FAIL_AT("expected non-NULL: " #p); } while (0)
#define ASSERT_EQ_INT(a, b) do { long _a = (long)(a), _b = (long)(b); if (_a != _b) { \
	printf("    FAIL %s:%d: %s == %s (%ld != %ld)\n", __FILE__, __LINE__, #a, #b, _a, _b); harness_current_failed = 1; return; } } while (0)
#define ASSERT_EQ_STR(a, b) do { const char* _a = (a); const char* _b = (b); \
	if (_a == NULL || _b == NULL || strcmp(_a, _b) != 0) { \
	printf("    FAIL %s:%d: %s == %s (\"%s\" != \"%s\")\n", __FILE__, __LINE__, #a, #b, _a ? _a : "(null)", _b ? _b : "(null)"); harness_current_failed = 1; return; } } while (0)
#define ASSERT_NEAR(a, b, eps) do { double _a = (a), _b = (b); if (_a - _b > (eps) || _b - _a > (eps)) { \
	printf("    FAIL %s:%d: %s ~= %s (%f != %f)\n", __FILE__, __LINE__, #a, #b, _a, _b); harness_current_failed = 1; return; } } while (0)

#define RUN(name) do { \
	harness_current_failed = 0; \
	fake_pd_reset(); \
	name(); \
	TEST_TEARDOWN; \
	if (fake_alloc_live() != 0) { printf("    FAIL %s: %d blocks leaked\n", #name, fake_alloc_live()); harness_current_failed = 1; } \
	if (fake_error_count() != 0) { printf("    FAIL %s: pd->system->error called\n", #name); harness_current_failed = 1; } \
	harness_tests++; if (harness_current_failed) harness_failures++; \
	printf("  %s %s\n", harness_current_failed ? "FAIL" : "ok  ", #name); \
} while (0)

#define TEST_MAIN(body) int main(void) { fake_pd_create(); body; \
	if (harness_failures) { printf("FAILED %d/%d\n", harness_failures, harness_tests); return 1; } \
	printf("OK %d tests\n", harness_tests); return 0; }

#endif
