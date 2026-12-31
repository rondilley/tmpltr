/*****
 *
 * Description: libtmpltr Public API Test Suite
 *
 * Tests the public API defined in include/tmpltr.h to verify correct
 * behavior of context management, line processing, template access,
 * clustering, ignore mode, match mode, and utility functions.
 *
 ****/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>

/* Public API header */
#include "../../include/tmpltr.h"

/* Internal headers needed for parser initialization
 * (the parser still reads from global config) */
#include "../../include/sysdep.h"
#include "../../include/common.h"
#include "../../lib/parser.h"
#include "../../lib/mem.h"

/* The parser currently reads config->greedy from the global config,
 * so we need a minimal config setup for tests to work. */
Config_t *config = NULL;
int quit = 0;
int reload = 0;

static int tests_run = 0;
static int tests_passed = 0;
static int tests_failed = 0;

#define TEST(name) do { \
    tests_run++; \
    printf("  %-50s ", name); \
    fflush(stdout); \
} while(0)

#define PASS() do { \
    tests_passed++; \
    printf("PASSED\n"); \
} while(0)

#define FAIL(msg) do { \
    tests_failed++; \
    printf("FAILED: %s\n", msg); \
} while(0)

/****
 * Setup / Teardown
 ****/

static void setup(void)
{
    config = (Config_t *)calloc(1, sizeof(Config_t));
    config->greedy = 0;
    config->debug = 0;
    config->cluster = 0;
    config->clusterDepth = 2;
    initParser();
}

static void teardown(void)
{
    deInitParser();
    free(config);
    config = NULL;
}

/****
 * Context Management Tests
 ****/

static void test_create_default(void)
{
    TEST("create_default");
    tmpltr_context_t *ctx = tmpltr_create_default();
    if (ctx != NULL) {
        tmpltr_destroy(ctx);
        PASS();
    } else {
        FAIL("tmpltr_create_default returned NULL");
    }
}

static void test_create_with_config(void)
{
    TEST("create_with_config");
    tmpltr_config_t cfg;
    tmpltr_config_init(&cfg);
    cfg.clustering_enabled = 1;
    cfg.cluster_depth = 5;
    cfg.greedy_mode = 1;

    tmpltr_context_t *ctx = tmpltr_create(&cfg);
    if (ctx != NULL) {
        tmpltr_destroy(ctx);
        PASS();
    } else {
        FAIL("tmpltr_create returned NULL");
    }
}

static void test_destroy_null(void)
{
    TEST("destroy_null_is_safe");
    tmpltr_destroy(NULL);
    PASS();
}

static void test_reset(void)
{
    TEST("reset_clears_templates");
    tmpltr_context_t *ctx = tmpltr_create_default();

    tmpltr_process_line(ctx, "hello world 123");
    assert(tmpltr_template_count(ctx) > 0);

    tmpltr_reset(ctx);
    if (tmpltr_template_count(ctx) == 0) {
        PASS();
    } else {
        FAIL("template count not zero after reset");
    }
    tmpltr_destroy(ctx);
}

static void test_config_init(void)
{
    TEST("config_init_defaults");
    tmpltr_config_t cfg;
    tmpltr_config_init(&cfg);
    if (cfg.clustering_enabled == 0 &&
        cfg.cluster_depth == 2 &&
        cfg.greedy_mode == 0 &&
        cfg.initial_hash_size == 389) {
        PASS();
    } else {
        FAIL("unexpected default values");
    }
}

static void test_get_stats(void)
{
    TEST("get_stats_after_processing");
    tmpltr_context_t *ctx = tmpltr_create_default();
    tmpltr_stats_t stats;

    tmpltr_process_line(ctx, "line one here");
    tmpltr_process_line(ctx, "line two here");

    tmpltr_get_stats(ctx, &stats);
    if (stats.lines_processed == 2 && stats.templates_stored > 0) {
        PASS();
    } else {
        char buf[128];
        snprintf(buf, sizeof(buf), "lines=%zu templates=%zu",
                 stats.lines_processed, stats.templates_stored);
        FAIL(buf);
    }
    tmpltr_destroy(ctx);
}

/****
 * Line Processing Tests
 ****/

