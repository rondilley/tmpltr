/*
 * Fuzz test of the library, with a full log file for each run.
 *
 * - tmpltr_process_fd() and tmpltr_process_line() give the same templates.
 * - The template counts add up to the number of lines.
 * - The templates of a file hide all lines of that file.
 *
 * The first two bytes of the input are the options, the rest is the file.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "libtmpltr.h"

#define FAIL(...)                                                 \
  do                                                              \
  {                                                               \
    fprintf(stderr, "FAIL: " __VA_ARGS__);                        \
    fputc('\n', stderr);                                          \
    abort();                                                      \
  } while (0)

typedef struct {
  uint64_t records;
  uint64_t lines;
  uint64_t hash;      /* of all records, in sequence */
  tmpltr_t *ignore;   /* gets all templates, can be NULL */
} result_t;

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

static uint64_t add_text(uint64_t hash, const char *text)
{
  if (text == NULL)
    text = "(null)";
  do
    hash = (hash ^ (unsigned char)*text) * 1099511628211ULL;
  while (*text++ != '\0');
  return hash;
}

static int collect(const tmpltr_template_t *record, void *user)
{
  result_t *result = user;

  result->records++;
  result->lines += record->count;
  result->hash = add_text(result->hash, record->pattern);
  result->hash = add_text(result->hash, record->clustered);
  result->hash = add_text(result->hash, record->sample) + record->count;
  if (result->ignore != NULL && tmpltr_ignore_template(result->ignore, record->pattern) != TMPLTR_OK)
    FAIL("unable to ignore template [%s]", record->pattern);
  return 0;
}

static tmpltr_t *new_context(const uint8_t *options)
{
  tmpltr_t *ctx = tmpltr_new();

  if (ctx == NULL)
    FAIL("out of memory");
  tmpltr_set_greedy(ctx, options[0] & 1);
  tmpltr_set_cluster(ctx, options[0] & 2);
  tmpltr_set_cluster_depth(ctx, 1 + options[1] % 50);
  return ctx;
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
  static FILE *file;
  result_t by_file = {0}, by_line = {0};
  tmpltr_t *a, *b, *c;
  const char *line, *end, *next;
  uint64_t used = 0;
  int ret, pass, fd;

  if (size < 3)
    return 0;
  if (file == NULL && (file = tmpfile()) == NULL)
    FAIL("unable to make a temporary file");
  fd = fileno(file);
  if (ftruncate(fd, 0) != 0 || pwrite(fd, data + 2, size - 2, 0) != (ssize_t)(size - 2) ||
      lseek(fd, 0, SEEK_SET) != 0)
    FAIL("unable to write the temporary file");

  a = new_context(data);
  b = new_context(data);
  c = new_context(data);
  if ((ret = tmpltr_process_fd(a, fd)) != TMPLTR_OK)
    FAIL("tmpltr_process_fd() gives %d (%s)", ret, tmpltr_last_error(a));
  tmpltr_foreach(a, collect, &by_file);

  /* pass 0 collects the templates, pass 1 ignores them */
  for (pass = 0; pass < 2; pass++)
  {
    for (line = (const char *)data + 2, end = (const char *)data + size; line < end; line = next)
    {
      size_t len;

      /* LF, CR and CR LF end a line, as in the file reader */
      for (len = 0; line + len < end && line[len] != '\n' && line[len] != '\r'; len++)
        ;
      next = line + len + 1;
      if (next < end && next[-1] == '\r' && next[0] == '\n')
        next++;
      ret = tmpltr_process_line(pass ? c : b, line, len);
      if (pass == 0 && (ret == TMPLTR_LINE_NEW || ret == TMPLTR_LINE_KNOWN))
        used++;
      else if (ret != TMPLTR_LINE_EMPTY && (pass == 0 || ret != TMPLTR_LINE_IGNORED))
        FAIL("pass %d gives %d for line [%.*s]", pass, ret, (int)len, line);
    }
    if (pass == 0)
    {
      by_line.ignore = c;
      tmpltr_foreach(b, collect, &by_line);
      if (by_line.lines != used)
        FAIL("templates count %lu lines, not %lu", (unsigned long)by_line.lines, (unsigned long)used);
      if (by_file.records != by_line.records || by_file.lines != by_line.lines ||
          by_file.hash != by_line.hash)
        FAIL("the file gives %lu templates, the lines give %lu, or they are different",
             (unsigned long)by_file.records, (unsigned long)by_line.records);
    }
  }

  tmpltr_free(a);
  tmpltr_free(b);
  tmpltr_free(c);
  return 0;
}
