/*****
 *
 * Description: libtmpltr Public API Header
 *
 * Copyright (c) 2008-2025, Ron Dilley
 * All rights reserved.
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 ****/

#ifndef LIBTMPLTR_H
#define LIBTMPLTR_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*============================================================================
 * VERSION
 *============================================================================*/

#define TMPLTR_VERSION_MAJOR 2
#define TMPLTR_VERSION_MINOR 0
#define TMPLTR_VERSION_PATCH 0

/*============================================================================
 * OPAQUE TYPES
 *============================================================================*/

typedef struct tmpltr_context_s   tmpltr_context_t;   /* Main library context */
typedef struct tmpltr_template_s  tmpltr_template_t;  /* Stored template with metadata */
typedef struct tmpltr_iterator_s  tmpltr_iterator_t;  /* Template iterator */
typedef struct tmpltr_field_s     tmpltr_field_t;     /* Field value tracker */
typedef struct tmpltr_matcher_s   tmpltr_matcher_t;   /* Match-mode filter context */

/*============================================================================
 * ERROR CODES
 *============================================================================*/

typedef enum {
    TMPLTR_OK           =  0,   /* Success */
    TMPLTR_ERR_NOMEM    = -1,   /* Memory allocation failed */
    TMPLTR_ERR_INVALID  = -2,   /* Invalid parameter */
    TMPLTR_ERR_OVERFLOW = -3,   /* Buffer overflow */
    TMPLTR_ERR_NOTFOUND = -4,   /* Template not found */
    TMPLTR_ERR_EXISTS   = -5    /* Template already exists */
} tmpltr_error_t;

/*============================================================================
 * FIELD TYPES
 *============================================================================*/

typedef enum {
    TMPLTR_FIELD_STRING = 's',  /* %s - generic string */
    TMPLTR_FIELD_INT    = 'd',  /* %d - integer */
    TMPLTR_FIELD_FLOAT  = 'f',  /* %f - floating point */
    TMPLTR_FIELD_HEX    = 'x',  /* %x - hexadecimal */
    TMPLTR_FIELD_IPV4   = 'i',  /* %i - IPv4 address */
    TMPLTR_FIELD_IPV6   = 'I',  /* %I - IPv6 address */
    TMPLTR_FIELD_MAC    = 'm',  /* %m - MAC address */
    TMPLTR_FIELD_TIME   = 't',  /* %t - ISO timestamp */
    TMPLTR_FIELD_DATE   = 'D',  /* %D - syslog date */
    TMPLTR_FIELD_BASE64 = 'b',  /* %b - BASE64 encoded */
    TMPLTR_FIELD_CHAR   = 'c'   /* %c - single character */
} tmpltr_field_type_t;

/*============================================================================
 * CONFIGURATION
 *============================================================================*/

typedef struct {
    int clustering_enabled;     /* Enable field value tracking (default: 0) */
    int cluster_depth;          /* Max samples per field (default: 2) */
    int greedy_mode;            /* Ignore quotes (default: 0) */
    size_t initial_hash_size;   /* Initial template hash size (default: 389) */
} tmpltr_config_t;

/* Statistics returned by tmpltr_get_stats() */
typedef struct {
    size_t lines_processed;     /* Total lines processed */
    size_t bytes_processed;     /* Total bytes processed */
    size_t templates_stored;    /* Unique templates in hash */
    size_t templates_ignored;   /* Lines matching ignore list */
} tmpltr_stats_t;

/*============================================================================
 * CALLBACKS
 *============================================================================*/

/* Called for each template during iteration */
typedef int (*tmpltr_template_cb)(
    const tmpltr_template_t *tmpl,
    void *user_data
);  /* Return non-zero to stop iteration */

/* Called when a line matches in match mode */
typedef void (*tmpltr_match_cb)(
    const char *line,           /* Original input line */
    size_t line_len,            /* Line length */
    const char *template_str,   /* Generated template string */
    void *user_data
);

/* Called for new templates (artificial ignorance mode) */
typedef void (*tmpltr_new_template_cb)(
    const char *template_str,   /* New template string */
    const char *first_line,     /* First line that generated it */
    void *user_data
);

/*============================================================================
 * CONTEXT MANAGEMENT
 *============================================================================*/

/* Create context with custom configuration */
tmpltr_context_t *tmpltr_create(const tmpltr_config_t *config);

/* Create context with default configuration */
tmpltr_context_t *tmpltr_create_default(void);

/* Destroy context and free all resources */
void tmpltr_destroy(tmpltr_context_t *ctx);

/* Reset context for reuse (clears templates, keeps config) */
void tmpltr_reset(tmpltr_context_t *ctx);

/* Initialize default config struct */
void tmpltr_config_init(tmpltr_config_t *config);

/* Get processing statistics */
void tmpltr_get_stats(const tmpltr_context_t *ctx, tmpltr_stats_t *stats);

/*============================================================================
 * LINE PROCESSING - Core template generation
 *============================================================================*/

/* Process a single line: parse, store template, track fields if clustering
 * Returns: TMPLTR_OK on success, error code on failure */
tmpltr_error_t tmpltr_process_line(
    tmpltr_context_t *ctx,
    const char *line
);

/* Process line with explicit length (for lines with embedded NULs) */
tmpltr_error_t tmpltr_process_line_n(
    tmpltr_context_t *ctx,
    const char *line,
    size_t len
);