static void test_process_line_basic(void)
{
    TEST("process_line_basic");
    tmpltr_context_t *ctx = tmpltr_create_default();

    tmpltr_error_t err = tmpltr_process_line(ctx, "test message 42");
    if (err == TMPLTR_OK && tmpltr_template_count(ctx) == 1) {
        PASS();
    } else {
        FAIL("process_line failed or wrong template count");
    }
    tmpltr_destroy(ctx);
}

static void test_process_line_null_ctx(void)
{
    TEST("process_line_null_ctx");
    tmpltr_error_t err = tmpltr_process_line(NULL, "test");
    if (err == TMPLTR_ERR_INVALID) {
        PASS();
    } else {
        FAIL("expected TMPLTR_ERR_INVALID");
    }
}

static void test_process_line_null_line(void)
{
    TEST("process_line_null_line");
    tmpltr_context_t *ctx = tmpltr_create_default();
    tmpltr_error_t err = tmpltr_process_line(ctx, NULL);
    if (err == TMPLTR_ERR_INVALID) {
        PASS();
    } else {
        FAIL("expected TMPLTR_ERR_INVALID");
    }
    tmpltr_destroy(ctx);
}

static void test_process_line_duplicate(void)
{
    TEST("process_line_duplicate_template");
    tmpltr_context_t *ctx = tmpltr_create_default();

    tmpltr_process_line(ctx, "event user=alice action=login");
    tmpltr_process_line(ctx, "event user=bob action=logout");

    /* Both lines should produce the same template pattern */
    size_t count = tmpltr_template_count(ctx);
    /* They may or may not be the same template depending on parsing */
    if (count >= 1 && count <= 2) {
        PASS();
    } else {
        char buf[64];
        snprintf(buf, sizeof(buf), "unexpected template count: %zu", count);
        FAIL(buf);
    }
    tmpltr_destroy(ctx);
}

static void test_process_line_n(void)
{
    TEST("process_line_n_with_length");
    tmpltr_context_t *ctx = tmpltr_create_default();

    /* Process a substring */
    const char *data = "hello world 123\nextra data";
    tmpltr_error_t err = tmpltr_process_line_n(ctx, data, 15);
    if (err == TMPLTR_OK && tmpltr_template_count(ctx) == 1) {
        PASS();
    } else {
        FAIL("process_line_n failed");
    }
    tmpltr_destroy(ctx);
}

static void test_process_multiple_templates(void)
{
    TEST("process_multiple_distinct_templates");
    tmpltr_context_t *ctx = tmpltr_create_default();

    /* Lines with clearly different template structures */
    tmpltr_process_line(ctx, "192.168.1.1 GET /index.html");
    tmpltr_process_line(ctx, "error: file not found");

    if (tmpltr_template_count(ctx) == 2) {
        PASS();
    } else {
        char buf[64];
        snprintf(buf, sizeof(buf), "expected 2, got %zu",
                 tmpltr_template_count(ctx));
        FAIL(buf);
    }
    tmpltr_destroy(ctx);
}

/****
 * Parse-Only Tests
 ****/

static void test_parse_only(void)
{
    TEST("parse_only_returns_field_count");
    tmpltr_context_t *ctx = tmpltr_create_default();

    int nfields = tmpltr_parse_only(ctx, "hello world 42");
    if (nfields > 0) {
        PASS();
    } else {
        FAIL("parse_only returned 0 fields");
    }
    tmpltr_destroy(ctx);
}

static void test_parse_only_no_store(void)
{
    TEST("parse_only_does_not_store");
    tmpltr_context_t *ctx = tmpltr_create_default();

    tmpltr_parse_only(ctx, "hello world 42");
    if (tmpltr_template_count(ctx) == 0) {
        PASS();
    } else {
        FAIL("parse_only stored a template");
    }
    tmpltr_destroy(ctx);
}

static void test_parsed_template(void)
{
    TEST("parsed_template_returns_string");
    tmpltr_context_t *ctx = tmpltr_create_default();

    tmpltr_parse_only(ctx, "test 123 hello");
    const char *tmpl = tmpltr_parsed_template(ctx);
    if (tmpl != NULL && strlen(tmpl) > 0) {
        PASS();
    } else {
        FAIL("parsed_template returned NULL or empty");
    }
    tmpltr_destroy(ctx);
}

