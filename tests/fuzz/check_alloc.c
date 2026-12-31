/*
 * All allocations fail from a given one on. The library must report that, and
 * must not crash or lose memory. The linker replaces the functions, with
 * -Wl,--wrap=malloc,--wrap=calloc,--wrap=realloc
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "libtmpltr.h"

#define LINES 3000

void *__real_malloc(size_t size);
void *__real_calloc(size_t count, size_t size);
void *__real_realloc(void *old, size_t size);
void *__wrap_malloc(size_t size);
void *__wrap_calloc(size_t count, size_t size);
void *__wrap_realloc(void *old, size_t size);

static long calls, fail_at;
static char line[LINES][120];
static FILE *file; /* one line that is longer than the buffer of the reader */

void *__wrap_malloc(size_t size)
{
  return calls++ >= fail_at ? NULL : __real_malloc(size);
}

void *__wrap_calloc(size_t count, size_t size)
{
  return calls++ >= fail_at ? NULL : __real_calloc(count, size);
}

void *__wrap_realloc(void *old, size_t size)
{
  return calls++ >= fail_at ? NULL : __real_realloc(old, size);
}

static int read_all(const tmpltr_template_t *record, void *user)
{
  size_t *total = user;

  *total += strlen(record->pattern) + strlen(record->sample);
  if (record->clustered != NULL)
    *total += strlen(record->clustered);
  return 0;
}

/* returns TRUE if a function reported an error */
static int use_library(void)
{
  tmpltr_t *ctx = tmpltr_new();
  size_t total = 0;
  int i, error = 0;

  if (ctx == NULL)
    return 1;
  tmpltr_set_cluster(ctx, 1);
  tmpltr_set_cluster_depth(ctx, 60);
  error |= tmpltr_ignore_template(ctx, "%s") < 0;
  for (i = 0; i < LINES * 2; i++)
    error |= tmpltr_process_line(ctx, line[i % LINES], strlen(line[i % LINES])) < 0;
  lseek(fileno(file), 0, SEEK_SET);
  error |= tmpltr_process_fd(ctx, fileno(file)) < 0;
  error |= tmpltr_foreach(ctx, read_all, &total) < 0;
  error |= tmpltr_match_line(ctx, "a b c") < 0;
  error |= tmpltr_match_template(ctx, "%s") < 0;
  error |= tmpltr_process_line(ctx, line[1], strlen(line[1])) < 0;
  tmpltr_free(ctx);
  return error;
}

int main(void)
{
  int i, bit, pos, runs = 0, error;

  for (i = 0; i < LINES; i++)
    for (pos = bit = 0; bit < 12; bit++)
      pos += snprintf(line[i] + pos, sizeof(line[i]) - (size_t)pos, "w%d%c", i % 97,
                      (i >> bit) & 1 ? '=' : ',');

  fail_at = 1000000;
  if ((file = tmpfile()) == NULL)
    return EXIT_FAILURE;
  for (i = 0; i < 300000; i++)
    fputc(i % 7 ? 'g' : ' ', file);
  fflush(file);

  for (fail_at = 0;; fail_at += fail_at < 200 ? 1 : 97)
  {
    calls = 0;
    error = use_library();
    runs++;
    if (calls <= fail_at)
      break;
    if (!error)
    {
      printf("FAIL: no error when allocation %ld fails\n", fail_at);
      return EXIT_FAILURE;
    }
  }
  if (error)
  {
    printf("FAIL: error without a failed allocation\n");
    return EXIT_FAILURE;
  }
  printf("%d runs\n", runs);
  return EXIT_SUCCESS;
}
