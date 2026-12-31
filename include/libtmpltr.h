/*****
 *
 * Description: Public interface of libtmpltr
 *
 * Copyright (c) 2008-2026, Ron Dilley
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
#define LIBTMPLTR_H 1

#include <stddef.h>
#include <stdint.h>

#if defined(_WIN32) || defined(__CYGWIN__)
# if defined(TMPLTR_BUILD) && defined(DLL_EXPORT)
#  define TMPLTR_API __declspec(dllexport)
# else
#  define TMPLTR_API
# endif
#elif defined(__GNUC__)
# define TMPLTR_API __attribute__((visibility("default")))
#else
# define TMPLTR_API
#endif

#ifdef __cplusplus
extern "C" {
#endif

/****
 *
 * All state is in a context, there are no global variables. Different threads
 * can use different contexts at the same time. One context must not be used by
 * two threads at the same time, and a callback must not call a function that
 * changes the context it was called for.
 *
 * The library does not print, does not install signal handlers and does not
 * end the process. Functions that return int return TMPLTR_OK or a negative
 * TMPLTR_ERR_ value, tmpltr_last_error() has the details.
 *
 * Strings returned by the library belong to the library.
 *
 ****/

typedef struct tmpltr_s tmpltr_t;

/* return codes */
#define TMPLTR_OK 0
#define TMPLTR_ERR_INVALID -1   /* argument is not valid */
#define TMPLTR_ERR_NOMEM -2     /* out of memory */
#define TMPLTR_ERR_IO -3        /* unable to open or read, see errno */
#define TMPLTR_ERR_CANCELLED -4 /* the progress callback asked to stop */

/* what happened to a line, see tmpltr_process_line() */
#define TMPLTR_LINE_EMPTY 0     /* nothing to parse */
#define TMPLTR_LINE_NEW 1       /* first line with this template */
#define TMPLTR_LINE_KNOWN 2     /* template has been seen before */
#define TMPLTR_LINE_IGNORED 3   /* template is on the ignore list */
#define TMPLTR_LINE_MATCH 4     /* match mode, template is on the match list */
#define TMPLTR_LINE_NO_MATCH 5  /* match mode, template is not on the list */
#define TMPLTR_LINE_LIMIT 6     /* new template, but a limit was reached. The
                                   line is not in the results. */

/* message levels */
#define TMPLTR_LOG_ERROR 0
#define TMPLTR_LOG_INFO 1
#define TMPLTR_LOG_DEBUG 2      /* message includes its own line endings */

#define TMPLTR_DEFAULT_CLUSTER_DEPTH 2
#define TMPLTR_MAX_CLUSTER_DEPTH 10000
#define TMPLTR_DEFAULT_MAX_TEMPLATES 100000
#define TMPLTR_DEFAULT_MAX_MEMORY 1073741824 /* 1 GB */

/* one discovered template, only valid during the callback */
typedef struct {
  const char *pattern;          /* the template, for example "%D %s %s: %i" */
  const char *clustered;        /* pattern with the fields that never changed
                                   filled in, NULL if clustering is off */
  const char *sample;           /* first line that had this template, cut to
                                   4095 characters */
  uint64_t count;               /* number of lines */
} tmpltr_template_t;

/* callbacks, return nonzero from the int ones to stop */
typedef void (*tmpltr_log_fn)(int level, const char *message, void *user);
typedef void (*tmpltr_match_fn)(const char *line, size_t len, void *user);
typedef int (*tmpltr_progress_fn)(uint64_t lines, uint64_t bytes, void *user);
typedef int (*tmpltr_template_fn)(const tmpltr_template_t *record, void *user);

/* library information */
TMPLTR_API const char *tmpltr_version(void);
TMPLTR_API const char *tmpltr_strerror(int code);

/* context, tmpltr_new() returns NULL if out of memory */
TMPLTR_API tmpltr_t *tmpltr_new(void);
TMPLTR_API void tmpltr_free(tmpltr_t *ctx);
TMPLTR_API const char *tmpltr_last_error(const tmpltr_t *ctx);

/* options, set them before the first line is processed */
TMPLTR_API int tmpltr_set_cluster(tmpltr_t *ctx, int enabled);
TMPLTR_API int tmpltr_set_cluster_depth(tmpltr_t *ctx, int depth);
TMPLTR_API int tmpltr_set_greedy(tmpltr_t *ctx, int enabled);
/* Log data with very many different lines can use much memory. After this number
   of templates, lines with a new template are only counted, 0 is no limit. The
   templates to ignore are not a part of this number. */
