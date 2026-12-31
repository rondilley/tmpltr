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


#include "model.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include "../../include/libtmpltr.h"

#define FALSE 0
#define TRUE 1

/* lines between two calls of the progress function */
#define PROGRESS_INTERVAL 256

/****
 *
 * lists of strings
 *
 ****/

static char *copyText(const char *text, size_t len)
{
  char *copy = malloc(len + 1);

  if (copy == NULL)
    return NULL;
  memcpy(copy, text, len);
  copy[len] = '\0';
  return copy;
}

int listAdd(textList_t *list, const char *text, size_t len)
{
  if (list->count == list->size)
  {
    size_t size = list->size ? 2 * list->size : 16;
    char **items = realloc(list->items, size * sizeof(char *));

    if (items == NULL)
      return FALSE;
    list->items = items;
    list->size = size;
  }
  if ((list->items[list->count] = copyText(text, len)) == NULL)
    return FALSE;
  list->count++;
  return TRUE;
}

int listCopy(textList_t *to, const textList_t *from)
{
  size_t i;

  for (i = 0; i < from->count; i++)
    if (!listAdd(to, from->items[i], strlen(from->items[i])))
      return FALSE;
  return TRUE;
}

void listTruncate(textList_t *list, size_t count)
{
  while (list->count > count)
    free(list->items[--list->count]);
}

void listFree(textList_t *list)
{
  listTruncate(list, 0);
  free(list->items);
  memset(list, 0, sizeof(*list));
}

/* the line endings and the NUL rule are the same as in the library */
static int addLines(textList_t *list, char *text, size_t len)
{
  size_t start = 0, i;

  for (i = 0; i <= len; i++)
  {
    if (i < len && text[i] == '\0')
      text[i] = '\001';
    if (i < len && text[i] != '\n' && text[i] != '\r')
      continue;
    if (i > start && !listAdd(list, text + start, i - start))
      return FALSE;
    start = i + 1;
  }
  return TRUE;
}

int listLoad(textList_t *list, FILE *in)
{
  size_t before = list->count, size = 0, len = 0, got;
  char *text = NULL, *more;
  int ret;

  do
  {
    if (len == size)
    {
      size = size ? 2 * size : 65536;
      if (size > MODEL_MAX_LIST_BYTES)
      {
        free(text);
        errno = EFBIG;
        return FALSE;
      }
      if ((more = realloc(text, size)) == NULL)
      {
        free(text);
        errno = ENOMEM;
        return FALSE;
      }
      text = more;
    }
    got = fread(text + len, 1, size - len, in);
    len += got;
  } while (got > 0);

  if (ferror(in))
  {
    free(text);
    errno = EIO;
    return FALSE;
  }

  /* all of the file or nothing */
  if (!(ret = addLines(list, text, len)))
  {
    listTruncate(list, before);
    errno = ENOMEM;
  }
  free(text);
  return ret;
}

int listSave(const textList_t *list, FILE *out)
{
  size_t i;

  for (i = 0; i < list->count; i++)
  {
    fputs(list->items[i], out);
    fputc('\n', out);
  }
  return !ferror(out);
}

/****
 *
 * jobs
 *
 ****/

void optionsInit(options_t *options)
{
  memset(options, 0, sizeof(*options));
  options->cluster_depth = TMPLTR_DEFAULT_CLUSTER_DEPTH;
  options->max_templates = TMPLTR_DEFAULT_MAX_TEMPLATES;
  options->max_memory = TMPLTR_DEFAULT_MAX_MEMORY;
}

job_t *jobNew(void)
{
  job_t *job = calloc(1, sizeof(job_t));

  if (job != NULL)
    optionsInit(&job->options);
  return job;
}

void jobFree(job_t *job)
{
  size_t i;

  if (job == NULL)
    return;
  for (i = 0; i < job->row_count; i++)
  {
    free(job->rows[i].pattern);
    free(job->rows[i].clustered);
    free(job->rows[i].sample);
  }
  free(job->rows);
  free(job->match);
  listFree(&job->files);
  listFree(&job->ignore);
  listFree(&job->lines);
  listFree(&job->errors);
  free(job);
}

static void addError(job_t *job, const char *text)
{
  if (!listAdd(&job->errors, text, strlen(text)))
    job->out_of_memory = TRUE;
}