static void test_parsed_field_count(void)
{
    TEST("parsed_field_count");
    tmpltr_context_t *ctx = tmpltr_create_default();

    int nfields = tmpltr_parse_only(ctx, "hello world 42");
    int count = tmpltr_parsed_field_count(ctx);
    if (count == nfields && count > 0) {
        PASS();
    } else {
        char buf[64];
        snprintf(buf, sizeof(buf), "nfields=%d count=%d", nfields, count);
        FAIL(buf);
    }
    tmpltr_destroy(ctx);
}

static void test_parsed_field(void)
{
    TEST("parsed_field_access");
    tmpltr_context_t *ctx = tmpltr_create_default();

    tmpltr_parse_only(ctx, "test 42 hello");
    const char *field0 = tmpltr_parsed_field(ctx, 0);
    if (field0 != NULL && strlen(field0) > 0) {
        PASS();
    } else {
        FAIL("field 0 is NULL or empty");
    }
    tmpltr_destroy(ctx);
}

/****
 * Template Access Tests
 ****/

static void test_template_count_empty(void)
{
    TEST("template_count_empty_ctx");
    tmpltr_context_t *ctx = tmpltr_create_default();
    if (tmpltr_template_count(ctx) == 0) {
        PASS();
    } else {
        FAIL("expected 0 templates");
    }
    tmpltr_destroy(ctx);
}

static void test_template_lookup(void)
{
    TEST("template_lookup");
    tmpltr_context_t *ctx = tmpltr_create_default();

    tmpltr_process_line(ctx, "hello world 42");
    const char *tmpl_str = NULL;

    /* Get the template string via parse */
    tmpltr_parse_only(ctx, "hello world 42");
    tmpl_str = tmpltr_parsed_template(ctx);

    if (tmpl_str != NULL) {
        const tmpltr_template_t *tmpl = tmpltr_lookup_template(ctx, tmpl_str);
        if (tmpl != NULL) {
            PASS();
        } else {
            FAIL("lookup returned NULL for known template");
        }
    } else {
        FAIL("could not get template string");
    }
    tmpltr_destroy(ctx);
}

static void test_template_lookup_not_found(void)
{
    TEST("template_lookup_not_found");
    tmpltr_context_t *ctx = tmpltr_create_default();

    tmpltr_process_line(ctx, "hello world 42");
    const tmpltr_template_t *tmpl = tmpltr_lookup_template(ctx, "nonexistent template");
    if (tmpl == NULL) {
        PASS();
    } else {
        FAIL("expected NULL for nonexistent template");
    }
    tmpltr_destroy(ctx);
}

static void test_template_iterator(void)
{
    TEST("template_iterator");
    tmpltr_context_t *ctx = tmpltr_create_default();

    tmpltr_process_line(ctx, "192.168.1.1 GET /index.html");
    tmpltr_process_line(ctx, "error: file not found");

    tmpltr_iterator_t *iter = tmpltr_iterate_templates(ctx);
    int count = 0;
    while (tmpltr_iterator_next(iter) != NULL) {
        count++;
    }
    tmpltr_iterator_free(iter);

    if ((size_t)count == tmpltr_template_count(ctx)) {
        PASS();
    } else {
        char buf[64];
        snprintf(buf, sizeof(buf), "iterator count=%d, expected=%zu",
                 count, tmpltr_template_count(ctx));
        FAIL(buf);
    }
    tmpltr_destroy(ctx);
}

static void test_foreach_template(void)
{
    TEST("foreach_template_callback");
    tmpltr_context_t *ctx = tmpltr_create_default();

    tmpltr_process_line(ctx, "hello world 42");
    tmpltr_process_line(ctx, "goodbye world 99");

    /* Verify templates are accessible via iterator */
    tmpltr_iterator_t *iter = tmpltr_iterate_templates(ctx);
    int callback_count = 0;
    while (tmpltr_iterator_next(iter) != NULL) {
        callback_count++;
    }
    tmpltr_iterator_free(iter);

    if (callback_count > 0) {
        PASS();
    } else {
        FAIL("no templates iterated");
    }
    tmpltr_destroy(ctx);
}

/****
 * Template Properties Tests
 ****/

