/*****
 *
 * Description: Makes sure that the parser reads each byte only one time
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

#define MAX_LINE 70000

/* how many times the parser read each byte */
static unsigned int reads[MAX_LINE + 2];
static int last_read = -1;
static int failures;

static unsigned char count_read(const char *line, int pos)
{
  if (pos != last_read + 1)
  {
    fprintf(stderr, "FAIL: read of byte %d after byte %d\n", pos, last_read);
    failures++;
  }
  last_read = pos;
  reads[pos]++;
  return (unsigned char)line[pos];
}

#define PARSER_READ(line, pos) count_read(line, pos)
#include "parser.c"
#include "../include/libtmpltr.h"

/* parse and make sure that all bytes were read one time. A line that is too
   long for the parser is not read to its end. */
static const char *parse(tmpltr_t *ctx, const char *line, size_t len, int complete)
{
  size_t i;

  memset(reads, 0, sizeof(reads));
  last_read = -1;
  if (tmpltr_parse_line(ctx, line, len) < 0)
    failures++;

  /* the line with the line ending of the library, and the NUL after it */
  for (i = 0; i <= ctx->line_len; i++)
    if (reads[i] > 1 || (complete && reads[i] != 1))
    {
      fprintf(stderr, "FAIL: byte %lu of %lu was read %u times\n", (unsigned long)i, (unsigned long)len,
              reads[i]);
      failures++;
      break;
    }
  return tmpltr_parsed_template(ctx);
}

/* a field is an integer if it has only digits. Text in quotes is a string. */
static void check_integers(const tmpltr_t *ctx, const char *line)
{
  const char *field;
  size_t len, digits;
  unsigned int i;
  char type;

  if (strchr(line, '"') != NULL)
    return;
  for (i = 0; (field = tmpltr_parsed_field(ctx, i, &type)) != NULL; i++)
  {
    len = strlen(field);
    digits = strspn(field, "0123456789");
    /* "55." and "55:" are an integer and a separator */
    if (type == 'd' ? digits != len
                    : digits > 0 && (digits == len || (digits + 1 == len && strchr(".:-", field[digits]))))
    {
      fprintf(stderr, "FAIL: [%s] in [%s] has the type %c\n", field, line, type);
      failures++;
    }
  }
}

