/****
 *
 * Memory functions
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

/****
 *
 * defines
 *
 ****/

/****
 *
 * includes
 *
 ****/

#include "mem.h"

#ifdef MEM_DEBUG
#include <pthread.h>
#endif

/****
 *
 * local variables
 *
 ****/

/****
 *
 * external global variables
 *
 ****/


/****
 *
 * global variables
 *
 ****/

#ifdef MEM_DEBUG
/* list of all live buffers, shared by all threads: hold mem_lock to use it */
PRIVATE struct Mem_s *head;
PRIVATE struct Mem_s *tail;
PRIVATE pthread_mutex_t mem_lock = PTHREAD_MUTEX_INITIALIZER;
#endif

/****
 *
 * functions
 *
 ****/

#ifdef MEM_DEBUG
/****
 *
 * Debug list functions. Each one takes and releases mem_lock, so do not
 * call them, or XFREE_ALL(), with the lock held.
 *
 ****/

/* add a buffer to the end of the list */
PRIVATE void debug_link(void *ptr, size_t size, int status, const char *filename, const int linenumber)
{
  struct Mem_s *d_result;

  d_result = malloc(sizeof(struct Mem_s));
  if (d_result == NULL)
  {
    fprintf(stderr, "out of memory (%zu at %s:%d)!\n", sizeof(struct Mem_s), filename, linenumber);
    XFREE_ALL();
    exit(EXIT_FAILURE);
  }
  bzero(d_result, sizeof(struct Mem_s));
  d_result->buf_ptr = ptr;
  d_result->buf_size = size;
  d_result->status = status;

  pthread_mutex_lock(&mem_lock);
  if (tail == NULL)
    head = d_result;
  else
  {
    tail->next = d_result;
    d_result->prev = tail;
  }
  tail = d_result;
  pthread_mutex_unlock(&mem_lock);
}

/* remove a buffer from the list, returns FALSE if it is not there */
PRIVATE int debug_unlink(const void *ptr, size_t *size)
{
  struct Mem_s *d_ptr;

  pthread_mutex_lock(&mem_lock);
  for (d_ptr = head; d_ptr != NULL && d_ptr->buf_ptr != ptr; d_ptr = d_ptr->next)
    ;
  if (d_ptr != NULL)
  {
    if (d_ptr->prev != NULL)
      d_ptr->prev->next = d_ptr->next;
    else
      head = d_ptr->next;
    if (d_ptr->next != NULL)
      d_ptr->next->prev = d_ptr->prev;
    else
      tail = d_ptr->prev;
  }
  pthread_mutex_unlock(&mem_lock);

  if (d_ptr == NULL)
    return FALSE;
  *size = d_ptr->buf_size;
  free(d_ptr);
  return TRUE;
}
#endif

/****
 *
 * Debug-aware memory allocation with tracking
 *
 * DESCRIPTION:
 *   Wrapper around malloc() that provides debug tracking, error handling,
 *   and optional memory leak detection. Maintains allocation records
 *   in debug builds for comprehensive memory management analysis.
 *
 * PARAMETERS:
 *   size - Number of bytes to allocate
 *   filename - Source file making allocation (for debugging)
 *   linenumber - Line number of allocation (for debugging)
 *
 * RETURNS:
 *   Pointer to allocated memory on success
 *   NULL if allocation fails (program may exit)
 *
 * SIDE EFFECTS:
 *   - Allocates memory using system malloc()
 *   - In debug builds, adds allocation to tracking list
 *   - May terminate program on allocation failure
 *   - Updates allocation statistics
 *
 * DEBUG FEATURES:
 *   - Tracks allocation location and size
 *   - Enables memory leak detection
 *   - Provides allocation statistics
 *
 ****/

void *xmalloc_(const size_t size, const char *filename __attribute__((unused)), const int linenumber __attribute__((unused)))
{
  void *result;

  /* allocate buf, it is always zeroed */
  result = calloc(1, size);
  if (result == NULL)
  {
#ifdef PINEAPPLE
    fprintf(stderr, "PINEAPPLE\n");
#endif
#ifdef MEM_DEBUG
    fprintf(stderr, "out of memory (%zu at %s:%d)!\n", size, filename,
            linenumber);
#endif
    return NULL;
  }

#ifdef SHOW_MEM_DEBUG
  fprintf(stderr, "%p malloc() called from %s:%d (%zu bytes)\n", result,
          filename, linenumber, size);
#endif

#ifdef MEM_DEBUG
  debug_link(result, size, MEM_D_STAT_CLEAN, filename, linenumber);
#endif

  return result;
}

