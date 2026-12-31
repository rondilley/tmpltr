#ifndef TEST_FRAMEWORK_H
#define TEST_FRAMEWORK_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* Test statistics */
static int tests_run = 0;
static int tests_passed = 0;
static int tests_failed = 0;
static int assertions_made = 0;

/* Test context */
static char current_test[256] = "";
static char test_output[4096] = "";

/* ANSI color codes for output */
#define COLOR_RED     "\x1b[31m"
#define COLOR_GREEN   "\x1b[32m"
#define COLOR_YELLOW  "\x1b[33m"
#define COLOR_RESET   "\x1b[0m"

/* Test macros */
#define TEST(name) \
    void test_##name(); \
    void run_test_##name() { \
        strcpy(current_test, #name); \
        test_output[0] = '\0'; \
        tests_run++; \
        printf("Running: %s ... ", current_test); \
        fflush(stdout); \
        test_##name(); \
        printf(COLOR_GREEN "PASS" COLOR_RESET "\n"); \
        tests_passed++; \
    } \
    void test_##name()

#define RUN_TEST(name) run_test_##name()

#define ASSERT(condition) do { \
    assertions_made++; \
    if (!(condition)) { \
        printf(COLOR_RED "FAIL" COLOR_RESET "\n"); \
        printf("  Assertion failed: %s\n", #condition); \
        printf("  File: %s, Line: %d\n", __FILE__, __LINE__); \
        if (strlen(test_output) > 0) { \
            printf("  Output: %s\n", test_output); \
        } \
        tests_failed++; \
        tests_passed--; \
        return; \
    } \
} while(0)

#define ASSERT_EQ(expected, actual) do { \
    assertions_made++; \
    if ((expected) != (actual)) { \
        printf(COLOR_RED "FAIL" COLOR_RESET "\n"); \
        printf("  Expected: %ld, Actual: %ld\n", (long)(expected), (long)(actual)); \
        printf("  File: %s, Line: %d\n", __FILE__, __LINE__); \
        tests_failed++; \
        tests_passed--; \
        return; \
    } \
} while(0)

#define ASSERT_STR_EQ(expected, actual) do { \
    assertions_made++; \
    if (strcmp((expected), (actual)) != 0) { \
        printf(COLOR_RED "FAIL" COLOR_RESET "\n"); \
        printf("  Expected: '%s'\n  Actual:   '%s'\n", (expected), (actual)); \
        printf("  File: %s, Line: %d\n", __FILE__, __LINE__); \
        tests_failed++; \
        tests_passed--; \
        return; \
    } \
} while(0)

#define ASSERT_NOT_NULL(ptr) do { \
    assertions_made++; \
    if ((ptr) == NULL) { \
        printf(COLOR_RED "FAIL" COLOR_RESET "\n"); \
        printf("  Pointer is NULL\n"); \
        printf("  File: %s, Line: %d\n", __FILE__, __LINE__); \
        tests_failed++; \
        tests_passed--; \
        return; \
    } \
} while(0)

#define TEST_SUMMARY() do { \
    printf("\n==== Test Summary ====\n"); \
    printf("Tests run:     %d\n", tests_run); \
    printf("Tests passed:  " COLOR_GREEN "%d" COLOR_RESET "\n", tests_passed); \
    printf("Tests failed:  %s%d" COLOR_RESET "\n", \
           tests_failed > 0 ? COLOR_RED : "", tests_failed); \
    printf("Assertions:    %d\n", assertions_made); \
    printf("===================\n"); \
} while(0)

#define TEST_LOG(fmt, ...) \
    snprintf(test_output, sizeof(test_output), fmt, ##__VA_ARGS__)

#endif /* TEST_FRAMEWORK_H */