/* dates that stop in all places, the bytes before that are not read again */
static const struct
{
  const char *line;
  const char *pattern;
} known[] = {
  {"Jan  1 00:00:00 x", "%D %c"},
  {"Dec 31 23:59:59 x", "%D %c"},
  {"Jax 1", "%s %d"},
  {"Janx 1", "%s %d"},
  {"Feb", "%s"},
  {"Jan x", "%s %c"},
  {"Jan  x", "%s  %c"},
  {"Jan  1x", "%s  %s"},
  {"Jan 12.13.14.15 x", "%s %i %c"},
  {"Jan 256.1 x", "%s %f %c"},
  {"Jan 1 00:00:00 x", "%s %d %s %c"},
  {"Jan  1 x", "%s  %d %c"},
  {"Jan 12 1.2.3.4", "%s %d %i"},
  {"Jan 12 12.2.3.4", "%s %d %i"},
  {"Jan 12 12:x", "%s %d %s"},
  {"Jan 12 12:34:56:78:9a:bc", "%D:%s"},
  {"Jan 12 12:34:5a:78:9a:bc x", "%s %d %m %c"},
  {"Jan 12 12:34 x", "%s %d %s %c"},
  {"2020-12-14 00:14:59.912 x", "%t %c"},
  {"2020-12-14 00:14:59 x", "%t %c"},
  {"2020-12-14 00:14:599 x", "%s %c"},
  {"2020-12-14 user logged in", "%s %s %s %s"},
  {"2020-12-14 10.0.0.1 logged in", "%s %i %s %s"},
  {"2020-12-14 12:34:5a:78:9a:bc x", "%s %m %c"},
  {"2020-12x14 00:14:59 x", "%s %s %c"},
  {"\"2020-12-14 user\" x", "\"%s\" %c"},
  {"255.255.255.255 256.1.1.1 1.1.1.256", "%i %s %s"},
  {"00:1b:44:11:3a:b7 00:1B:44:11:3a:b7", "%m %s:%s"},
  {"2001:0db8:0000:0000:0202:b3ff:fe1e:8329 x", "%I %c"},
  {"SGVsbG8gV29ybGQhIQ== x", "%b %c"},
  {"fe80:0000:0000:0000:0202:b3ff:fe1e:8329 x", "%I %c"},
  {"FE80::1 from fe80::202:b3ff:fe1e:8329%eth0", "%I %s %I%s"},
  {"from fe80::1: error", "%s %I: %s"},
  {"from 2001:db8:0:0:1:2:3:4: error", "%s %I: %s"},
  {"net fe80::/10 and [2001:db8::1]:443", "%s %I%s %s [%I]:%d"},
  {"a:: fe80:::1 fe80:1 fe80::12345", "%x:: %x:::%d %x:%d %x::%d"},
  {"dead: x", "%x: %c"},
  {"Dead: x", "%x: %c"},
  {"Feb8::1 x", "%I %c"},
  {"Febx::1 x", "%x::%d %c"},
  {"face::draw x", "%x::%s %c"},
  {"::1", "%I"},
  {"from ::1 port 22", "%s %I %s %d"},
  {"from ::1: x [::1]:22 (::1) src=::1 ::1.", "%s %I: %c [%I]:%d (%I) %s=%I %I."},
  {"64:ff9b::1", "%I"},
  {"to 64:ff9b::1: x 64:ff9b::/96 ::/0", "%s %I: %c %I%s %I%s"},
  {"64:ff9b::192.0.2.33 ::ffff:10.0.0.1, 2001:db8::10.0.0.1. ::1.2", "%I %I, %I. ::%f"},
  {"1:2:3:4:5:6:7:8 1:2:3:4:5:6:1.2.3.4 1::8 1:a:22::333:4 x", "%I %I %I %I %c"},
  {"64::1 641::1 6:f::1 aB:Cd::1 x", "%I %I %I %I %c"},
  {"std::add x::1 ::xyz :: :80 :::80 add::foo", "%s::%s %c::%d ::%s :: :%d :::%d %x::%s"},
  {"12:34:56 1:2:3 12:34 x 1:2", "%s %d:%d:%d %s %c %d:%d"},
  {"1::2::3 x", "%d::%d::%d %c"},
  {"1G:4::f35:47 en::d x", "%s:%x:%d %s %c"},
  {"Jan 12 12:34::1 x", "%s %d %I %c"},
  {"x f1:dc:d2:74:d8:e4:5:0 y", "%c %I %c"},
  {"x 11:22:33:44:55:66:10.0.0.1 y", "%c %I %c"},
  {"x 11:22:33:44:55:66: y 11:22:33:44:55:66:7 y", "%c %m: %c %m:%d %c"},
  {"x 11:22:33:44:55:66:77:88:99 y", "%c %m:%s %c"},
  {"::12345 x", "::%d %c"},
  {"3T00::31:48", "%s:%d"},
  {"9999 a999 a999 a999 a999 a999 a999 a999", "%d %s %s %s %s %s %s %s"},
  {"login ok \320\277\321\200\320\270 x", "%s %s %s %c"},
  {"\303\251 caf\303\251 1\303\251 1000.5\302\265s", "%s %s %s %s"},
  {"AAAAAAAAAAAAAAAA\303\251 x", "%s %c"},
  /* integers, also with a separator that can start a MAC address, an IPv6
     address, a date or a fraction */
  {"v 55 1234 12345 -55 x", "%c %d %d %d -%d %c"},
  {"v 1234567890123456 12345678901234567890", "%c %d %d"},
  {"v 1234567890123456= x", "%c %d= %c"},
  {"v 55, 55; 55=1234=12345= [1234] (55)", "%c %d, %d; %d=%d=%d= [%d] (%d)"},
  {"v 5: 55: 123: 1234: 12345: x", "%c %d: %d: %d: %d: %d: %c"},
  {"v 55- 123- 1234- 12345- a long text x", "%c %d- %d- %d- %d- %x %s %s %c"},
  {"v 5. 55. 256. 1234. x", "%c %d. %d. %d. %d. %c"},
  {"exit 55.", "%s %d."},
  {"exit 1234.", "%s %d."},
  {"exit 55:", "%s %d:"},
  {"exit 1234:", "%s %d:"},
  {"Jan 12: x", "%s %d: %c"},
  {"Jan 12 12: x", "%s %d %d: %c"},
  {"2020-12-14 12: x", "%s %d: %c"},
  {"v 1.5 1234.5 x", "%c %f %f %c"},
  /* these only start with an integer */
  {"v 55:x 1234:x 55a 1234a 12345a 12345/6 55+ x", "%c %s %s %s %s %s %s %s %c"},
  {"v 1a2: 1fe80: 12345a- x", "%c %s: %s: %s- %c"},
  {"v 55..77 1.2.3 12:34 1234:5678 55\303\251 x", "%c %s %s %s %s %s %c"},
  {"v 123456789012a 12345678901234567a 12345678901234567890abcd x", "%c %s %s %b %c"},
  {"a 12345678901234== 1234567890123456789+ x", "%x %b %b %c"},
};