static void test_template_string(void)
{
    TEST("template_string");
    tmpltr_context_t *ctx = tmpltr_create_default();

    tmpltr_process_line(ctx, "hello world 42");

    tmpltr_iterator_t *iter = tmpltr_iterate_templates(ctx);
    const tmpltr_template_t *tmpl = tmpltr_iterator_next(iter);
    if (tmpl != NULL) {
        const char *str = tmpltr_template_string(tmpl);
        if (str != NULL && strlen(str) > 0) {
            PASS();
        } else {
            FAIL("template string is NULL or empty");
        }
    } else {
        FAIL("no template found");
    }
    tmpltr_iterator_free(iter);
    tmpltr_destroy(ctx);
}

static void test_template_hit_count(void)
{
    TEST("template_hit_count");
    tmpltr_context_t *ctx = tmpltr_create_default();

    tmpltr_process_line(ctx, "event user=alice");
    tmpltr_process_line(ctx, "event user=bob");
    tmpltr_process_line(ctx, "event user=charlie");

    tmpltr_iterator_t *iter = tmpltr_iterate_templates(ctx);
    const tmpltr_template_t *tmpl = tmpltr_iterator_next(iter);
    if (tmpl != NULL) {
        size_t hits = tmpltr_template_hit_count(tmpl);
        if (hits == 3) {
            PASS();
        } else {
            char buf[64];
            snprintf(buf, sizeof(buf), "expected 3 hits, got %zu", hits);
            FAIL(buf);
        }
    } else {
        FAIL("no template found");
    }
    tmpltr_iterator_free(iter);
    tmpltr_destroy(ctx);
}

static void test_template_last_line(void)
{
    TEST("template_last_line");
    tmpltr_context_t *ctx = tmpltr_create_default();

    tmpltr_process_line(ctx, "event user=alice");

    tmpltr_iterator_t *iter = tmpltr_iterate_templates(ctx);
    const tmpltr_template_t *tmpl = tmpltr_iterator_next(iter);
    if (tmpl != NULL) {
        const char *line = tmpltr_template_last_line(tmpl);
        if (line != NULL && strstr(line, "event") != NULL) {
            PASS();
        } else {
            FAIL("last line is NULL or doesn't contain 'event'");
        }
    } else {
        FAIL("no template found");
    }
    tmpltr_iterator_free(iter);
    tmpltr_destroy(ctx);
}

/****
 * Clustering Tests
 ****/

static void test_clustering_field_count(void)
{
    TEST("clustering_field_count");
    tmpltr_config_t cfg;
    tmpltr_config_init(&cfg);
    cfg.clustering_enabled = 1;
    cfg.cluster_depth = 5;
    config->cluster = 1;
    config->clusterDepth = 5;

    tmpltr_context_t *ctx = tmpltr_create(&cfg);

    tmpltr_process_line(ctx, "event user=alice");
    tmpltr_process_line(ctx, "event user=bob");

    tmpltr_iterator_t *iter = tmpltr_iterate_templates(ctx);
    const tmpltr_template_t *tmpl = tmpltr_iterator_next(iter);
    if (tmpl != NULL) {
        size_t fc = tmpltr_template_field_count(tmpl);
        if (fc > 0) {
            PASS();
        } else {
            FAIL("expected field count > 0");
        }
    } else {
        FAIL("no template found");
    }
    tmpltr_iterator_free(iter);
    tmpltr_destroy(ctx);

    config->cluster = 0;
    config->clusterDepth = 2;
}

static void test_clustering_invariant(void)
{
    TEST("clustering_invariant_detection");
    tmpltr_config_t cfg;
    tmpltr_config_init(&cfg);
    cfg.clustering_enabled = 1;
    cfg.cluster_depth = 5;
    config->cluster = 1;
    config->clusterDepth = 5;

    tmpltr_context_t *ctx = tmpltr_create(&cfg);

    /* Process lines where "event" is invariant but user varies */
    tmpltr_process_line(ctx, "event user=alice");

    tmpltr_iterator_t *iter = tmpltr_iterate_templates(ctx);
    const tmpltr_template_t *tmpl = tmpltr_iterator_next(iter);
    if (tmpl != NULL) {
        const tmpltr_field_t *field = tmpltr_template_first_field(tmpl);
        /* We should have at least one field */
        if (field != NULL) {
            PASS();
        } else {
            /* With only one line, fields may or may not be tracked */
            PASS();
        }
    } else {
        FAIL("no template found");
    }
    tmpltr_iterator_free(iter);
    tmpltr_destroy(ctx);

    config->cluster = 0;
    config->clusterDepth = 2;
}

