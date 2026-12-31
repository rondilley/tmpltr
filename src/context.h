/*****
 *
 * Description: Library context (internal)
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


#ifndef CONTEXT_DOT_H
#define CONTEXT_DOT_H

#ifdef HAVE_CONFIG_H
#include <config.h>
#endif

#include "../include/sysdep.h"

#ifndef __SYSDEP_H__
#error something is messed up
#endif

#include "../include/common.h"
#include <limits.h>
#include "../include/libtmpltr.h"
#include "string_intern.h"

/****
 *
 * defines
 *
 ****/

/* longest line for the parser, so that positions in a template fit in an int */
#define MAX_PARSE_LEN (INT_MAX / 4)

/* first number of fields, there is more space when that is necessary */
#define FIRST_FIELDS 4096

/* Clustering keeps values for this number of fields in a template. Each one needs
   much more memory than its text, the other fields stay as they are. */
#define MAX_TRACKED_FIELDS 4096

/****
 *
 * typedefs & structs
 *
 ****/

struct hash_s;
struct ParserInterface_s;

/* position of a field in the line */
typedef struct {
  int start;
  int len;
  char type;
} fieldRef_t;

typedef struct parser_s
{
  const struct tmpltr_s *ctx;
  char *template;
  size_t template_size;
  int template_len;
  const char *line;             /* last parsed line, the fields are in it */
  int count;                    /* fields in the line, including the template */
  fieldRef_t *refs;             /* 0 is the template and not used */
  int refs_size;
  char *field_buf;              /* strings made by getParsedFieldPtr() */
  size_t field_size;
  int out_of_memory;
} parser_t;

struct tmpltr_s
{
  /* options */
  int debug;
  int greedy;
  int cluster;
  int cluster_depth;
  uint64_t max_templates; /* 0 is no limit */
  uint64_t max_memory;    /* bytes, 0 is no limit */
  int match;

  /* state */
  struct hash_s *templates;
  struct hash_s *match_list;
  string_intern_t *intern;
  const struct ParserInterface_s *parser_ops;
  parser_t parser;
  int parsed; /* fields in the last parsed line, including the template */
  uint64_t lines;
  uint64_t matches;
  uint64_t template_count;
  uint64_t template_memory; /* bytes, without the strings in intern */
  uint64_t dropped; /* lines after a limit */

  /* buffers */
  char *line_buf;
  size_t line_len;  /* of the line that normalizeLine() made */
  size_t line_size;
  char *cluster_buf;
  size_t cluster_size;
  size_t longest_line; /* only for clustering */
  char error[512];

  /* callbacks */
  tmpltr_log_fn log_fn;
  void *log_user;
  tmpltr_match_fn match_fn;
  void *match_user;
  tmpltr_progress_fn progress_fn;
  void *progress_user;
  unsigned int progress_interval;
};

/****
 *
 * function prototypes
 *
 ****/

void tmpltrLog(const struct tmpltr_s *ctx, int level, const char *format, ...)
    __attribute__((format(printf, 3, 4)));
void tmpltrDebug(const struct tmpltr_s *ctx, const char *format, ...)
    __attribute__((format(printf, 2, 3)));
int tmpltrError(struct tmpltr_s *ctx, int code, const char *format, ...)
    __attribute__((format(printf, 3, 4)));
int parseTemplate(struct tmpltr_s *ctx, const char *line, size_t len);
char *normalizeLine(struct tmpltr_s *ctx, const char *line, size_t len);

#endif /* CONTEXT_DOT_H */
