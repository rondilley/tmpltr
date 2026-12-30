/*****
 *
 * Description: Utility Function Headers
 * 
 * Copyright (c) 2008-2025, Ron Dilley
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

#ifndef UTIL_DOT_H
#define UTIL_DOT_H

#define SYSLOG_MAX 1024

#define DEV_NULL "/dev/null"

/****
 *
 * includes
 *
 ****/

#ifdef HAVE_CONFIG_H
#include <config.h>
#endif

#include "../include/sysdep.h"

#ifndef __SYSDEP_H__
#error something is messed up
#endif

#include "../include/common.h"
#include "mem.h"

/****
 *
 * typedefs & structs
 *
 ****/

/* buffered reader that understands LF, CR+LF and CR line endings */
typedef struct {
  int fd;
  int skip_lf;             /* last line ended in CR, ignore an LF that follows */
  size_t pos;
  size_t len;
  char buf[65536];
} lineReader_t;

/****
 *
 * function prototypes
 *
 ****/

int display(int level, const char *format, ...);
int open_devnull(int fd);
int is_dir_safe(const char *dir);
int create_pid_file(const char *filename);
void sanitize_environment(void);
void initLineReader(lineReader_t *reader, FILE *inFile);
char *readLine(char *line, size_t size, lineReader_t *reader);

#endif /* end of UTIL_DOT_H */
