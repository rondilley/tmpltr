/*
 * Random IPv6 addresses in all usual forms and in different positions. The
 * parser must give each one as one %I field with the full address.
 *
 * usage: check_address [seed]
 */
#include <arpa/inet.h>
#include <ctype.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "libtmpltr.h"

#define ADDRESSES 60000

static uint64_t state;

/* splitmix64, the same on all systems */
static unsigned int number(unsigned int limit)
{
  uint64_t z = (state += 0x9e3779b97f4a7c15ULL);

  z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
  z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
  return (unsigned int)((z ^ (z >> 31)) % limit);
}

static void make_address(char *text, size_t size)
{
  static const unsigned int limits[] = {1, 1, 1, 16, 256, 65536};
  unsigned int group[8], i;
  struct in6_addr address;
  char *s;

  for (i = 0; i < 8; i++)
  {
    group[i] = number(limits[number(6)]);
    address.s6_addr[i * 2] = (uint8_t)(group[i] >> 8);
    address.s6_addr[i * 2 + 1] = (uint8_t)group[i];
  }
  switch (number(5))
  {
  case 0:
    snprintf(text, size, "%04x:%04x:%04x:%04x:%04x:%04x:%04x:%04x", group[0], group[1], group[2],
             group[3], group[4], group[5], group[6], group[7]);
    break;
  case 1:
    snprintf(text, size, "%x:%x:%x:%x:%x:%x:%x:%x", group[0], group[1], group[2], group[3],
             group[4], group[5], group[6], group[7]);
    break;
  case 2:
    snprintf(text, size, "%x:%x:%x:%x:%x:%x:%u.%u.%u.%u", group[0], group[1], group[2], group[3],
             group[4], group[5], group[6] >> 8, group[6] & 255, group[7] >> 8, group[7] & 255);
    break;
  default:
    inet_ntop(AF_INET6, &address, text, (socklen_t)size);
    if (number(3) == 0)
      for (s = text; *s; s++)
        *s = (char)toupper((unsigned char)*s);
  }
}

/* these forms are not addresses for the parser, on purpose */
static int not_supported(const char *text, const char *after)
{
  size_t len = strlen(text);

  if (len < 2 || strcmp(text + len - 2, "::") != 0)
    return 0;
  /* "::" and "b::", but not "fe80::" */
  return after[0] == ':' || strchr(text, ':') == text ||
         (strchr(text, ':') == text + len - 2 && len < 6);
}

int main(int argc, char *argv[])
{
  static const char *const around[][2] = {{"x ", " y"}, {"x [", "]:1 y"}, {"", ", y"}, {"x ", ". y"},
                                          {"x ", ": y"}, {"x src=", " y"}, {"x ", ""}};
  tmpltr_t *ctx = tmpltr_new();
  char address[64], line[128];
  const char *field;
  char type;
  int i, j, k, fields, found, tested = 0, failed = 0;

  state = argc > 1 ? strtoull(argv[1], NULL, 10) : 9;
  printf("seed %llu\n", (unsigned long long)state);
  if (ctx == NULL)
    return EXIT_FAILURE;
  for (i = 0; i < ADDRESSES; i++)
  {
    make_address(address, sizeof(address));
    for (j = 0; j < (int)(sizeof(around) / sizeof(around[0])); j++)
    {
      if (not_supported(address, around[j][1]))
        continue;
      tested++;
      snprintf(line, sizeof(line), "%s%s%s", around[j][0], address, around[j][1]);
      fields = tmpltr_parse_line(ctx, line, strlen(line));
      for (k = found = 0; k < fields; k++)
      {
        field = tmpltr_parsed_field(ctx, (unsigned int)k, &type);
        found += type == 'I' && strcmp(field, address) == 0;
      }
      if (found != 1 && ++failed <= 10)
        printf("FAIL: [%s] gives [%s]\n", line, tmpltr_parsed_template(ctx));
    }
  }
  tmpltr_free(ctx);
  printf("%d lines, %d failed\n", tested, failed);
  return failed || tested < ADDRESSES ? EXIT_FAILURE : EXIT_SUCCESS;
}
