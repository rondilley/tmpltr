/*****
 *
 * Description: POSIX names that Windows does not have, for libtmpltr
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

#ifndef WIN32_DOT_H
#define WIN32_DOT_H

/* This file is for native Windows builds with Visual Studio or MinGW-w64.
   Cygwin and MSYS2 programs have the POSIX functions and do not use it. */

#include <fcntl.h>
#include <io.h>
#include <process.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <sys/types.h>

typedef int uid_t;
typedef int gid_t;

#define bzero(ptr, size) memset((ptr), 0, (size))

#ifdef _MSC_VER
typedef intptr_t ssize_t;
typedef int pid_t;

/* the attributes in the source only help the compiler, except for this one:
   the parser is much slower if scanBytes() is not a part of its caller */
# define __attribute__(list)
# define inline __forceinline

# define open _open
# define read _read
# define close _close
# define getpid _getpid
#endif

/* src/win32.c */
int win32Open(const char *path);
int win32Random(void *buf, size_t size);

#endif /* WIN32_DOT_H */