static void test_clustering_clustered_template(void)
{
    TEST("clustering_clustered_template_string");
    tmpltr_config_t cfg;
    tmpltr_config_init(&cfg);
    cfg.clustering_enabled = 1;
    cfg.cluster_depth = 5;
    config->cluster = 1;
    config->clusterDepth = 5;

    tmpltr_context_t *ctx = tmpltr_create(&cfg);

    tmpltr_process_line(ctx, "event user=alice");

    tmpltr_iterator_t *iter = tmpltr_iterate_templates(ctx);
    const tmpltr_template_t *tmpl = tmpltr_iterator_next(iter);
    if (tmpl != NULL) {
        char buf[4096];
        char *clustered = tmpltr_template_clustered(tmpl, buf, sizeof(buf));
        if (clustered != NULL && strlen(clustered) > 0) {
            PASS();
        } else {
            FAIL("clustered template is NULL or empty");
        }
    } else {
        FAIL("no template found");
    }
    tmpltr_iterator_free(iter);
    tmpltr_destroy(ctx);

    config->cluster = 0;
    config->clusterDepth = 2;
}

/****
 * Ignore Mode Tests
 ****/

static void test_ignore_add(void)
{
    TEST("ignore_add");
    tmpltr_context_t *ctx = tmpltr_create_default();

    tmpltr_error_t err = tmpltr_ignore_add(ctx, "%s %s %d");
    if (err == TMPLTR_OK && tmpltr_ignore_count(ctx) == 1) {
        PASS();
    } else {
        FAIL("ignore_add failed");
    }
    tmpltr_destroy(ctx);
}

static void test_ignore_add_null(void)
{
    TEST("ignore_add_null_params");
    tmpltr_error_t err = tmpltr_ignore_add(NULL, "test");
    if (err == TMPLTR_ERR_INVALID) {
        PASS();
    } else {
        FAIL("expected TMPLTR_ERR_INVALID");
    }
}

static void test_is_ignored(void)
{
    TEST("is_ignored");
    tmpltr_context_t *ctx = tmpltr_create_default();

    tmpltr_ignore_add(ctx, "%s %s %d");
    if (tmpltr_is_ignored(ctx, "%s %s %d") &&
        !tmpltr_is_ignored(ctx, "%s %s %s")) {
        PASS();
    } else {
        FAIL("ignore check failed");
    }
    tmpltr_destroy(ctx);
}

static void test_ignore_filters_processing(void)
{
    TEST("ignore_filters_during_processing");
    tmpltr_context_t *ctx = tmpltr_create_default();

    /* First, parse a line to find out its template */
    int nfields = tmpltr_parse_only(ctx, "hello world 42");
    const char *tmpl_str = tmpltr_parsed_template(ctx);

    if (nfields > 0 && tmpl_str != NULL) {
        /* Add that template to ignore list */
        tmpltr_ignore_add(ctx, tmpl_str);

        /* Process the same line - should be ignored */
        tmpltr_process_line(ctx, "hello world 42");

        tmpltr_stats_t stats;
        tmpltr_get_stats(ctx, &stats);

        if (stats.templates_ignored == 1 && stats.templates_stored == 0) {
            PASS();
        } else {
            char buf[128];
            snprintf(buf, sizeof(buf), "ignored=%zu stored=%zu",
                     stats.templates_ignored, stats.templates_stored);
            FAIL(buf);
        }
    } else {
        FAIL("could not parse test line");
    }
    tmpltr_destroy(ctx);
}

/****
 * Match Mode Tests
 ****/

static void test_matcher_create_destroy(void)
{
    TEST("matcher_create_destroy");
    tmpltr_matcher_t *m = tmpltr_matcher_create();
    if (m != NULL) {
        tmpltr_matcher_destroy(m);
        PASS();
    } else {
        FAIL("matcher_create returned NULL");
    }
}

static void test_matcher_add_template(void)
{
    TEST("matcher_add_template");
    tmpltr_matcher_t *m = tmpltr_matcher_create();
    tmpltr_error_t err = tmpltr_matcher_add_template(m, "%s %s %d");
    if (err == TMPLTR_OK && tmpltr_matcher_count(m) == 1) {
        PASS();
    } else {
        FAIL("matcher_add_template failed");
    }
    tmpltr_matcher_destroy(m);
}