/*============================================================================
 * PARSE-ONLY MODE - Parse without storing
 *============================================================================*/

/* Parse line and get template string without storing in hash
 * Returns: Number of fields parsed (0 on empty/error) */
int tmpltr_parse_only(
    tmpltr_context_t *ctx,
    const char *line
);

/* Get template string from last parse_only call (zero-copy) */
const char *tmpltr_parsed_template(const tmpltr_context_t *ctx);

/* Get number of fields from last parse */
int tmpltr_parsed_field_count(const tmpltr_context_t *ctx);

/* Get field value by index (zero-copy, includes type prefix)
 * Field 0 is the template, fields 1..n are the parsed values */
const char *tmpltr_parsed_field(const tmpltr_context_t *ctx, int field_num);

/*============================================================================
 * TEMPLATE ACCESS - Query stored templates
 *============================================================================*/

/* Get total number of unique templates stored */
size_t tmpltr_template_count(const tmpltr_context_t *ctx);

/* Lookup template by string (O(1) hash lookup) */
const tmpltr_template_t *tmpltr_lookup_template(
    const tmpltr_context_t *ctx,
    const char *template_str
);

/* Create iterator over all templates */
tmpltr_iterator_t *tmpltr_iterate_templates(tmpltr_context_t *ctx);

/* Get next template from iterator */
const tmpltr_template_t *tmpltr_iterator_next(tmpltr_iterator_t *iter);

/* Free iterator */
void tmpltr_iterator_free(tmpltr_iterator_t *iter);

/* Iterate with callback */
void tmpltr_foreach_template(
    tmpltr_context_t *ctx,
    tmpltr_template_cb callback,
    void *user_data
);

/*============================================================================
 * TEMPLATE PROPERTIES - Access template metadata
 *============================================================================*/

/* Get template string (e.g., "%D %s %s[%d]: %s") - zero-copy */
const char *tmpltr_template_string(const tmpltr_template_t *tmpl);

/* Get number of times this template was matched */
size_t tmpltr_template_hit_count(const tmpltr_template_t *tmpl);

/* Get number of variable fields in template */
size_t tmpltr_template_field_count(const tmpltr_template_t *tmpl);

/* Get last/example line that matched this template - zero-copy */
const char *tmpltr_template_last_line(const tmpltr_template_t *tmpl);

/*============================================================================
 * CLUSTERING - Field value tracking
 *============================================================================*/

/* Get first field in template's field list */
const tmpltr_field_t *tmpltr_template_first_field(const tmpltr_template_t *tmpl);

/* Get next field in linked list */
const tmpltr_field_t *tmpltr_field_next(const tmpltr_field_t *field);

/* Get number of unique values observed for this field */
size_t tmpltr_field_unique_count(const tmpltr_field_t *field);

/* Check if field is invariant (always same value) */
int tmpltr_field_is_invariant(const tmpltr_field_t *field);

/* Get invariant value if field has exactly one unique value */
const char *tmpltr_field_invariant_value(const tmpltr_field_t *field);

/* Generate clustered template string with invariant values filled in */
char *tmpltr_template_clustered(
    const tmpltr_template_t *tmpl,
    char *buffer,
    size_t buffer_size
);

/*============================================================================
 * IGNORE MODE - Artificial ignorance
 *============================================================================*/

/* Add a template string to the ignore list */
tmpltr_error_t tmpltr_ignore_add(
    tmpltr_context_t *ctx,
    const char *template_str
);

/* Check if a template is in the ignore list */
int tmpltr_is_ignored(
    const tmpltr_context_t *ctx,
    const char *template_str
);

/* Get count of ignored templates */
size_t tmpltr_ignore_count(const tmpltr_context_t *ctx);

/* Set callback for new (non-ignored) templates */
void tmpltr_set_new_template_callback(
    tmpltr_context_t *ctx,
    tmpltr_new_template_cb callback,
    void *user_data
);

/*============================================================================
 * MATCH MODE - Filter lines by template
 *============================================================================*/

/* Create a matcher for filtering lines */
tmpltr_matcher_t *tmpltr_matcher_create(void);

/* Destroy matcher and free resources */
void tmpltr_matcher_destroy(tmpltr_matcher_t *matcher);

/* Add a template string to match against */
tmpltr_error_t tmpltr_matcher_add_template(
    tmpltr_matcher_t *matcher,
    const char *template_str
);

/* Parse a line and add its template to match list */
tmpltr_error_t tmpltr_matcher_add_line(
    tmpltr_matcher_t *matcher,
    tmpltr_context_t *ctx,
    const char *line
);

/* Check if a template matches any in the matcher's list */
int tmpltr_matcher_matches(
    const tmpltr_matcher_t *matcher,
    const char *template_str
);

/* Process a line in match mode: parse and check against match list */
int tmpltr_matcher_process_line(
    tmpltr_matcher_t *matcher,
    tmpltr_context_t *ctx,
    const char *line,
    tmpltr_match_cb callback,
    void *user_data
);

/* Get number of templates in matcher */
size_t tmpltr_matcher_count(const tmpltr_matcher_t *matcher);

/*============================================================================
 * UTILITY FUNCTIONS
 *============================================================================*/

/* Get library version string (e.g., "2.0.0") */
const char *tmpltr_version(void);

/* Get error message for error code */
const char *tmpltr_error_string(tmpltr_error_t err);

#ifdef __cplusplus
}
#endif

#endif /* LIBTMPLTR_H */
