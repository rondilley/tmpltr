/*****
 *
 * Description: File input for the library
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
 ****/


#ifndef IO_DOT_H
#define IO_DOT_H

#ifdef HAVE_CONFIG_H
#include <config.h>
#endif

#include "../include/sysdep.h"

#ifndef __SYSDEP_H__
#error something is messed up
#endif

#include "../include/common.h"
#include "context.h"

/* longest line, longer ones are split */
#define LINE_MAX_LEN 65536

/* buffered reader that understands LF, CR+LF and CR line endings */
typedef struct {
  int fd;
  int skip_lf;             /* last line ended in CR, ignore an LF that follows */
  int error;               /* errno if a read failed */
  uint64_t bytes;          /* total read so far */
  size_t pos;
  size_t len;
  char buf[65536];
} lineReader_t;

int openForRead(const struct tmpltr_s *ctx, const char *path);
void initLineReader(lineReader_t *reader, int fd);
char *readLine(char *line, size_t size, lineReader_t *reader);

#endif /* IO_DOT_H */
