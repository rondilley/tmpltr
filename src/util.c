/*****
 *
 * Description: Utility Functions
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

/****
 *
 * defines
 *
 ****/

/* turn on priority names */
#define SYSLOG_NAMES

/****
 *
 * includes
 *
 ****/

#include "util.h"

/****
 *
 * local function prototypes
 *
 ****/

static int safe_open(const char *filename);
static void cleanup_pid_file(const char *filename);

/****
 *
 * local variables
 *
 ****/

PRIVATE const char *restricted_environ[] = {
    "IFS= \t\n",
    "PATH=/bin:/usr/bin",
    0};
PRIVATE const char *preserve_environ[] = {
    "TZ",
    0};

#ifdef SOLARIS

#define INTERNAL_NOPRI 0x10 /* the "no priority" priority */
                            /* mark "facility" */
#define INTERNAL_MARK LOG_MAKEPRI(LOG_NFACILITIES, 0)
typedef struct _code
{
  char *c_name;
  int c_val;
} CODE;

CODE prioritynames[] =
    {
        {"alert", LOG_ALERT},
        {"crit", LOG_CRIT},
        {"debug", LOG_DEBUG},
        {"emerg", LOG_EMERG},
        {"err", LOG_ERR},
        {"error", LOG_ERR}, /* DEPRECATED */
        {"info", LOG_INFO},
        {"none", INTERNAL_NOPRI}, /* INTERNAL */
        {"notice", LOG_NOTICE},
        {"panic", LOG_EMERG},  /* DEPRECATED */
        {"warn", LOG_WARNING}, /* DEPRECATED */
        {"warning", LOG_WARNING},
        {NULL, -1}};
#else
#ifdef LINUX
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wredundant-decls"
extern CODE prioritynames[];
#pragma GCC diagnostic pop
#endif
#endif

/****
 *
 * external global variables
 *
 ****/

extern Config_t *config;

#if !HAVE_DECL_ENVIRON
extern char **environ;
#endif

/****
 *
 * functions
 *
 ****/

/****
 *
 * display output
 *
 ****/

int display(int level, const char *format, ...)
{
  PRIVATE va_list args;
  PRIVATE char tmp_buf[SYSLOG_MAX];
  PRIVATE int i;

  va_start(args, format);
  vsnprintf(tmp_buf, sizeof(tmp_buf), format, args);
  tmp_buf[sizeof(tmp_buf) - 1] = '\0';  /* Ensure null termination */
  if (strlen(tmp_buf) > 0 && tmp_buf[strlen(tmp_buf) - 1] == '\n')
  {
    tmp_buf[strlen(tmp_buf) - 1] = '\0';
  }
  va_end(args);

  if (config->mode != MODE_INTERACTIVE)
  {
    /* display info via syslog */
    syslog(level, "%s", tmp_buf);
  }
  else
  {
    if (level <= LOG_ERR)
    {
      /* display info via stderr */
      for (i = 0; prioritynames[i].c_name != NULL; i++)
      {
        if (prioritynames[i].c_val == level)
        {
          fprintf(stderr, "%s[%u] - %s\n", prioritynames[i].c_name, config->cur_pid, tmp_buf);
          return TRUE;
        }
      }
    }
    else
    {
      /* display info via stdout */
      for (i = 0; prioritynames[i].c_name != NULL; i++)
      {
        if (prioritynames[i].c_val == level)
        {
          printf("%s[%u] - %s\n", prioritynames[i].c_name, config->cur_pid, tmp_buf);
          return TRUE;
        }
      }
    }
  }

  return FAILED;
}

/****
 *
 * open file descriptor for the null device
 *
 ****/

PUBLIC int open_devnull(int fd)
{
  FILE *f_st = 0;

  if (fd == 0)
    f_st = freopen(DEV_NULL, "rb", stdin);
  else if (fd == 1)
    f_st = freopen(DEV_NULL, "wb", stdout);
  else if (fd == 2)
    f_st = freopen(DEV_NULL, "wb", stderr);
  return (f_st && fileno(f_st) == fd);
}

/****
 *
 * check to see if dir is safe
 *
 ****/

