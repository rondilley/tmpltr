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
 * local variables
 *
 ****/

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
