/*****
 *
 * Description: Windows functions for libtmpltr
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

/* The other files include common.h, and its FAILED is also a macro of Windows.
   Thus only this file includes windows.h. */
#include <errno.h>
#include <stdlib.h>
#include <windows.h>
#include <bcrypt.h>

#include "../include/win32.h"

/****
 *
 * open() with O_RDONLY and O_NOFOLLOW, the path is UTF-8
 *
 * Other programs can write, rename and delete the file while it is open,
 * because log files are frequently in use.
 *
 ****/

static HANDLE openHandle(const wchar_t *path, DWORD flags)
{
  return CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
                     OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN | flags, NULL);
}

static int openError(DWORD error)
{
  switch (error)
  {
  case ERROR_FILE_NOT_FOUND:
  case ERROR_PATH_NOT_FOUND:
  case ERROR_INVALID_NAME:
  case ERROR_BAD_NETPATH:
  case ERROR_BAD_NET_NAME:
    return ENOENT;
  case ERROR_ACCESS_DENIED:
  case ERROR_SHARING_VIOLATION:
  case ERROR_LOCK_VIOLATION:
    return EACCES;
  case ERROR_TOO_MANY_OPEN_FILES:
    return EMFILE;
  default:
    return EIO;
  }
}

int win32Open(const char *path)
{
  FILE_ATTRIBUTE_TAG_INFO info;
  HANDLE file;
  wchar_t *wide;
  int size, fd;

  if ((size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, NULL, 0)) == 0)
  {
    errno = EINVAL;
    return -1;
  }
  if ((wide = (wchar_t *)malloc((size_t)size * sizeof(wchar_t))) == NULL)
  {
    errno = ENOMEM;
    return -1;
  }
  MultiByteToWideChar(CP_UTF8, 0, path, -1, wide, size);

  /* this opens a link itself and not its target, so it is safe to examine */
  file = openHandle(wide, FILE_FLAG_OPEN_REPARSE_POINT);
  if (file != INVALID_HANDLE_VALUE &&
      GetFileInformationByHandleEx(file, FileAttributeTagInfo, &info, sizeof(info)) &&
      (info.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT))
  {
    CloseHandle(file);
    if (IsReparseTagNameSurrogate(info.ReparseTag))
    {
      free(wide);
      errno = ELOOP;
      return -1;
    }
    /* not a link, for example a file in OneDrive */
    file = openHandle(wide, 0);
  }

  if (file == INVALID_HANDLE_VALUE)
  {
    DWORD error = GetLastError();

    free(wide);
    errno = openError(error);
    return -1;
  }
  free(wide);

  if ((fd = _open_osfhandle((intptr_t)file, _O_RDONLY | _O_BINARY)) == -1)
    CloseHandle(file);
  return fd;
}

/****
 *
 * getentropy() for Windows, returns 0 if there is no random data
 *
 ****/

int win32Random(void *buf, size_t size)
{
  return BCryptGenRandom(NULL, (PUCHAR)buf, (ULONG)size, BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0;
}