static void onLog(int level, const char *message, void *user)
{
  if (level == TMPLTR_LOG_ERROR)
    addError(user, message);
}

static int onProgress(uint64_t lines, uint64_t bytes, void *user)
{
  job_t *job = user;

  job->bytes_file = bytes;
  return job->out_of_memory ||
         (job->progress != NULL &&
          job->progress(job->lines_before + lines, job->bytes_before + bytes, job->user));
}

static void onMatch(const char *line, size_t len, void *user)
{
  job_t *job = user;

  /* after the first line that does not fit no other line is kept, so that the
     list has no gaps */
  if (job->lines.count != job->matches++ || job->lines.count >= MODEL_MAX_LINES ||
      len > MODEL_MAX_LINE_BYTES - job->line_bytes)
    return;
  if (!listAdd(&job->lines, line, len))
    job->out_of_memory = TRUE;
  job->line_bytes += len;
}

static int onTemplate(const tmpltr_template_t *record, void *user)
{
  job_t *job = user;
  row_t *row;

  if (job->row_count == job->row_size)
  {
    size_t size = job->row_size ? 2 * job->row_size : 1024;
    row_t *rows = realloc(job->rows, size * sizeof(row_t));

    if (rows == NULL)
    {
      job->out_of_memory = TRUE;
      return TRUE;
    }
    job->rows = rows;
    job->row_size = size;
  }

  row = &job->rows[job->row_count];
  memset(row, 0, sizeof(*row));
  row->count = record->count;
  row->pattern = copyText(record->pattern, strlen(record->pattern));
  row->sample = copyText(record->sample, strlen(record->sample));
  if (record->clustered != NULL)
    row->clustered = copyText(record->clustered, strlen(record->clustered));
  /* jobFree() also releases a row that is not complete */
  job->row_count++;
  if (row->pattern == NULL || row->sample == NULL ||
      (record->clustered != NULL && row->clustered == NULL))
    job->out_of_memory = TRUE;
  return job->out_of_memory;
}

static int setOptions(job_t *job, tmpltr_t *ctx)
{
  size_t i;
  int ret;

  tmpltr_set_log_callback(ctx, onLog, job);
  tmpltr_set_match_callback(ctx, onMatch, job);
  tmpltr_set_progress_callback(ctx, onProgress, PROGRESS_INTERVAL, job);
  tmpltr_set_cluster(ctx, job->options.cluster);
  tmpltr_set_greedy(ctx, job->options.greedy);
  tmpltr_set_max_templates(ctx, job->options.max_templates);
  tmpltr_set_max_memory(ctx, job->options.max_memory);
  if ((ret = tmpltr_set_cluster_depth(ctx, job->options.cluster_depth)) != TMPLTR_OK)
    return ret;

  if (job->match != NULL)
    return tmpltr_match_template(ctx, job->match);
  for (i = 0; i < job->ignore.count; i++)
    if (job->ignore.items[i][0] != '#' &&
        (ret = tmpltr_ignore_template(ctx, job->ignore.items[i])) != TMPLTR_OK)
      return ret;
  return TMPLTR_OK;
}

void jobRun(job_t *job)
{
  tmpltr_t *ctx = tmpltr_new();
  size_t i;
  int ret;

  if (ctx == NULL)
  {
    job->out_of_memory = TRUE;
    return;
  }

  if ((ret = setOptions(job, ctx)) != TMPLTR_OK)
    addError(job, tmpltr_last_error(ctx));

  for (i = 0; ret == TMPLTR_OK && i < job->files.count; i++)
  {
    job->bytes_file = 0;
    ret = tmpltr_process_file(ctx, job->files.items[i]);
    job->lines_before = tmpltr_line_count(ctx);
    job->bytes_before += job->bytes_file;

    if (ret == TMPLTR_ERR_IO)
    {
      /* go on with the other files, the user sees the problem at the end */
      addError(job, tmpltr_last_error(ctx));
      ret = TMPLTR_OK;
    }
  }
  if (ret == TMPLTR_ERR_CANCELLED && !job->out_of_memory)
    job->cancelled = TRUE;
  else if (ret == TMPLTR_ERR_NOMEM)
    job->out_of_memory = TRUE;

  job->line_count = tmpltr_line_count(ctx);
  job->dropped = tmpltr_dropped_count(ctx);
  job->memory = tmpltr_memory_used(ctx);
  if (job->match == NULL && !job->out_of_memory &&
      tmpltr_foreach(ctx, onTemplate, job) == TMPLTR_ERR_NOMEM)
    job->out_of_memory = TRUE;
  tmpltr_free(ctx);
}

