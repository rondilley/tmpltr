/*****
 *
 * Description: Tests for the shared part of the graphical programs
 *
 * Copyright (c) 2026, Ron Dilley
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


#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "model.h"

static int failures;

#define CHECK(expr)                                               \
  do                                                              \
  {                                                               \
    if (!(expr))                                                  \
    {                                                             \
      fprintf(stderr, "FAILED %s:%d %s\n", __FILE__, __LINE__, #expr); \
      failures++;                                                 \
    }                                                             \
  } while (0)

#define LOG_FILE "check_model.log"
#define LIST_FILE "check_model.txt"

static void writeFile(const char *path, const char *text, size_t len)
{
  FILE *out = fopen(path, "wb");

  if (out == NULL || fwrite(text, 1, len, out) != len || fclose(out) != 0)
  {
    fprintf(stderr, "Unable to write %s\n", path);
    exit(EXIT_FAILURE);
  }
}

static char *readAll(const char *path)
{
  static char buf[4096];
  FILE *in = fopen(path, "rb");
  size_t len = 0;

  if (in != NULL)
  {
    len = fread(buf, 1, sizeof(buf) - 1, in);
    fclose(in);
  }
  buf[len] = '\0';
  return buf;
}

static const char LOG[] = "Failed login from 10.0.0.1\n"
                          "Failed login from 10.0.0.2\n"
                          "=cmd disk 7 \"full\"\n"
                          "Failed login from 10.0.0.3\n";

static job_t *newJob(void)
{
  job_t *job = jobNew();

  if (job == NULL || !listAdd(&job->files, LOG_FILE, strlen(LOG_FILE)))
    exit(EXIT_FAILURE);
  return job;
}

static row_t *findRow(job_t *job, uint64_t count)
{
  size_t i;

  for (i = 0; i < job->row_count; i++)
    if (job->rows[i].count == count)
      return &job->rows[i];
  fprintf(stderr, "No template with %d lines\n", (int)count);
  exit(EXIT_FAILURE);
}

static void testTemplates(void)
{
  job_t *job = newJob();
  view_t view = { 0 };
  row_t *login;

  job->options.cluster = 1;
  jobRun(job);
  CHECK(job->line_count == 4 && job->row_count == 2 && job->errors.count == 0);
  CHECK(!job->cancelled && !job->out_of_memory && job->dropped == 0);
  login = findRow(job, 3);
  CHECK(strcmp(login->sample, "Failed login from 10.0.0.1") == 0);
  CHECK(strcmp(login->pattern, "%s %s %s %i") == 0);
  CHECK(strcmp(rowTemplate(login), "Failed login from %i") == 0);

  CHECK(viewUpdate(&view, job, NULL, SORT_COUNT, 0) && view.count == 2 && view.rows[1] == login);
  CHECK(viewUpdate(&view, job, NULL, SORT_COUNT, 1) && view.count == 2 && view.rows[0] == login);
  CHECK(viewUpdate(&view, job, "fAILED", SORT_SAMPLE, 0) && view.count == 1 && view.rows[0] == login);
  CHECK(viewUpdate(&view, job, "FULL", SORT_TEMPLATE, 0) && view.count == 1 && view.rows[0] != login);
  CHECK(viewUpdate(&view, job, "not there", SORT_TEMPLATE, 0) && view.count == 0);
  CHECK(viewUpdate(&view, NULL, NULL, SORT_COUNT, 0) && view.count == 0);
  viewFree(&view);
  jobFree(job);
}

static void testIgnore(void)
{
  job_t *job = newJob();
  textList_t ignore = { 0 };
  view_t view = { 0 };

  jobRun(job);
  CHECK(listAdd(&ignore, "# comment", 9) && listAdd(&ignore, "%s %s %s %i", 11));
  CHECK(jobApplyIgnore(job, &ignore));
  CHECK(viewUpdate(&view, job, NULL, SORT_COUNT, 0) && view.count == 1 && view.rows[0]->count == 1);
  listTruncate(&ignore, 0);
  CHECK(jobApplyIgnore(job, &ignore));
  CHECK(viewUpdate(&view, job, NULL, SORT_COUNT, 0) && view.count == 2);
  viewFree(&view);
  jobFree(job);

  /* the library ignores them too */
  CHECK(listAdd(&ignore, "# comment", 9) && listAdd(&ignore, "%s %s %s %i", 11));
  job = newJob();
  CHECK(listCopy(&job->ignore, &ignore));
  jobRun(job);
  CHECK(job->line_count == 4 && job->row_count == 1 && job->rows[0].count == 1);
  jobFree(job);
  listFree(&ignore);
}

static void testLists(void)
{
  static const char text[] = "# my list\r\n%s %d\n\nlast\0one";
  textList_t list = { 0 };
  FILE *file;

  writeFile(LIST_FILE, text, sizeof(text) - 1);
  CHECK((file = fopen(LIST_FILE, "rb")) != NULL && listLoad(&list, file));
  fclose(file);
  CHECK(list.count == 3 && strcmp(list.items[0], "# my list") == 0);
  CHECK(strcmp(list.items[1], "%s %d") == 0 && strcmp(list.items[2], "last\001one") == 0);
  CHECK((file = fopen(LIST_FILE, "wb")) != NULL && listSave(&list, file));
  fclose(file);
  CHECK(strcmp(readAll(LIST_FILE), "# my list\n%s %d\nlast\001one\n") == 0);
  listFree(&list);
  remove(LIST_FILE);
}