int main(void)
{
  static const char *const parts[] = {
    "Jan", "Feb ", "May  ", " ", "1", "12", " 00:14:59", ":", "-", ".", "2020-12-14", "2020-", "=",
    "\"", "aa:", "aB", "10.0.0.1", "fe80:", "*", "/", "+", "@", "\\", "%", "x", "\t", "\r", "\303\251", "::", "fe80::1", "dead", "64:ff9b", "::1",
    "SGVsbG8gV29ybGQh", ",", "0", "999", "1234", "55:", "1234567890123456"
  };
  static char line[MAX_LINE];
  tmpltr_t *ctx = tmpltr_new();
  const char *pattern;
  unsigned int seed = 1;
  size_t len, i, count;

  if (ctx == NULL)
    return EXIT_FAILURE;

  for (i = 0; i < sizeof(known) / sizeof(known[0]); i++)
  {
    pattern = parse(ctx, known[i].line, strlen(known[i].line), 1);
    if (pattern == NULL || strcmp(pattern, known[i].pattern) != 0)
    {
      fprintf(stderr, "FAIL: [%s] gives [%s], not [%s]\n", known[i].line, pattern ? pattern : "",
              known[i].pattern);
      failures++;
    }
  }

  /* lines from random parts, always the same ones */
  for (count = 0; count < 200000; count++)
  {
    len = 0;
    seed = seed * 1103515245u + 12345u;
    for (i = 1 + (seed >> 16) % 12; i > 0; i--)
    {
      const char *part;

      seed = seed * 1103515245u + 12345u;
      part = parts[(seed >> 16) % (sizeof(parts) / sizeof(parts[0]))];
      memcpy(line + len, part, strlen(part));
      len += strlen(part);
    }
    line[len] = '\0';
    tmpltr_set_greedy(ctx, (int)(count & 1));
    parse(ctx, line, len, 1);
    check_integers(ctx, line);
  }

  /* longer than all limits of the parser */
  memset(line, 'A', sizeof(line));
  parse(ctx, line, sizeof(line) - 2, 0);
  for (i = 0; i < sizeof(line); i += 2)
    line[i] = ' ';
  parse(ctx, line, sizeof(line) - 2, 0);

  tmpltr_free(ctx);
  if (failures > 0)
    fprintf(stderr, "%d failures\n", failures);
  return failures > 0 ? EXIT_FAILURE : EXIT_SUCCESS;
}