static int compareText(const void *a, const void *b)
{
  return strcmp(*(char *const *)a, *(char *const *)b);
}

int jobApplyIgnore(job_t *job, const textList_t *ignore)
{
  char **sorted = NULL;
  size_t i;

  if (ignore->count > 0)
  {
    if ((sorted = malloc(ignore->count * sizeof(char *))) == NULL)
      return FALSE;
    memcpy(sorted, ignore->items, ignore->count * sizeof(char *));
    qsort(sorted, ignore->count, sizeof(char *), compareText);
  }
  /* a template that starts with # is a comment in the list */
  for (i = 0; i < job->row_count; i++)
    job->rows[i].ignored = sorted != NULL && job->rows[i].pattern[0] != '#' &&
                           bsearch(&job->rows[i].pattern, sorted, ignore->count, sizeof(char *),
                                   compareText) != NULL;
  free(sorted);
  return TRUE;
}

/****
 *
 * views
 *
 ****/

const char *rowTemplate(const row_t *row)
{
  return row->clustered != NULL ? row->clustered : row->pattern;
}

/* rows with the same value always have the same order */
static int byPattern(const row_t *a, const row_t *b)
{
  return strcmp(a->pattern, b->pattern);
}

static int byCount(const void *a, const void *b)
{
  const row_t *x = *(row_t *const *)a, *y = *(row_t *const *)b;

  if (x->count != y->count)
    return x->count < y->count ? -1 : 1;
  return byPattern(x, y);
}

static int byTemplate(const void *a, const void *b)
{
  const row_t *x = *(row_t *const *)a, *y = *(row_t *const *)b;
  int ret = strcmp(rowTemplate(x), rowTemplate(y));

  return ret != 0 ? ret : byPattern(x, y);
}

static int bySample(const void *a, const void *b)
{
  const row_t *x = *(row_t *const *)a, *y = *(row_t *const *)b;
  int ret = strcmp(x->sample, y->sample);

  return ret != 0 ? ret : byPattern(x, y);
}

static unsigned char lower(char c)
{
  return (unsigned char)(c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c);
}

static int contains(const char *text, const char *part)
{
  size_t i;

  for (;; text++)
  {
    for (i = 0; part[i] != '\0' && lower(text[i]) == lower(part[i]); i++)
      ;
    if (part[i] == '\0')
      return TRUE;
    if (*text == '\0')
      return FALSE;
  }
}

int viewUpdate(view_t *view, job_t *job, const char *filter, int column, int descending)
{
  static int (*const compare[])(const void *, const void *) = { byCount, byTemplate, bySample };
  size_t i;

  view->count = 0;
  if (job == NULL)
    return TRUE;
  if (view->size < job->row_count)
  {
    row_t **rows = realloc(view->rows, job->row_count * sizeof(row_t *));

    if (rows == NULL)
      return FALSE;
    view->rows = rows;
    view->size = job->row_count;
  }

  for (i = 0; i < job->row_count; i++)
  {
    row_t *row = &job->rows[i];

    if (row->ignored)
      continue;
    if (filter != NULL && filter[0] != '\0' && !contains(rowTemplate(row), filter) &&
        !contains(row->sample, filter))
      continue;
    view->rows[view->count++] = row;
  }
  if (view->count > 1)
    qsort(view->rows, view->count, sizeof(row_t *), compare[column]);
  if (descending)
    for (i = 0; i < view->count / 2; i++)
    {
      row_t *row = view->rows[i];

      view->rows[i] = view->rows[view->count - 1 - i];
      view->rows[view->count - 1 - i] = row;
    }
  return TRUE;
}

void viewFree(view_t *view)
{
  free(view->rows);
  memset(view, 0, sizeof(*view));
}

/****
 *
 * text
 *
 ****/