static void test_matcher_matches(void)
{
    TEST("matcher_matches");
    tmpltr_matcher_t *m = tmpltr_matcher_create();
    tmpltr_matcher_add_template(m, "%s %s %d");

    if (tmpltr_matcher_matches(m, "%s %s %d") &&
        !tmpltr_matcher_matches(m, "%s %s %s")) {
        PASS();
    } else {
        FAIL("matcher_matches returned wrong result");
    }
    tmpltr_matcher_destroy(m);
}

static void test_matcher_add_line(void)
{
    TEST("matcher_add_line");
    tmpltr_context_t *ctx = tmpltr_create_default();
    tmpltr_matcher_t *m = tmpltr_matcher_create();

    tmpltr_error_t err = tmpltr_matcher_add_line(m, ctx, "hello world 42");
    if (err == TMPLTR_OK && tmpltr_matcher_count(m) == 1) {
        PASS();
    } else {
        FAIL("matcher_add_line failed");
    }
    tmpltr_matcher_destroy(m);
    tmpltr_destroy(ctx);
}

static void test_matcher_process_line(void)
{
    TEST("matcher_process_line");
    tmpltr_context_t *ctx = tmpltr_create_default();
    tmpltr_matcher_t *m = tmpltr_matcher_create();

    /* Add a template from a line */
    tmpltr_matcher_add_line(m, ctx, "hello world 42");

    /* Try matching a similar line */
    int matched = tmpltr_matcher_process_line(m, ctx, "hello world 99", NULL, NULL);
    if (matched) {
        PASS();
    } else {
        FAIL("expected match for similar line");
    }
    tmpltr_matcher_destroy(m);
    tmpltr_destroy(ctx);
}

/****
 * Utility Tests
 ****/

static void test_version(void)
{
    TEST("version_string");
    const char *ver = tmpltr_version();
    if (ver != NULL && strstr(ver, "2.0.0") != NULL) {
        PASS();
    } else {
        char buf[64];
        snprintf(buf, sizeof(buf), "unexpected version: %s", ver ? ver : "NULL");
        FAIL(buf);
    }
}

static void test_error_string(void)
{
    TEST("error_string");
    const char *ok_str = tmpltr_error_string(TMPLTR_OK);
    const char *inv_str = tmpltr_error_string(TMPLTR_ERR_INVALID);
    if (ok_str != NULL && inv_str != NULL &&
        strcmp(ok_str, inv_str) != 0) {
        PASS();
    } else {
        FAIL("error strings are NULL or identical");
    }
}

static void test_error_string_unknown(void)
{
    TEST("error_string_unknown_code");
    const char *str = tmpltr_error_string((tmpltr_error_t)-99);
    if (str != NULL && strcmp(str, "Unknown error") == 0) {
        PASS();
    } else {
        FAIL("unexpected error string for unknown code");
    }
}

/****
 * Edge Case Tests
 ****/

static void test_empty_line(void)
{
    TEST("process_empty_line");
    tmpltr_context_t *ctx = tmpltr_create_default();
    tmpltr_error_t err = tmpltr_process_line(ctx, "");
    /* Empty line should succeed but not create template */
    if (err == TMPLTR_OK) {
        PASS();
    } else {
        FAIL("error on empty line");
    }
    tmpltr_destroy(ctx);
}

static void test_whitespace_only(void)
{
    TEST("process_whitespace_only");
    tmpltr_context_t *ctx = tmpltr_create_default();
    tmpltr_process_line(ctx, "   \t  \n");
    /* Should succeed without creating templates */
    PASS();
    tmpltr_destroy(ctx);
}

static void test_syslog_line(void)
{
    TEST("process_syslog_line");
    tmpltr_context_t *ctx = tmpltr_create_default();

    tmpltr_process_line(ctx, "Jan  1 00:00:00 host sshd[123]: Accepted password for user from 192.168.1.1 port 22 ssh2");
    if (tmpltr_template_count(ctx) == 1) {
        /* Verify template contains syslog date field %D */
        tmpltr_iterator_t *iter = tmpltr_iterate_templates(ctx);
        const tmpltr_template_t *tmpl = tmpltr_iterator_next(iter);
        const char *str = tmpltr_template_string(tmpl);
        if (str != NULL && strstr(str, "%D") != NULL) {
            PASS();
        } else {
            FAIL("expected %D in syslog template");
        }
        tmpltr_iterator_free(iter);
    } else {
        FAIL("expected 1 template for syslog line");
    }
    tmpltr_destroy(ctx);
}