/****
 *
 * set memory area
 *
 ****/

void *xmemset_(void *ptr, const char value, const size_t size,
               const char *filename __attribute__((unused)), const int linenumber __attribute__((unused)))
{
  void *result;

  if (ptr == NULL)
  {
#ifdef MEM_DEBUG
    fprintf(stderr, "memset() called with NULL ptr at %s:%d\n", filename,
            linenumber);
#endif
    return NULL;
  }

  if (value == 0)
  {
    bzero(ptr, size);
    result = ptr;
  }
  else
  {
    result = memset(ptr, value, size);
  }

#ifdef MEM_DEBUG
  fprintf(stderr, "%p memset %s:%d (%zu bytes)\n", result, filename, linenumber, size);
#endif

  return result;
}

/****
 *
 * Allocate memory. Checks the return value, aborts if no more memory is
 *available
 *
 ****/

void *xrealloc_(void *ptr, size_t size, const char *filename __attribute__((unused)), const int linenumber __attribute__((unused)))
{
  void *result;
#ifdef MEM_DEBUG
  int found = FALSE;
  size_t old_size = 0;

  /* unlink first: after realloc() another thread can get the old address */
  if (ptr != NULL && !(found = debug_unlink(ptr, &old_size)))
    fprintf(stderr, "realloc() called with %p ptr but not found in debug object list at %s:%d\n", ptr, filename, linenumber);
#endif

  if (ptr == NULL)
    result = malloc(size);
  else
    result = realloc(ptr, size);

#ifdef MEM_DEBUG
  fprintf(stderr, "%p realloc %s:%d (%zu bytes)\n", result, filename, linenumber, size);
#endif

  if (result == NULL)
  {
#ifdef MEM_DEBUG
    fprintf(stderr, "out of memory (%zu at %s:%d)!\n", size, filename, linenumber);
    /* the old buffer is still valid */
    if (found)
      debug_link(ptr, old_size, MEM_D_STAT_DIRTY, filename, linenumber);
#endif
    return NULL;
  }

#ifdef SHOW_MEM_DEBUG
  fprintf(stderr, "%p realloc() called from %s:%d (%zu bytes)\n", result, filename, linenumber, size);
#endif

#ifdef MEM_DEBUG
  debug_link(result, size, MEM_D_STAT_DIRTY, filename, linenumber);
#endif

  return result;
}

/****
 *
 * Free memory. Merely a wrapper for the case that we want to keep track of
 *allocations.
 *
 ****/

void xfree_(void *ptr, const char *filename __attribute__((unused)), const int linenumber __attribute__((unused)))
{
#ifdef MEM_DEBUG
  size_t size = 0;
#endif

  if (ptr == NULL)
  {
#ifdef MEM_DEBUG
    fprintf(stderr, "free() called with NULL ptr at %s:%d\n", filename,
            linenumber);
#endif
    return;
  }

#ifdef MEM_DEBUG
  if (!debug_unlink(ptr, &size))
    fprintf(stderr, "free() called with %p ptr but not found in debug object list at %s:%d\n", ptr, filename, linenumber);
#endif

#ifdef SHOW_MEM_DEBUG
#ifdef MEM_DEBUG
  fprintf(stderr, "%p free() called from %s:%d (%zu bytes)\n", ptr, filename, linenumber, size);
#else
  fprintf(stderr, "%p free() called from %s:%d\n", ptr, filename, linenumber);
#endif
#endif

  free(ptr);
}

/****
 *
 * free all known buffers
 *
 ****/

#ifdef MEM_DEBUG
void xfree_all_(const char *filename __attribute__((unused)), const int linenumber __attribute__((unused)))
{
  struct Mem_s *d_ptr;

#ifdef SHOW_MEM_DEBUG
  fprintf(stderr, "xfree_all() called from %s:%d\n", filename, linenumber);
#endif

  /* pop all buffers off the list */
  pthread_mutex_lock(&mem_lock);
  while ((d_ptr = head) != NULL)
  {
    head = d_ptr->next;
    if (d_ptr->buf_ptr != NULL)
    {
#ifdef SHOW_MEM_DEBUG
      fprintf(stderr, "%p free %s:%d (%zu bytes)\n", d_ptr->buf_ptr, filename, linenumber, d_ptr->buf_size);
#endif
      free(d_ptr->buf_ptr);
      d_ptr->buf_ptr = NULL;
    }
    free(d_ptr);
  }
  tail = NULL;
  pthread_mutex_unlock(&mem_lock);

  return;
}
#endif
