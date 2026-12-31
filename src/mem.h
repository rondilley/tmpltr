/****
 *
 * Memory function header file
 *
 * Copyright (c) 2006-2025, Ron Dilley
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

#ifndef MEM_DOT_H
#define MEM_DOT_H

#define XMALLOC(c) xmalloc_(c, __FILE__, __LINE__)
#define XFREE(ptr)                   \
  do                                 \
  {                                  \
    xfree_(ptr, __FILE__, __LINE__); \
    (ptr) = NULL;                    \
  } while (0)
#define XFREE_ALL() xfree_all_(__FILE__, __LINE__)
#define XMEMSET(s, c, n) xmemset_(s, c, n, __FILE__, __LINE__)
#define XREALLOC(s, n) xrealloc_(s, n, __FILE__, __LINE__)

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

/****
 *
 * defines
 *
 ****/

#define MEM_D_STAT_DIRTY 0
#define MEM_D_STAT_CLEAN 1
#define MEM_D_STAT_DE 2

/****
 *
 * typedefs and structs
 *
 ****/

struct Mem_s
{
  void *buf_ptr;
  size_t buf_size;
  int status;
  struct Mem_s *prev;
  struct Mem_s *next;
};

/****
 *
 * function prototypes
 *
 ****/

void *xmalloc_(const size_t size, const char *filename, const int linenumber);
void *xrealloc_(void *ptr, size_t size, const char *filename,
                const int linenumber);
void *xmemset_(void *ptr, const char value, const size_t size,
               const char *filename, const int linenumber);

void xfree_(void *ptr, const char *filename, const int linenumber);
void xfree_all_(const char *filename, const int linenumber);

#endif /* end of UTIL_DOT_H */
