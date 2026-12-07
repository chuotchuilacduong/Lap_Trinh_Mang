#ifndef TEST_H
#define TEST_H

/*
 * Framework kiem thu toi gian (khong can thu vien ngoai).
 * Ket qua in ra stderr vi mot so bai test chuyen huong stdout.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>

static int t_checks = 0, t_failed = 0, t_tests = 0, t_tests_failed = 0;
static const char *t_current = "";

#define CHECK(cond) do { \
    t_checks++; \
    if (!(cond)) { \
        t_failed++; \
        fprintf(stderr, "    FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
    } \
} while (0)

#define CHECK_INT(a, b) do { \
    long _a = (long)(a), _b = (long)(b); \
    t_checks++; \
    if (_a != _b) { \
        t_failed++; \
        fprintf(stderr, "    FAIL %s:%d: %s = %ld, mong doi %ld\n", __FILE__, __LINE__, #a, _a, _b); \
    } \
} while (0)

#define CHECK_STR(a, b) do { \
    const char *_a = (a), *_b = (b); \
    t_checks++; \
    if (strcmp(_a, _b) != 0) { \
        t_failed++; \
        fprintf(stderr, "    FAIL %s:%d: %s = \"%s\", mong doi \"%s\"\n", __FILE__, __LINE__, #a, _a, _b); \
    } \
} while (0)

#define CHECK_HAS(hay, needle) do { \
    const char *_h = (hay), *_n = (needle); \
    t_checks++; \
    if (strstr(_h, _n) == NULL) { \
        t_failed++; \
        fprintf(stderr, "    FAIL %s:%d: khong tim thay \"%s\" trong:\n%s\n", __FILE__, __LINE__, _n, _h); \
    } \
} while (0)

#define RUN_TEST(fn) do { \
    int _before = t_failed; \
    t_current = #fn; \
    t_tests++; \
    fn(); \
    if (t_failed != _before) t_tests_failed++; \
    fprintf(stderr, "  [%s] %s\n", t_failed == _before ? " OK " : "FAIL", #fn); \
} while (0)

#define TEST_SUMMARY(name) ( \
    fprintf(stderr, "%s: %d/%d test dat, %d kiem tra, %d loi\n\n", name, \
            t_tests - t_tests_failed, t_tests, t_checks, t_failed), \
    t_failed ? 1 : 0)

__attribute__((unused)) static void write_file(const char *path, const char *content){
    FILE *f = fopen(path, "w");
    if (f) {
        fputs(content, f);
        fclose(f);
    }
}

__attribute__((unused)) static size_t read_file(const char *path, char *buf, size_t sz){
    size_t n = 0;
    FILE *f = fopen(path, "r");
    if (f) {
        n = fread(buf, 1, sz - 1, f);
        fclose(f);
    }
    buf[n] = '\0';
    return n;
}

#endif
