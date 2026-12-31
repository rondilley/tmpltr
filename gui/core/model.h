/*****
 *
 * Description: Work of the graphical programs that does not use a toolkit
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

#ifndef MODEL_DOT_H
#define MODEL_DOT_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

/****
 *
 * The program for each system (Windows, Linux, macOS) has only the windows and
 * the threads. All text here is UTF-8, or the bytes from a log file.
 *
 * There are no global variables. Functions that return int return TRUE (1), or
 * FALSE (0) if there is no memory or a file failed.
 *
 ****/

/* most matching lines to keep, the others are only counted */
#define MODEL_MAX_LINES 100000
#define MODEL_MAX_LINE_BYTES (256 * 1024 * 1024)

/* longest file with templates to ignore */
#define MODEL_MAX_LIST_BYTES (256 * 1024 * 1024)

/* a list of strings */
typedef struct {
  char **items;
  size_t count;
  size_t size;
} textList_t;

int listAdd(textList_t *list, const char *text, size_t len);
int listCopy(textList_t *to, const textList_t *from);
void listTruncate(textList_t *list, size_t count);
void listFree(textList_t *list);

/* Files with templates to ignore. Comments are kept, so that the user does not
   lose them when the list is saved again. */
int listLoad(textList_t *list, FILE *in);
int listSave(const textList_t *list, FILE *out);

typedef struct {
  int cluster;
  int cluster_depth;
  int greedy;
  uint64_t max_templates;
  uint64_t max_memory; /* bytes */
} options_t;

void optionsInit(options_t *options);

/* one template */
typedef struct {
  char *pattern;
  char *clustered; /* NULL if clustering was off */
  char *sample;
  uint64_t count;
  int ignored;
} row_t;

/* bytes are for all files, return nonzero to stop */
typedef int (*jobProgress_fn)(uint64_t lines, uint64_t bytes, void *user);

/****
 *
 * One pass through the files. Without a match template it collects templates,
 * with one it collects the lines that have this template.
 *
 * jobRun() can take a long time, call it in a worker thread. The job is only
 * for that thread until jobRun() returns.
 *
 ****/

typedef struct {
  /* set these before jobRun() */
  options_t options;
  textList_t files;
  textList_t ignore;
  char *match;
  jobProgress_fn progress;
  void *user;

  /* results, they are also good for the files that were processed if the
     user stopped the job or if one file failed */
  row_t *rows;
  size_t row_count;
  size_t row_size;
  textList_t lines;
  uint64_t matches;   /* can be more than there are in lines */
  uint64_t line_count;
  uint64_t dropped;   /* lines that are not in rows, a limit was reached */
  uint64_t memory;
  textList_t errors;
  int cancelled;
  int out_of_memory;

  /* only for jobRun() */
  uint64_t lines_before;
  uint64_t bytes_before;
  uint64_t bytes_file;
  size_t line_bytes;
} job_t;

job_t *jobNew(void);
void jobRun(job_t *job);
void jobFree(job_t *job);

/* set row_t.ignored for templates that are in the list */
int jobApplyIgnore(job_t *job, const textList_t *ignore);

/* the rows on the screen, sorted and without the ignored ones */
#define SORT_COUNT 0
#define SORT_TEMPLATE 1
#define SORT_SAMPLE 2

typedef struct {
  row_t **rows;
  size_t count;
  size_t size;
} view_t;

/* filter can be NULL, upper and lower case ASCII are the same */
int viewUpdate(view_t *view, job_t *job, const char *filter, int column, int descending);
void viewFree(view_t *view);

/* what the user sees for a row */
const char *rowTemplate(const row_t *row);

#define EXPORT_TEMPLATES 0 /* a file for tmpltr -t */
#define EXPORT_TEXT 1      /* same as the output of tmpltr */
#define EXPORT_CSV 2

int viewExport(const view_t *view, int format, FILE *out);

/****
 *
 * Log data comes from anybody. Characters that control the display, and bytes
 * that are not UTF-8, become \xNN. Tabs stay. The result is always complete
 * UTF-8 with a NUL, and free() releases it. Text after max bytes is not used,
 * 0 is no limit.
 *
 ****/

char *safeText(const char *text, size_t max);

#endif /* MODEL_DOT_H */