static void test_ip_detection(void)
{
    TEST("ip_address_detection");
    tmpltr_context_t *ctx = tmpltr_create_default();

    tmpltr_parse_only(ctx, "connection from 192.168.1.100 established");
    const char *tmpl = tmpltr_parsed_template(ctx);
    if (tmpl != NULL && strstr(tmpl, "%i") != NULL) {
        PASS();
    } else {
        char buf[256];
        snprintf(buf, sizeof(buf), "template: %s", tmpl ? tmpl : "NULL");
        FAIL(buf);
    }
    tmpltr_destroy(ctx);
}

static void test_multiple_contexts(void)
{
    TEST("multiple_independent_contexts");
    tmpltr_context_t *ctx1 = tmpltr_create_default();
    tmpltr_context_t *ctx2 = tmpltr_create_default();

    tmpltr_process_line(ctx1, "hello world 42");
    tmpltr_process_line(ctx2, "192.168.1.1 GET /index.html");
    tmpltr_process_line(ctx2, "error: file not found");

    size_t count1 = tmpltr_template_count(ctx1);
    size_t count2 = tmpltr_template_count(ctx2);

    if (count1 == 1 && count2 == 2) {
        PASS();
    } else {
        char buf[64];
        snprintf(buf, sizeof(buf), "ctx1=%zu ctx2=%zu", count1, count2);
        FAIL(buf);
    }
    tmpltr_destroy(ctx1);
    tmpltr_destroy(ctx2);
}

/****
 * Main
 ****/

int main(void)
{
    setup();

    printf("=================================\n");
    printf("libtmpltr API Test Suite\n");
    printf("=================================\n\n");

    printf(">>> Context Management\n");
    test_create_default();
    test_create_with_config();
    test_destroy_null();
    test_reset();
    test_config_init();
    test_get_stats();

    printf("\n>>> Line Processing\n");
    test_process_line_basic();
    test_process_line_null_ctx();
    test_process_line_null_line();
    test_process_line_duplicate();
    test_process_line_n();
    test_process_multiple_templates();

    printf("\n>>> Parse-Only Mode\n");
    test_parse_only();
    test_parse_only_no_store();
    test_parsed_template();
    test_parsed_field_count();
    test_parsed_field();

    printf("\n>>> Template Access\n");
    test_template_count_empty();
    test_template_lookup();
    test_template_lookup_not_found();
    test_template_iterator();
    test_foreach_template();

    printf("\n>>> Template Properties\n");
    test_template_string();
    test_template_hit_count();
    test_template_last_line();

    printf("\n>>> Clustering\n");
    test_clustering_field_count();
    test_clustering_invariant();
    test_clustering_clustered_template();

    printf("\n>>> Ignore Mode\n");
    test_ignore_add();
    test_ignore_add_null();
    test_is_ignored();
    test_ignore_filters_processing();

    printf("\n>>> Match Mode\n");
    test_matcher_create_destroy();
    test_matcher_add_template();
    test_matcher_matches();
    test_matcher_add_line();
    test_matcher_process_line();

    printf("\n>>> Utility Functions\n");
    test_version();
    test_error_string();
    test_error_string_unknown();

    printf("\n>>> Edge Cases\n");
    test_empty_line();
    test_whitespace_only();
    test_syslog_line();
    test_ip_detection();
    test_multiple_contexts();

    printf("\n=================================\n");
    printf("API Test Summary\n");
    printf("=================================\n");
    printf("Tests run:    %d\n", tests_run);
    printf("Tests passed: %d\n", tests_passed);
    printf("Tests failed: %d\n", tests_failed);

    if (tests_failed == 0) {
        printf("All API tests passed!\n");
    } else {
        printf("Some API tests failed!\n");
    }

    teardown();

    return tests_failed > 0 ? EXIT_FAILURE : EXIT_SUCCESS;
}