int is_dir_safe(const char *dir)
{
  DIR *fd, *start;
  int rc = FAILED;
  char new_dir[PATH_MAX + 1] = ".."; /* anything but "/" until getcwd() succeeds */
  uid_t uid;
  struct stat f, l;

  if (!(start = opendir(".")))
    return FAILED;
  if (lstat(dir, &l) == FAILED)
  {
    closedir(start);
    return FAILED;
  }
  uid = geteuid();

  do
  {
    if (chdir(dir) == FAILED)
      break;
    if (!(fd = opendir(".")))
      break;

#ifdef LINUX
    if (fstat(dirfd(fd), &f) == FAILED)
    {
#elif MACOS
    if (fstat(fd->__dd_fd, &f) == FAILED)
    {
#elif CYGWIN
    if (fstat(fd->__d_fd, &f) == FAILED)
    {
#elif OPENBSD
    if (fstat(dirfd(fd), &f) == FAILED)
    {
#elif FREEBSD
    if (fstat(dirfd(fd), &f) == FAILED)
    {        
#else
    if (fstat(fd->dd_fd, &f) == FAILED)
    {
#endif

      closedir(fd);
      break;
    }
    closedir(fd);

    if (l.st_mode != f.st_mode || l.st_ino != f.st_ino || l.st_dev != f.st_dev)
      break;
    if ((f.st_mode & (S_IWOTH | S_IWGRP)) || (f.st_uid && f.st_uid != uid))
    {
      rc = 0;
      break;
    }
    dir = "..";
    if (lstat(dir, &l) == FAILED)
      break;
    if (!getcwd(new_dir, PATH_MAX + 1))
      break;
  } while (new_dir[1]); /* new_dir[0] will always be a slash */
  if (!new_dir[1])
    rc = 1;

#ifdef LINUX
  if (fchdir(dirfd(start)) == FAILED)
  {
#elif MACOS
  if (fchdir(start->__dd_fd) == FAILED)
  {
#elif CYGWIN
  if (fchdir(start->__d_fd) == FAILED)
  {
#elif OPENBSD
  if (fchdir(dirfd(start)) == FAILED)
  {
#elif FREEBSD
  if (fchdir(dirfd(start)) == FAILED)
  {
#else
  if (fchdir(start->dd_fd) == FAILED)
  {
#endif
    closedir(start);
    return (FAILED);
  }

  closedir(start);
  return rc;
}

/****
 *
 * create pid file
 *
 ****/

int create_pid_file(const char *filename)
{
  int fd;
  FILE *lockfile;
  pid_t pid;

  /* remove old pid file if it exists */
  cleanup_pid_file(filename);
  if ((fd = safe_open(filename)) < 0)
  {
    display(LOG_ERR, "Unable to open pid file [%s]", filename);
    return FAILED;
  }
  if ((lockfile = fdopen(fd, "w")) == NULL)
  {
    display(LOG_ERR, "Unable to fdopen() pid file [%d]", fd);
    close(fd);
    return FAILED;
  }
  pid = getpid();
  if (fprintf(lockfile, "%ld\n", (long)pid) < 0)
  {
    display(LOG_ERR, "Unable to write pid to file [%s]", filename);
    fclose(lockfile);
    return FAILED;
  }
  if (fflush(lockfile) == EOF)
  {
    display(LOG_ERR, "fflush() failed [%s]", filename);
    fclose(lockfile);
    return FAILED;
  }

  fclose(lockfile);
  return TRUE;
}

/****
 *
 * safely open a file for writing
 *
 ****/

static int safe_open(const char *filename)
{
  int fd;
  struct stat sb;
  XMEMSET(&sb, 0, sizeof(struct stat));

  if (lstat(filename, &sb) == FAILED)
  {
    if (errno != ENOENT)
      return (FAILED);
  }
  else if ((sb.st_mode & S_IFREG) == 0)
  {
    errno = EOPNOTSUPP;
    return (FAILED);
  }

  unlink(filename);
  fd = open(filename, O_WRONLY | O_CREAT | O_EXCL, S_IRUSR | S_IWUSR | S_IRGRP | S_IROTH);

  return (fd);
}

/****
 *
 * cleaup pid file
 *
 ****/

static void cleanup_pid_file(const char *filename)
{
  if (strlen(filename) > 0)
  {
    unlink(filename);
  }
}

/****
 *
 * sanitize environment
 *
 ****/

void sanitize_environment(void)
{
  int i;
  char **new_environ;
  char *ptr, *value, *var;
  size_t arr_size = 1;
  size_t arr_ptr = 0;
  size_t len;
  size_t new_size = 0;

  for (i = 0; (var = restricted_environ[i]) != 0; i++)
  {
    new_size += strlen(var) + 1;
    arr_size++;
  }

  for (i = 0; (var = preserve_environ[i]) != 0; i++)
  {
    if (!(value = getenv(var)))
      continue;
    new_size += strlen(var) + strlen(value) + 2;
    arr_size++;
  }

  new_size += (arr_size * sizeof(char *));
  new_environ = (char **)XMALLOC(new_size);
  new_environ[arr_size - 1] = 0;
  ptr = (char *)new_environ + (arr_size * sizeof(char *));
  for (i = 0; (var = restricted_environ[i]) != 0; i++)
  {
    new_environ[arr_ptr++] = ptr;
    len = strlen(var);
    XMEMCPY(ptr, var, len + 1);
    ptr += len + 1;
  }

  for (i = 0; (var = preserve_environ[i]) != 0; i++)
  {
    if (!(value = getenv(var)))
      continue;
    new_environ[arr_ptr++] = ptr;
    len = strlen(var);
    XMEMCPY(ptr, var, len);
    *(ptr + len) = '=';
    XMEMCPY(ptr + len + 1, value, strlen(value) + 1);
    ptr += len + strlen(value) + 2;
  }

  environ = new_environ;
}

/****
 *
 * prepare to read lines from a newly opened file
 *
 * The reader bypasses stdio buffering so inFile must not have been read from.
 *
 ****/

void initLineReader(lineReader_t *reader, FILE *inFile)
{
  reader->fd = fileno(inFile);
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
        if (len > 0)
          line[len++] = '\n';
        break;
      }
      reader->pos = 0;
      reader->len = (size_t)ret;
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
