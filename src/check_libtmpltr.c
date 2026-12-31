/*****
 *
 * Description: Tests for the public interface of libtmpltr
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
 *
 ****/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>
#include <unistd.h>

#include "../include/libtmpltr.h"

static int failures = 0;

#define CHECK(expr)                                               \
  do                                                              \
  {                                                               \
    if (!(expr))                                                  \
    {                                                             \
      fprintf(stderr, "FAILED %s:%d %s\n", __FILE__, __LINE__, #expr); \
      failures++;                                                 \
    }                                                             \
  } while (0)

#define LINE(ctx, text) tmpltr_process_line(ctx, text, strlen(text))
#define LOGIN "Jan 15 10:23:45 web sshd: Failed login from 10.0.0.%d"

typedef struct {
  int records;
  uint64_t lines;
  char pattern[256];
  char clustered[256];
  char sample[256];
} seen_t;

static int collect(const tmpltr_template_t *record, void *user)
{
  seen_t *seen = user;

  seen->records++;
  seen->lines += record->count;
  snprintf(seen->pattern, sizeof(seen->pattern), "%s", record->pattern);
  snprintf(seen->clustered, sizeof(seen->clustered), "%s",
           record->clustered ? record->clustered : "(null)");
  snprintf(seen->sample, sizeof(seen->sample), "%s", record->sample);
  return 0;
}

static int stop(const tmpltr_template_t *record, void *user)
{
  (void)record;
  (*(int *)user)++;
  return 1;
}

static void on_match(const char *line, size_t len, void *user)
{
  CHECK(strlen(line) == len);
  snprintf(user, 256, "%s", line);
}

static void on_log(int level, const char *message, void *user)
{
  (void)message;
  if (level == TMPLTR_LOG_ERROR)
    (*(int *)user)++;
}

static int on_progress(uint64_t lines, uint64_t bytes, void *user)
{
  CHECK(bytes > 0);
  *(uint64_t *)user = lines;
  return lines >= 20;
}

static void test_collect(void)
{
  tmpltr_t *ctx = tmpltr_new();
  seen_t seen;
  char line[128];
  int i;

  CHECK(tmpltr_foreach(ctx, collect, &seen) == TMPLTR_OK);
  for (i = 1; i <= 5; i++)
  {
    snprintf(line, sizeof(line), LOGIN "%s", i, i == 2 ? "\r\n" : i == 3 ? "\n" : "");
    CHECK(LINE(ctx, line) == (i == 1 ? TMPLTR_LINE_NEW : TMPLTR_LINE_KNOWN));
  }
  memset(&seen, 0, sizeof(seen));
  CHECK(tmpltr_foreach(ctx, collect, &seen) == TMPLTR_OK);
  CHECK(seen.records == 1 && seen.lines == 5);
  CHECK(strcmp(seen.pattern, "%D %s %s: %s %s %s %i") == 0);
  CHECK(strcmp(seen.clustered, "(null)") == 0);
  CHECK(strcmp(seen.sample, "Jan 15 10:23:45 web sshd: Failed login from 10.0.0.1") == 0);
  CHECK(tmpltr_line_count(ctx) == 5 && tmpltr_template_count(ctx) == 1);
  tmpltr_free(ctx);
}

static void test_cluster(void)
{
  tmpltr_t *ctx = tmpltr_new();
  seen_t seen;
  char line[128];
  int i;

  CHECK(tmpltr_set_cluster(ctx, 1) == TMPLTR_OK);
  for (i = 1; i <= 50; i++)
  {
    snprintf(line, sizeof(line), LOGIN, i);
    CHECK(LINE(ctx, line) > 0);
  }
  memset(&seen, 0, sizeof(seen));
  CHECK(tmpltr_foreach(ctx, collect, &seen) == TMPLTR_OK);
  CHECK(strcmp(seen.clustered, "%D web sshd: Failed login from %i") == 0);
  /* results can be read again */
  CHECK(tmpltr_foreach(ctx, collect, &seen) == TMPLTR_OK);
  CHECK(strcmp(seen.clustered, "%D web sshd: Failed login from %i") == 0);
  tmpltr_free(ctx);
}

/* a blank line must not inherit the template of the line before it */
static void test_blank(void)
{
  tmpltr_t *ctx = tmpltr_new();

  CHECK(LINE(ctx, "hello world") == TMPLTR_LINE_NEW);
  CHECK(LINE(ctx, "\n") == TMPLTR_LINE_NEW);
  CHECK(LINE(ctx, "") == TMPLTR_LINE_KNOWN);
  CHECK(tmpltr_template_count(ctx) == 2);
  tmpltr_free(ctx);

  ctx = tmpltr_new();
  CHECK(tmpltr_match_template(ctx, "%s %s") == TMPLTR_OK);
  CHECK(LINE(ctx, "hello world") == TMPLTR_LINE_MATCH);
  CHECK(LINE(ctx, "") == TMPLTR_LINE_NO_MATCH);
  tmpltr_free(ctx);
}

/* text after a NUL must be examined, or it can be hidden */
static void test_nul(void)
{
  static const char data[] = "login ok\nlogin ok\0 from 10.0.0.1 = yes\n\0\0hidden\n";
  tmpltr_t *ctx = tmpltr_new();
  FILE *file = tmpfile();
  char type = 0;

  CHECK(LINE(ctx, "login ok") == TMPLTR_LINE_NEW);
  CHECK(tmpltr_process_line(ctx, data + 9, 30) == TMPLTR_LINE_NEW);
  CHECK(tmpltr_parse_line(ctx, data + 9, 30) == 5);
  CHECK(strcmp(tmpltr_parsed_template(ctx), "%s %s %s %i = %s") == 0);
  CHECK(strcmp(tmpltr_parsed_field(ctx, 3, &type), "10.0.0.1") == 0 && type == 'i');

  /* a file gives the same templates */
  CHECK(file != NULL);
  if (file != NULL)
  {
    CHECK(fwrite(data, 1, sizeof(data) - 1, file) == sizeof(data) - 1);
    rewind(file);
    CHECK(tmpltr_process_fd(ctx, fileno(file)) == TMPLTR_OK);
    CHECK(tmpltr_line_count(ctx) == 5);
    CHECK(tmpltr_template_count(ctx) == 3);
    fclose(file);
  }
  tmpltr_free(ctx);
}

static int only_pattern(const tmpltr_template_t *record, void *user)
{
  CHECK(strcmp(record->pattern, "%s %d") == 0 && record->count == 0);
  CHECK(record->clustered == NULL && record->sample == NULL);
  (*(int *)user)++;
  return 0;
}

static void test_lists(void)
{
  tmpltr_t *ctx = tmpltr_new();
  char match[256] = "";
  int stops = 0, ignored = 0;

  CHECK(tmpltr_foreach_ignored(ctx, only_pattern, &ignored) == TMPLTR_OK && ignored == 0);
  CHECK(tmpltr_ignore_template(ctx, "%s %d") == TMPLTR_OK);
  CHECK(tmpltr_ignore_template(ctx, "%s %d") == TMPLTR_OK);
  CHECK(LINE(ctx, "started 5") == TMPLTR_LINE_IGNORED);
  CHECK(LINE(ctx, "a b c") == TMPLTR_LINE_NEW);
  CHECK(LINE(ctx, "hello world") == TMPLTR_LINE_NEW);
  CHECK(tmpltr_template_count(ctx) == 2);
  CHECK(tmpltr_foreach(ctx, stop, &stops) == TMPLTR_ERR_CANCELLED && stops == 1);
  CHECK(tmpltr_foreach_ignored(ctx, only_pattern, &ignored) == TMPLTR_OK && ignored == 1);
  CHECK(tmpltr_foreach_ignored(ctx, stop, &stops) == TMPLTR_ERR_CANCELLED && stops == 2);
  CHECK(tmpltr_foreach_ignored(ctx, NULL, NULL) == TMPLTR_ERR_INVALID);
  tmpltr_free(ctx);

  ctx = tmpltr_new();
  CHECK(tmpltr_set_match_callback(ctx, on_match, match) == TMPLTR_OK);
  CHECK(tmpltr_match_line(ctx, "load 55") == TMPLTR_OK);
  CHECK(LINE(ctx, "started 77\n") == TMPLTR_LINE_MATCH);
  CHECK(strcmp(match, "started 77") == 0);
  CHECK(LINE(ctx, "a b c") == TMPLTR_LINE_NO_MATCH);
  CHECK(tmpltr_match_count(ctx) == 1 && tmpltr_template_count(ctx) == 0);
  tmpltr_free(ctx);
}

static void test_parse(void)
{
  tmpltr_t *ctx = tmpltr_new();
  const char *text = "login from 10.1.2.3 port 5";
  char type = 0;

  CHECK(tmpltr_parsed_template(ctx) == NULL);
  CHECK(tmpltr_parse_line(ctx, text, strlen(text)) == 5);
  CHECK(strcmp(tmpltr_parsed_template(ctx), "%s %s %i %s %d") == 0);
  CHECK(strcmp(tmpltr_parsed_field(ctx, 2, &type), "10.1.2.3") == 0 && type == 'i');
  CHECK(strcmp(tmpltr_parsed_field(ctx, 4, &type), "5") == 0 && type == 'd');
  CHECK(tmpltr_parsed_field(ctx, 5, NULL) == NULL);
  CHECK(tmpltr_line_count(ctx) == 0);
  tmpltr_free(ctx);
}

/* the rest of a line after a MAC address with mixed case must be parsed */
static void test_mixed_case(void)
{
  static const char line[] = "x aa:Bb:01 from 10.0.0.1 = yes";
  tmpltr_t *ctx = tmpltr_new();
  const char *first, *address;
  char type = 0;

  CHECK(tmpltr_parse_line(ctx, line, strlen(line)) == 6);
  CHECK(strcmp(tmpltr_parsed_template(ctx), "%c %s:%d %s %i = %s") == 0);

  /* fields must not share storage */
  first = tmpltr_parsed_field(ctx, 1, NULL);
  address = tmpltr_parsed_field(ctx, 4, &type);
  CHECK(first != NULL && strcmp(first, "aa:Bb") == 0);
  CHECK(address != NULL && strcmp(address, "10.0.0.1") == 0 && type == 'i');
  CHECK(tmpltr_parsed_field(ctx, 6, NULL) == NULL);
  tmpltr_free(ctx);
}

/* more templates than the first size of the hash and its index */
static int count_one(const tmpltr_template_t *record, void *user)
{
  *(int *)user += (record->count == 2);
  return 0;
}

#define MANY 3000

static void test_many(int cluster)
{
  tmpltr_t *ctx = tmpltr_new();
  char line[128];
  int i, bit, len, pass, found = 0;

  tmpltr_set_cluster(ctx, cluster);
  for (pass = 0; pass < 2; pass++)
    for (i = 0; i < MANY; i++)
    {
      for (bit = 0, len = 0; bit < 16; bit++, len += 3)
        snprintf(line + len, sizeof(line) - (size_t)len, "ww%c", (i >> bit) & 1 ? '=' : ',');
      CHECK(tmpltr_process_line(ctx, line, (size_t)len) == (pass ? TMPLTR_LINE_KNOWN : TMPLTR_LINE_NEW));
    }
  CHECK(tmpltr_template_count(ctx) == MANY);
  CHECK(tmpltr_foreach(ctx, count_one, &found) == TMPLTR_OK);
  CHECK(found == MANY);
  tmpltr_free(ctx);
}

static void test_file(void)
{
  tmpltr_t *ctx = tmpltr_new();
  char name[] = "check_libtmpltr_XXXXXX";
  int fd = mkstemp(name);
  FILE *out = fdopen(fd, "w");
  uint64_t last = 0;
  int i;

  for (i = 0; i < 100; i++)
    fprintf(out, "line %d of file\n", i);
  fclose(out);

  CHECK(tmpltr_process_file(ctx, name) == TMPLTR_OK);
  CHECK(tmpltr_line_count(ctx) == 100);
  CHECK(tmpltr_set_progress_callback(ctx, on_progress, 0, &last) == TMPLTR_ERR_INVALID);
  CHECK(tmpltr_set_progress_callback(ctx, on_progress, 7, &last) == TMPLTR_OK);
  CHECK(tmpltr_process_file(ctx, name) == TMPLTR_ERR_CANCELLED);
  CHECK(last == 20 && tmpltr_line_count(ctx) == 120);
  tmpltr_free(ctx);
  unlink(name);
}

/* failures must be reported and must not end the process */
static void test_errors(void)
{
  tmpltr_t *ctx = tmpltr_new();
  char *big = malloc(100001);
  int errors = 0;

  CHECK(tmpltr_process_file(ctx, "no such file") == TMPLTR_ERR_IO);
  CHECK(strstr(tmpltr_last_error(ctx), "no such file") != NULL);
  CHECK(tmpltr_process_fd(ctx, -1) == TMPLTR_ERR_IO);
  CHECK(tmpltr_match_template_file(ctx, "no such file") == TMPLTR_ERR_IO);
  CHECK(LINE(ctx, "still collecting") == TMPLTR_LINE_NEW);
  CHECK(tmpltr_set_cluster_depth(ctx, 0) == TMPLTR_ERR_INVALID);
  CHECK(tmpltr_process_line(ctx, NULL, 0) == TMPLTR_ERR_INVALID);
  CHECK(tmpltr_process_file(ctx, NULL) == TMPLTR_ERR_INVALID);
  CHECK(tmpltr_match_line(ctx, NULL) == TMPLTR_ERR_INVALID);
  CHECK(tmpltr_foreach(ctx, NULL, NULL) == TMPLTR_ERR_INVALID);
  CHECK(tmpltr_process_line(NULL, "x", 1) == TMPLTR_ERR_INVALID);
  tmpltr_free(NULL);

  /* longer than any buffer, these lines must be collected */
  CHECK(tmpltr_set_log_callback(ctx, on_log, &errors) == TMPLTR_OK);
  memset(big, 'g', 100000);
  big[100000] = '\0';
  CHECK(LINE(ctx, big) == TMPLTR_LINE_NEW);
  CHECK(LINE(ctx, big) == TMPLTR_LINE_KNOWN);
  memset(big, '.', 100000);
  CHECK(LINE(ctx, big) == TMPLTR_LINE_NEW);
  CHECK(errors == 0);
  tmpltr_free(ctx);
  free(big);
}

static void test_limit(void)
{
  tmpltr_t *ctx = tmpltr_new();
  int errors = 0;

  CHECK(tmpltr_set_max_templates(NULL, 1) == TMPLTR_ERR_INVALID);
  CHECK(tmpltr_dropped_count(NULL) == 0);
  CHECK(tmpltr_set_log_callback(ctx, on_log, &errors) == TMPLTR_OK);
  CHECK(tmpltr_set_max_templates(ctx, 2) == TMPLTR_OK);
  CHECK(tmpltr_ignore_template(ctx, "%s:") == TMPLTR_OK);
  CHECK(LINE(ctx, "hello") == TMPLTR_LINE_NEW);
  CHECK(LINE(ctx, "hello world") == TMPLTR_LINE_NEW);
  CHECK(errors == 0);
  CHECK(LINE(ctx, "hello world again") == TMPLTR_LINE_LIMIT);
  CHECK(LINE(ctx, "hello world again") == TMPLTR_LINE_LIMIT);
  CHECK(errors == 1);
  CHECK(LINE(ctx, "other text") == TMPLTR_LINE_KNOWN);
  CHECK(LINE(ctx, "hello:") == TMPLTR_LINE_IGNORED);
  CHECK(tmpltr_template_count(ctx) == 2 && tmpltr_dropped_count(ctx) == 2);
  CHECK(tmpltr_line_count(ctx) == 6);
  CHECK(tmpltr_set_max_templates(ctx, 0) == TMPLTR_OK);
  CHECK(LINE(ctx, "hello world again") == TMPLTR_LINE_NEW);
  tmpltr_free(ctx);
}

static int keep_clustered(const tmpltr_template_t *record, void *user)
{
  snprintf(user, 100, "%s", record->clustered);
  return 0;
}

static void test_memory_limit(void)
{
  static const uint64_t limits[] = {1, 1000, 100000, 3000000, 20000000};
  tmpltr_t *ctx = tmpltr_new();
  char *line = malloc(70000);
  char text[100];
  int i, j, k, pos, cluster, errors = 0;

  CHECK(tmpltr_set_max_memory(NULL, 1) == TMPLTR_ERR_INVALID);
  CHECK(tmpltr_memory_used(NULL) == 0);
  CHECK(tmpltr_memory_used(ctx) == 0);

  /* values that do not fit must not make a field look constant */
  tmpltr_set_log_callback(ctx, on_log, &errors);
  tmpltr_set_cluster(ctx, 1);
  CHECK(LINE(ctx, "user anna from 10.0.0.1") == TMPLTR_LINE_NEW);
  CHECK(tmpltr_memory_used(ctx) > 0);
  CHECK(tmpltr_set_max_memory(ctx, 1) == TMPLTR_OK);
  CHECK(LINE(ctx, "user bert from 10.0.0.1") == TMPLTR_LINE_KNOWN);
  CHECK(tmpltr_foreach(ctx, keep_clustered, text) == TMPLTR_OK);
  CHECK(strcmp(text, "user %s from 10.0.0.1") == 0);
  CHECK(errors == 0);
  CHECK(LINE(ctx, "a new one") == TMPLTR_LINE_LIMIT);
  CHECK(LINE(ctx, "a new one") == TMPLTR_LINE_LIMIT);
  CHECK(errors == 1 && tmpltr_dropped_count(ctx) == 2);
  CHECK(tmpltr_set_max_memory(ctx, 0) == TMPLTR_OK);
  CHECK(LINE(ctx, "a new one") == TMPLTR_LINE_NEW);
  tmpltr_free(ctx);

  /* never more than the limit, with short and long lines */
  for (i = 0; i < (int)(sizeof(limits) / sizeof(limits[0])); i++)
  {
    for (cluster = 0; cluster < 2; cluster++)
    {
      seen_t seen = {0};

      ctx = tmpltr_new();
      tmpltr_set_cluster(ctx, cluster);
      tmpltr_set_cluster_depth(ctx, 50);
      tmpltr_set_max_memory(ctx, limits[i]);
      for (j = 0; j < 3000; j++)
      {
        for (k = pos = 0; k < 9; k++)
          pos += sprintf(line + pos, "w%d%c", j, (j >> k) & 1 ? '=' : ',');
        if (j % 10 == 0)
        {
          memset(line + pos, 'g', 60000);
          pos += 60000;
        }
        CHECK(tmpltr_process_line(ctx, line, (size_t)pos) > 0);
        CHECK(tmpltr_memory_used(ctx) <= limits[i]);
      }
      CHECK(tmpltr_foreach(ctx, collect, &seen) == TMPLTR_OK);
      CHECK((uint64_t)seen.lines + tmpltr_dropped_count(ctx) == 3000);
      tmpltr_free(ctx);
    }
  }
  free(line);
}

/* the text after a long field was lost, or the line was not counted */
static void test_long_fields(void)
{
  static const int sizes[] = {32765, 32766, 32767, 32769, 65537, 2999999};
  char *line = malloc(3000100);
  char type;
  int i, j;

  for (i = 0; i < (int)(sizeof(sizes) / sizeof(sizes[0])); i++)
  {
    for (j = 0; j < 2; j++)
    {
      tmpltr_t *ctx = tmpltr_new();
      seen_t seen = {0};
      int size = sizes[i];

      tmpltr_set_cluster(ctx, 1);
      memcpy(line, "user ", 5);
      memset(line + 5, j ? 'g' : '7', (size_t)size);
      strcpy(line + 5 + size, " from 10.0.0.1");
      CHECK(LINE(ctx, line) == TMPLTR_LINE_NEW);
      CHECK(LINE(ctx, line) == TMPLTR_LINE_KNOWN);
      CHECK(LINE(ctx, line + 5) == TMPLTR_LINE_NEW);
      CHECK(tmpltr_foreach(ctx, collect, &seen) == TMPLTR_OK);
      CHECK(seen.records == 2 && seen.lines == 3);
      CHECK(tmpltr_parse_line(ctx, line, strlen(line)) == 4);
      CHECK(strcmp(tmpltr_parsed_template(ctx), j ? "%s %s %s %i" : "%s %d %s %i") == 0);
      CHECK(strlen(tmpltr_parsed_field(ctx, 1, &type)) == (size_t)size);
      CHECK(strcmp(tmpltr_parsed_field(ctx, 3, &type), "10.0.0.1") == 0);
      tmpltr_free(ctx);
    }
  }
  free(line);
}

/* Templates were cut, so lines that are different after that had the same one */
static void test_long_templates(void)
{
  static const char *const parts[] = {".", "ab ", "a b=", "\"\"", "x "};
  static const int sizes[] = {2000, 4094, 4095, 4096, 8191, 8192, 40000, 500000};
  char *line = malloc(500100);
  char *saved = malloc(1000200);
  int i, j, k;

  for (i = 0; i < (int)(sizeof(sizes) / sizeof(sizes[0])); i++)
  {
    for (j = 0; j < (int)(sizeof(parts) / sizeof(parts[0])); j++)
    {
      tmpltr_t *ctx = tmpltr_new();
      int len = (int)strlen(parts[j]);
      char type;

      tmpltr_set_cluster(ctx, 1);
      for (k = 0; k + len <= sizes[i]; k += len)
        memcpy(line + k, parts[j], (size_t)len);
      strcpy(line + k, " from 10.0.0.1");
      CHECK(LINE(ctx, line) == TMPLTR_LINE_NEW);
      CHECK(LINE(ctx, line) == TMPLTR_LINE_KNOWN);
      strcpy(line + k, " alert = 1");
      CHECK(LINE(ctx, line) == TMPLTR_LINE_NEW);
      CHECK(tmpltr_template_count(ctx) == 2);

      k = tmpltr_parse_line(ctx, line, strlen(line));
      CHECK(k > 1 && strcmp(tmpltr_parsed_field(ctx, (unsigned int)k - 1, &type), "1") == 0);
      strcpy(saved, tmpltr_parsed_template(ctx));
      tmpltr_free(ctx);

      ctx = tmpltr_new();
      CHECK(tmpltr_ignore_template(ctx, saved) == TMPLTR_OK);
      CHECK(LINE(ctx, line) == TMPLTR_LINE_IGNORED);
      tmpltr_free(ctx);
    }
  }
  free(line);
  free(saved);
}

static void test_arguments(void)
{
  tmpltr_t *ctx = tmpltr_new();
  char *big = malloc(100001);
  int code;

  for (code = TMPLTR_ERR_CANCELLED - 1; code <= TMPLTR_OK; code++)
    CHECK(strlen(tmpltr_strerror(code)) > 0);
  CHECK(strcmp(tmpltr_strerror(TMPLTR_OK), "Success") == 0);
  CHECK(strcmp(tmpltr_strerror(TMPLTR_LINE_NEW), "Success") == 0);
  CHECK(strcmp(tmpltr_strerror(TMPLTR_ERR_CANCELLED - 1), "Unknown error") == 0);

  CHECK(tmpltr_set_debug(ctx, 0) == TMPLTR_OK);
  CHECK(tmpltr_set_debug(NULL, 0) == TMPLTR_ERR_INVALID);
  CHECK(tmpltr_set_cluster(NULL, 1) == TMPLTR_ERR_INVALID);
  CHECK(tmpltr_set_cluster_depth(NULL, 1) == TMPLTR_ERR_INVALID);
  CHECK(tmpltr_set_cluster_depth(ctx, TMPLTR_MAX_CLUSTER_DEPTH + 1) == TMPLTR_ERR_INVALID);
  CHECK(tmpltr_set_greedy(NULL, 1) == TMPLTR_ERR_INVALID);
  CHECK(tmpltr_set_log_callback(NULL, NULL, NULL) == TMPLTR_ERR_INVALID);
  CHECK(tmpltr_set_match_callback(NULL, NULL, NULL) == TMPLTR_ERR_INVALID);
  CHECK(tmpltr_set_progress_callback(NULL, NULL, 1, NULL) == TMPLTR_ERR_INVALID);
  CHECK(tmpltr_ignore_template(NULL, "%s") == TMPLTR_ERR_INVALID);
  CHECK(tmpltr_ignore_template(ctx, NULL) == TMPLTR_ERR_INVALID);
  CHECK(tmpltr_ignore_template_file(NULL, "x") == TMPLTR_ERR_INVALID);
  CHECK(tmpltr_match_template(NULL, "%s") == TMPLTR_ERR_INVALID);
  CHECK(tmpltr_match_template(ctx, NULL) == TMPLTR_ERR_INVALID);
  CHECK(tmpltr_match_template_file(NULL, "x") == TMPLTR_ERR_INVALID);
  CHECK(tmpltr_match_line(NULL, "x") == TMPLTR_ERR_INVALID);
  CHECK(tmpltr_match_line_file(NULL, "x") == TMPLTR_ERR_INVALID);
  CHECK(tmpltr_process_file(NULL, "x") == TMPLTR_ERR_INVALID);
  CHECK(tmpltr_process_fd(NULL, 0) == TMPLTR_ERR_INVALID);
  CHECK(tmpltr_parse_line(NULL, "x", 1) == TMPLTR_ERR_INVALID);
  CHECK(tmpltr_parse_line(ctx, NULL, 1) == TMPLTR_ERR_INVALID);

  /* there is no short limit for a template */
  memset(big, 'g', 100000);
  big[100000] = '\0';
  CHECK(tmpltr_ignore_template(ctx, big) == TMPLTR_OK);

  /* an error must not turn on match mode */
  CHECK(LINE(ctx, "still collecting") == TMPLTR_LINE_NEW);
  tmpltr_free(ctx);
  free(big);
}

/* contexts are independent, each thread has its own number of templates */
static void *worker(void *arg)
{
  int templates = *(int *)arg;
  tmpltr_t *ctx = tmpltr_new();
  char line[512];
  int i, j, pos;

  tmpltr_set_cluster(ctx, 1);
  for (i = 0; i < 20000; i++)
  {
    pos = snprintf(line, sizeof(line), "worker");
    for (j = 0; j < i % templates; j++)
      pos += snprintf(line + pos, sizeof(line) - (size_t)pos, " w%dz", i);
    tmpltr_process_line(ctx, line, (size_t)pos);
  }
  *(int *)arg = (int)tmpltr_template_count(ctx);
  tmpltr_free(ctx);
  return NULL;
}

static void test_threads(void)
{
  pthread_t threads[4];
  int counts[4] = {3, 11, 23, 37};
  int expect[4] = {3, 11, 23, 37};
  int i;

  for (i = 0; i < 4; i++)
    CHECK(pthread_create(&threads[i], NULL, worker, &counts[i]) == 0);
  for (i = 0; i < 4; i++)
  {
    pthread_join(threads[i], NULL);
    CHECK(counts[i] == expect[i]);
  }
}

int main(void)
{
  CHECK(strlen(tmpltr_version()) > 0);
  test_collect();
  test_cluster();
  test_blank();
  test_nul();
  test_lists();
  test_parse();
  test_mixed_case();
  test_many(0);
  test_many(1);
  test_file();
  test_errors();
  test_arguments();
  test_limit();
  test_memory_limit();
  test_long_fields();
  test_long_templates();
  test_threads();

  if (failures)
    return EXIT_FAILURE;
  printf("libtmpltr %s: all tests passed\n", tmpltr_version());
  return EXIT_SUCCESS;
}
