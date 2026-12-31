/*
 * Fuzz test of the parser, with one line for each run.
 *
 * - The template and the fields together have all letters, digits and non-ASCII
 *   bytes of the line.
 * - Each %I field is an IPv6 address for the operating system.
 *
 * The first byte of the input is the options, the rest is the line.
 */
#include <arpa/inet.h>
#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "libtmpltr.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

static int is_text(unsigned char c)
{
  return isalnum(c) || c > 127;
}

static size_t count_text(const char *s, size_t len)
{
  size_t i, count = 0;

  for (i = 0; i < len; i++)
    count += is_text((unsigned char)s[i]);
  return count;
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
  static tmpltr_t *ctx;
  struct in6_addr address;
  const char *line, *end, *template, *field;
  size_t len, want, got;
  int i, fields;
  char type;

  if (size < 2 || (ctx == NULL && (ctx = tmpltr_new()) == NULL))
    return 0;
  tmpltr_set_greedy(ctx, data[0] & 1);
  line = (const char *)data + 1;
  len = size - 1;
  if ((end = memchr(line, '\n', len)) != NULL)
    len = (size_t)(end - line);

  if ((fields = tmpltr_parse_line(ctx, line, len)) < 0)
    return 0;

  want = count_text(line, len);
  if ((template = tmpltr_parsed_template(ctx)) == NULL)
    template = "";
  got = count_text(template, strlen(template));
  for (i = 0; i < fields; i++)
  {
    if ((field = tmpltr_parsed_field(ctx, (unsigned int)i, &type)) == NULL)
    {
      fprintf(stderr, "FAIL: field %d of %d is missing\n", i, fields);
      abort();
    }
    got += count_text(field, strlen(field));
    if (type == 'I' && inet_pton(AF_INET6, field, &address) != 1)
    {
      fprintf(stderr, "FAIL: [%s] is not an IPv6 address\n", field);
      abort();
    }
  }
  /* each field has one letter in the template */
  if (got != want + (size_t)fields)
  {
    fprintf(stderr, "FAIL: the line has %zu bytes of text, template [%s] and fields have %zu\n",
            want, template, got - (size_t)fields);
    abort();
  }
  return 0;
}