static void testMatch(void)
{
  job_t *job = newJob();

  job->match = malloc(12);
  memcpy(job->match, "%s %s %s %i", 12);
  jobRun(job);
  CHECK(job->matches == 3 && job->lines.count == 3 && job->row_count == 0);
  CHECK(strcmp(job->lines.items[2], "Failed login from 10.0.0.3") == 0);
  jobFree(job);
}

/* one file that fails must not hide the results from the others */
static void testErrors(void)
{
  job_t *job = jobNew();

  CHECK(listAdd(&job->files, "no such file", 12) && listAdd(&job->files, LOG_FILE, strlen(LOG_FILE)));
  jobRun(job);
  CHECK(job->errors.count == 1 && strstr(job->errors.items[0], "no such file") != NULL);
  CHECK(job->row_count == 2 && job->line_count == 4);
  jobFree(job);

  job = newJob();
  job->options.max_templates = 1;
  jobRun(job);
  CHECK(job->dropped == 1 && job->row_count == 1 && job->errors.count == 1);
  jobFree(job);
}

static int stop(uint64_t lines, uint64_t bytes, void *user)
{
  CHECK(bytes > 0);
  *(uint64_t *)user = lines;
  return lines > 4000;
}

/* the line numbers go on from one file to the next */
static void testCancel(void)
{
  job_t *job = newJob();
  FILE *out = fopen(LIST_FILE, "wb");
  uint64_t last = 0;
  int i;

  CHECK(out != NULL);
  for (i = 0; i < 3000; i++)
    fprintf(out, "line %d\n", 1000 + i);
  fclose(out);
  CHECK(listAdd(&job->files, LIST_FILE, strlen(LIST_FILE)));
  CHECK(listAdd(&job->files, LIST_FILE, strlen(LIST_FILE)));
  job->progress = stop;
  job->user = &last;
  jobRun(job);
  CHECK(job->cancelled && last > 4000 && last < 4000 + 512 && job->line_count >= last);
  CHECK(job->row_count == 3);
  jobFree(job);
  remove(LIST_FILE);
}

static int safeIs(const char *text, size_t max, const char *expected)
{
  char *safe = safeText(text, max);
  int same = safe != NULL && strcmp(safe, expected) == 0;

  if (!same)
    fprintf(stderr, "got [%s]\n", safe ? safe : "(null)");
  free(safe);
  return same;
}

static void testText(void)
{
  CHECK(safeIs("", 0, ""));
  CHECK(safeIs("a\tb \xc3\xa9", 0, "a\tb \xc3\xa9"));
  CHECK(safeIs("\033[2J\x7f", 0, "\\x1b[2J\\x7f"));
  CHECK(safeIs("\xff\xc3", 0, "\\xff\\xc3"));
  CHECK(safeIs("a\xe2\x80\xae" "b", 0, "a\\xe2\\x80\\xaeb"));
  CHECK(safeIs("\xe2\x80\xa6", 0, "\xe2\x80\xa6"));
  CHECK(safeIs("ab\xc3\xa9", 3, "ab"));
  CHECK(safeIs("abcdef", 3, "abc"));
}

static void testExport(void)
{
  job_t *job = newJob();
  view_t view = { 0 };
  FILE *out;

  jobRun(job);
  CHECK(viewUpdate(&view, job, NULL, SORT_COUNT, 1));
  CHECK((out = fopen(LIST_FILE, "wb")) != NULL && viewExport(&view, EXPORT_TEMPLATES, out));
  fclose(out);
  CHECK(strncmp(readAll(LIST_FILE), "%s %s %s %i\n", 12) == 0);
  CHECK((out = fopen(LIST_FILE, "wb")) != NULL && viewExport(&view, EXPORT_TEXT, out));
  fclose(out);
  CHECK(strncmp(readAll(LIST_FILE), "           3 %s %s %s %i||Failed login from 10.0.0.1\n", 52) == 0);
  CHECK((out = fopen(LIST_FILE, "wb")) != NULL && viewExport(&view, EXPORT_CSV, out));
  fclose(out);
  CHECK(strstr(readAll(LIST_FILE), "\n3,\"%s %s %s %i\",\"Failed login from 10.0.0.1\"\n") != NULL);
  CHECK(strstr(readAll(LIST_FILE), ",\"'=cmd disk 7 \"\"full\"\"\"\n") != NULL);
  viewFree(&view);
  jobFree(job);
  remove(LIST_FILE);
}

int main(void)
{
  writeFile(LOG_FILE, LOG, sizeof(LOG) - 1);
  testTemplates();
  testIgnore();
  testLists();
  testMatch();
  testErrors();
  testCancel();
  testText();
  testExport();
  remove(LOG_FILE);
  if (failures == 0)
    printf("model: all tests passed\n");
  return failures ? EXIT_FAILURE : EXIT_SUCCESS;
}