/* length of the character at s, 0 if it is not safe to show */
static size_t safeLength(const unsigned char *s, size_t len)
{
  size_t size, i;

  if (s[0] < 0x80)
    return (s[0] >= ' ' && s[0] != 0x7f) || s[0] == '\t';

  if (s[0] >= 0xc2 && s[0] <= 0xdf)
    size = 2;
  else if (s[0] >= 0xe0 && s[0] <= 0xef)
    size = 3;
  else if (s[0] >= 0xf0 && s[0] <= 0xf4)
    size = 4;
  else
    return 0;
  if (len < size)
    return 0;
  for (i = 1; i < size; i++)
    if ((s[i] & 0xc0) != 0x80)
      return 0;
  /* U+0080 to U+009F, values with too many bytes, surrogates, too large */
  if ((s[0] == 0xc2 && s[1] < 0xa0) || (s[0] == 0xe0 && s[1] < 0xa0) ||
      (s[0] == 0xed && s[1] > 0x9f) || (s[0] == 0xf0 && s[1] < 0x90) ||
      (s[0] == 0xf4 && s[1] > 0x8f))
    return 0;
  /* U+200B to U+200F, U+2028 to U+202E and U+2060 to U+206F: these are not
     visible, start a new line or change the direction of the text after them */
  if (s[0] == 0xe2 && s[1] == 0x80 &&
      ((s[2] >= 0x8b && s[2] <= 0x8f) || (s[2] >= 0xa8 && s[2] <= 0xae)))
    return 0;
  if (s[0] == 0xe2 && s[1] == 0x81 && s[2] >= 0xa0 && s[2] <= 0xaf)
    return 0;
  return size;
}

char *safeText(const char *text, size_t max)
{
  static const char hex[] = "0123456789abcdef";
  const unsigned char *s = (const unsigned char *)text;
  size_t len = strlen(text), pos = 0, size, out = 0;
  char *safe;

  if (max != 0 && len > max)
  {
    /* do not cut in the middle of a character */
    for (len = max; len > 0 && max - len < 3 && (s[len] & 0xc0) == 0x80; len--)
      ;
  }
  if ((safe = malloc(4 * len + 1)) == NULL)
    return NULL;
  while (pos < len)
  {
    if ((size = safeLength(s + pos, len - pos)) > 0)
    {
      memcpy(safe + out, s + pos, size);
      out += size;
      pos += size;
      continue;
    }
    safe[out++] = '\\';
    safe[out++] = 'x';
    safe[out++] = hex[s[pos] >> 4];
    safe[out++] = hex[s[pos] & 15];
    pos++;
  }
  safe[out] = '\0';
  return safe;
}

/****
 *
 * export
 *
 ****/

/* A spreadsheet starts a cell with one of these characters as a formula, and
   somebody can put a formula in log data. The apostrophe makes it text. */
static void writeCsv(const char *text, FILE *out)
{
  fputc('"', out);
  if (text[0] != '\0' && strchr("=+-@\t", text[0]) != NULL)
    fputc('\'', out);
  for (; *text != '\0'; text++)
  {
    if (*text == '"')
      fputc('"', out);
    fputc(*text, out);
  }
  fputc('"', out);
}

int viewExport(const view_t *view, int format, FILE *out)
{
  size_t i;

  /* the mark lets Excel know that this is UTF-8 */
  if (format == EXPORT_CSV)
    fputs("\xef\xbb\xbf" "Count,Template,First line\n", out);

  for (i = 0; i < view->count && !ferror(out); i++)
  {
    const row_t *row = view->rows[i];
    char *text, *sample;

    if (format == EXPORT_TEMPLATES)
    {
      fprintf(out, "%s\n", row->pattern);
      continue;
    }

    text = safeText(rowTemplate(row), 0);
    sample = safeText(row->sample, 0);
    if (text == NULL || sample == NULL)
    {
      free(text);
      free(sample);
      errno = ENOMEM;
      return FALSE;
    }
    if (format == EXPORT_CSV)
    {
      fprintf(out, "%llu,", (unsigned long long)row->count);
      writeCsv(text, out);
      fputc(',', out);
      writeCsv(sample, out);
      fputc('\n', out);
    }
    else
    {
      fprintf(out, "%12llu %s", (unsigned long long)row->count, text);
      if (row->clustered == NULL || row->count > 1)
        fprintf(out, "||%s", sample);
      fputc('\n', out);
    }
    free(text);
    free(sample);
  }
  return !ferror(out);
}
