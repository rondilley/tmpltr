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
  CHECK(tmpltr_process_line(ctx, "\0abc", 4) == TMPLTR_LINE_EMPTY);
  tmpltr_free(ctx);

  ctx = tmpltr_new();
  CHECK(tmpltr_match_template(ctx, "%s %s") == TMPLTR_OK);
  CHECK(LINE(ctx, "hello world") == TMPLTR_LINE_MATCH);
  CHECK(LINE(ctx, "") == TMPLTR_LINE_NO_MATCH);
  tmpltr_free(ctx);
}

static void test_lists(void)
{
  tmpltr_t *ctx = tmpltr_new();
  char match[256] = "";
  int stops = 0;

  CHECK(tmpltr_ignore_template(ctx, "%s %d") == TMPLTR_OK);
  CHECK(tmpltr_ignore_template(ctx, "%s %d") == TMPLTR_OK);
  CHECK(LINE(ctx, "started 5") == TMPLTR_LINE_IGNORED);
  CHECK(LINE(ctx, "a b c") == TMPLTR_LINE_NEW);
  CHECK(LINE(ctx, "hello world") == TMPLTR_LINE_NEW);
  CHECK(tmpltr_template_count(ctx) == 2);
  CHECK(tmpltr_foreach(ctx, stop, &stops) == TMPLTR_ERR_CANCELLED && stops == 1);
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

  /* longer than any field or line buffer */
  CHECK(tmpltr_set_log_callback(ctx, on_log, &errors) == TMPLTR_OK);
  memset(big, 'g', 100000);
  big[100000] = '\0';
  CHECK(LINE(ctx, big) >= 0);
  CHECK(errors > 0);
  memset(big, '.', 100000);
  CHECK(LINE(ctx, big) >= 0);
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
  test_lists();
  test_parse();
  test_file();
  test_errors();
  test_threads();

  if (failures)
    return EXIT_FAILURE;
  printf("libtmpltr %s: all tests passed\n", tmpltr_version());
  return EXIT_SUCCESS;
}