TMPLTR_API int tmpltr_set_max_templates(tmpltr_t *ctx, uint64_t max);
/* Most memory for the collected templates in bytes, 0 is no limit. A line with a
   new template that does not fit is only counted, a shorter one can still fit.
   With clustering, a value that does not fit is compared but not kept, so the
   results stay correct. The buffers for one line and the templates to ignore are
   not a part of this. */
TMPLTR_API int tmpltr_set_max_memory(tmpltr_t *ctx, uint64_t bytes);
TMPLTR_API int tmpltr_set_debug(tmpltr_t *ctx, int level);

/* callbacks, pass NULL to remove one. Progress is reported every interval
   lines while a file is processed, with the totals for that file. */
TMPLTR_API int tmpltr_set_log_callback(tmpltr_t *ctx, tmpltr_log_fn fn, void *user);
TMPLTR_API int tmpltr_set_match_callback(tmpltr_t *ctx, tmpltr_match_fn fn, void *user);
TMPLTR_API int tmpltr_set_progress_callback(tmpltr_t *ctx, tmpltr_progress_fn fn,
                                            unsigned int interval, void *user);

/* templates to ignore. Files have one template per line, # is a comment. */
TMPLTR_API int tmpltr_ignore_template(tmpltr_t *ctx, const char *pattern);
TMPLTR_API int tmpltr_ignore_template_file(tmpltr_t *ctx, const char *path);

/* match mode, any of these turns it on. Lines are then compared to the list
   and passed to the match callback, templates are not collected. The _line
   functions add the template of a sample log line. */
TMPLTR_API int tmpltr_match_template(tmpltr_t *ctx, const char *pattern);
TMPLTR_API int tmpltr_match_template_file(tmpltr_t *ctx, const char *path);
TMPLTR_API int tmpltr_match_line(tmpltr_t *ctx, const char *line);
TMPLTR_API int tmpltr_match_line_file(tmpltr_t *ctx, const char *path);

/* process log data. Symbolic links are refused. tmpltr_process_line() returns
   a TMPLTR_LINE_ value, or a TMPLTR_ERR_ value which is always negative. The
   line does not need a line ending. A NUL in the log data does not end the
   line, it is changed to the control character 0x01. In a file, a line of more
   than 16 MB is processed as two or more lines. In a native Windows program,
   all paths are UTF-8 and the file descriptor must be in binary mode. */
TMPLTR_API int tmpltr_process_line(tmpltr_t *ctx, const char *line, size_t len);
TMPLTR_API int tmpltr_process_file(tmpltr_t *ctx, const char *path);
TMPLTR_API int tmpltr_process_fd(tmpltr_t *ctx, int fd);

/* results. tmpltr_foreach() returns TMPLTR_ERR_CANCELLED if fn stopped it. The
   order of the templates is not specified. */
TMPLTR_API int tmpltr_foreach(tmpltr_t *ctx, tmpltr_template_fn fn, void *user);
/* the same for the templates to ignore. They have only a pattern: count is 0, and
   clustered and sample are NULL. */
TMPLTR_API int tmpltr_foreach_ignored(tmpltr_t *ctx, tmpltr_template_fn fn, void *user);
TMPLTR_API uint64_t tmpltr_line_count(const tmpltr_t *ctx);
TMPLTR_API uint64_t tmpltr_match_count(const tmpltr_t *ctx);
TMPLTR_API uint64_t tmpltr_template_count(const tmpltr_t *ctx);
/* lines that are not in the results because of one of the two limits */
TMPLTR_API uint64_t tmpltr_dropped_count(const tmpltr_t *ctx);
/* memory for the collected templates, in bytes */
TMPLTR_API uint64_t tmpltr_memory_used(const tmpltr_t *ctx);

/* parse one line without collecting it. Returns the number of fields or a
   TMPLTR_ERR_ value. The template and the fields are valid until the context
   is used to parse or process again. type is set to the letter that follows
   the % in the template and can be NULL. */
TMPLTR_API int tmpltr_parse_line(tmpltr_t *ctx, const char *line, size_t len);
TMPLTR_API const char *tmpltr_parsed_template(const tmpltr_t *ctx);
TMPLTR_API const char *tmpltr_parsed_field(const tmpltr_t *ctx, unsigned int field, char *type);

#ifdef __cplusplus
}
#endif

#endif /* LIBTMPLTR_H */
