/*****
 *
 * Description: Template Matching Headers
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

#ifndef MATCH_DOT_H
#define MATCH_DOT_H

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
#include "mem.h"
#include "context.h"

/****
 *
 * defines
 *
 ****/

/****
 *
 * typdefs & structs
 *
 ****/

struct templateMatchList_s
{
  char *template;
  int len;
  int count;
  struct templateMatchList_s *next;
};

/****
 *
 * function prototypes
 *
 ****/

int addMatchTemplate(struct tmpltr_s *ctx, const char *template);
int addMatchLine(struct tmpltr_s *ctx, const char *line);
int templateMatches(const struct tmpltr_s *ctx, const char *template);
void cleanMatchList(struct tmpltr_s *ctx);

#endif /* end of MATCH_DOT_H */
