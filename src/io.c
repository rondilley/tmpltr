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


#include "io.h"

/****
 *
 * open a file for read, refuse symbolic links
 *
 ****/

int openForRead(const struct tmpltr_s *ctx, const char *path)
{
  int fd = open(path, O_RDONLY | O_NOFOLLOW);

  /* FreeBSD reports a refused symbolic link as EMLINK */
  if (fd == -1 && (errno == ELOOP || errno == EMLINK))
    tmpltrLog(ctx, TMPLTR_LOG_ERROR, "Symbolic link detected, access denied: %s", path);

  return fd;
}

/****
 *
 * prepare to read lines from a newly opened file
 *
 ****/

void initLineReader(lineReader_t *reader, int fd)
{
  reader->fd = fd;
  reader->error = 0;
  reader->bytes = 0;
  reader->skip_lf = FALSE;
  reader->pos = 0;
  reader->len = 0;
}

/****
 *
 * read a line ending in LF (unix), CR+LF (windows) or CR (classic mac)
 *
 * Works like fgets() except that every line ending is returned as a single LF.
 * A final line without a line ending also gets an LF, the parser needs one to
 * recognize the last field.
 * A CR ends the line immediately instead of waiting to see if an LF follows,
 * so lines arriving over a pipe are not delayed.
 *
 ****/

char *readLine(char *line, size_t size, lineReader_t *reader)
{
  size_t len = 0;
  ssize_t ret;
  char c;

  if (size < 2)
    return NULL;

  while (len < size - 1)
  {
    if (reader->pos >= reader->len)
    {
      do
      {
        ret = read(reader->fd, reader->buf, sizeof(reader->buf));
      } while (ret < 0 && errno == EINTR);

      if (ret <= 0)
      {
        if (ret < 0)
          reader->error = errno;
        if (len > 0)
          line[len++] = '\n';
        break;
      }
      reader->pos = 0;
      reader->len = (size_t)ret;
      reader->bytes += (uint64_t)ret;
    }

    c = reader->buf[reader->pos++];

    if (reader->skip_lf)
    {
      reader->skip_lf = FALSE;
      if (c == '\n')
        continue;
    }

    if (c == '\r' || c == '\n')
    {
      reader->skip_lf = (c == '\r');
      line[len++] = '\n';
      break;
    }

    line[len++] = c;
  }

  if (len == 0)
    return NULL;

  line[len] = '\0';
  return line;
}
