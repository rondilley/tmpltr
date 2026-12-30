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

#define MAX_FIELD_POS 4096
#define MAX_FIELD_LEN 32768

/* longer templates are cut, both when they are collected and when compared */
#define MAX_TEMPLATE_LEN 8191

/****
 *
 * typedefs & structs
 *
 ****/

struct hash_s;
struct templateMatchList_s;
struct ParserInterface_s;

typedef struct parser_s
{
  const struct tmpltr_s *ctx;
  char *fields[MAX_FIELD_POS]; /* 0 is the template */
  int out_of_memory;
#ifdef DEBUG
  size_t count_extract;
  size_t count_string;
  size_t count_char;
  size_t count_ip4;
  size_t count_ip6;
  size_t count_mac;
  size_t count_num_int;
  size_t count_num_float;
  size_t count_num_hex;
  size_t count_dt;
  size_t count_dt_syslog;
  size_t count_dt_epoch;
  size_t count_dt_iso8601;
  size_t count_dt_apache;
  size_t count_url;
  size_t count_base64;
  size_t count_static;
#endif
} parser_t;

struct tmpltr_s
{
  /* options */
  int debug;
  int greedy;
  int cluster;
  int cluster_depth;
  int match;

  /* state */
  struct hash_s *templates;
  struct templateMatchList_s *match_head;
  struct templateMatchList_s *match_tail;
  string_intern_t *intern;
  const struct ParserInterface_s *parser_ops;
  parser_t parser;
  int parsed; /* fields in the last parsed line, including the template */
  uint64_t lines;
  uint64_t matches;
  uint64_t template_count;

  /* buffers */
  char *line_buf;
  size_t line_size;
  char *cluster_buf;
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
int parseTemplate(struct tmpltr_s *ctx, const char *line);
char *normalizeLine(struct tmpltr_s *ctx, const char *line, size_t len);

#endif /* CONTEXT_DOT_H */
