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
#include "mem.h"

/****
 *
 * open a file for read, refuse symbolic links
 *
 ****/

int openForRead(const struct tmpltr_s *ctx, const char *path)
{
#ifdef _WIN32
  int fd = win32Open(path);
#else
  int fd = open(path, O_RDONLY | O_NOFOLLOW);
#endif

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

void initLineReader(lineReader_t *reader, int fd, size_t maxLen)
{
  reader->max_len = maxLen;
  reader->fd = fd;
  reader->error = 0;
  reader->bytes = 0;
  reader->skip_lf = FALSE;
  reader->pos = 0;
  reader->len = 0;
  reader->next_lf = 0;
  reader->next_cr = 0;
  reader->line = NULL;
  reader->line_len = 0;
  reader->line_size = 0;
  reader->out_of_memory = FALSE;
}

/****
 *
 * free the memory of a reader, the file stays open
 *
 ****/

void freeLineReader(lineReader_t *reader)
{
  if (reader->line != NULL)
    XFREE(reader->line);
  reader->line = NULL;
  reader->line_size = 0;
}

/****
 *
 * make sure that the line buffer has a minimum size, len bytes are in use
 *
 ****/

PRIVATE int growLine(lineReader_t *reader, size_t len, size_t size)
{
  size_t newSize = reader->line_size ? reader->line_size : LINE_FIRST_SIZE;
  char *line;

  while (newSize < size)
    newSize *= 2;
  if ((line = (char *)XMALLOC(newSize)) == NULL)
    return FALSE;
  if (reader->line != NULL)
  {
    memcpy(line, reader->line, len);
    XFREE(reader->line);
  }
  reader->line = line;
  reader->line_size = newSize;
  return TRUE;
}

/****
 *
 * find a character in the part of the buffer that is not used yet
 *
 ****/

PRIVATE size_t findChar(const lineReader_t *reader, char c)
{
  const char *found = memchr(reader->buf + reader->pos, c, reader->len - reader->pos);

  return found ? (size_t)(found - reader->buf) : reader->len;
}

/****
 *
 * replace each NUL with NUL_REPLACEMENT
 *
 * A NUL ends a string, so without this the text after it is not examined and
 * somebody can use it to hide text.
 *
 ****/

void replaceNuls(char *buf, size_t len)
{
  char *end = buf + len;

  while (buf < end && (buf = memchr(buf, '\0', (size_t)(end - buf))) != NULL)
    while (buf < end && *buf == '\0')
      *buf++ = NUL_REPLACEMENT;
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
 * The line stays in the reader until the next call. NULL is the end of the file,
 * or a problem: see error and out_of_memory.
 *
 ****/

char *readLine(lineReader_t *reader)
{
  size_t len = 0, end, count;
  ssize_t ret;

  for (;;)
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
          reader->line[len++] = '\n';
        break;
      }
      reader->pos = 0;
      reader->len = (size_t)ret;
      reader->bytes += (uint64_t)ret;
      replaceNuls(reader->buf, reader->len);
      reader->next_lf = findChar(reader, '\n');
      reader->next_cr = findChar(reader, '\r');
    }

    if (reader->skip_lf)
    {
      reader->skip_lf = FALSE;
      if (reader->buf[reader->pos] == '\n')
      {
        reader->pos++;
        continue;
      }
    }

    /* search again only after a line ending was used, so that each character
       is examined one time for each of the two */
    if (reader->next_lf < reader->pos)
      reader->next_lf = findChar(reader, '\n');
    if (reader->next_cr < reader->pos)
      reader->next_cr = findChar(reader, '\r');
    end = reader->next_lf < reader->next_cr ? reader->next_lf : reader->next_cr;

    count = end - reader->pos;
    if (count > reader->max_len - len)
      count = reader->max_len - len;
    /* the line ending and a NUL come after it */
    if (len + count + 2 > reader->line_size && !growLine(reader, len, len + count + 2))
    {
      reader->out_of_memory = TRUE;
      return NULL;
    }
    memcpy(reader->line + len, reader->buf + reader->pos, count);
    len += count;
    reader->pos += count;

    if (reader->pos < reader->len)
    {
      /* a line ending, or more text than the limit */
      if (reader->pos == end)
      {
        reader->skip_lf = (reader->buf[reader->pos++] == '\r');
        reader->line[len++] = '\n';
      }
      break;
    }
  }

  if (len == 0)
    return NULL;

  reader->line[len] = '\0';
  reader->line_len = len;
  return reader->line;
}
