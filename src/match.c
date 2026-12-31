/*****
 *
 * Description: Template Matching Functions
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


#include "match.h"

/****
 *
 * add template to match list
 *
 ****/

int addMatchTemplate(struct tmpltr_s *ctx, const char *template)
{
  size_t templateLen = strlen(template);

#ifdef DEBUG
  if (ctx->debug >= 1)
    tmpltrLog(ctx, TMPLTR_LOG_INFO, "Adding template to search list [%s]", template);
#endif

  if (templateLen > 2 * (size_t)MAX_PARSE_LEN)
    return tmpltrError(ctx, TMPLTR_ERR_INVALID, "Match template too long");

  if (ctx->match_list == NULL && (ctx->match_list = initHash(389, ctx)) == NULL)
    return tmpltrError(ctx, TMPLTR_ERR_NOMEM, "Out of memory");

  /* a template can be on the list only one time */
  if (addUniqueHashRec(ctx->match_list, template, (int)templateLen + 1, NULL) == NULL &&
      getHashRecord(ctx->match_list, template, (int)templateLen + 1) == NULL)
    return tmpltrError(ctx, TMPLTR_ERR_NOMEM, "Out of memory");

  return TMPLTR_OK;
}

/****
 *
 * add the template of a log line to match list
 *
 ****/

int addMatchLine(struct tmpltr_s *ctx, const char *line)
{
  /* the parser needs a line ending to recognize the last field */
  const char *tmpLine = normalizeLine(ctx, line, strlen(line));
  int ret;

  if (tmpLine == NULL)
    return TMPLTR_ERR_NOMEM;
  if ((ret = parseTemplate(ctx, tmpLine, ctx->line_len)) < 0)
    return ret;
  if (ret == 0)
    return tmpltrError(ctx, TMPLTR_ERR_INVALID, "Match line is empty");

  return addMatchTemplate(ctx, ctx->parser.template);
}

/****
 *
 * test for match
 *
 ****/

int templateMatches(const struct tmpltr_s *ctx, const char *template, int len)
{
  return getHashRecord(ctx->match_list, template, len + 1) != NULL;
}

/****
 *
 * cleanup match list
 *
 ****/

void cleanMatchList(struct tmpltr_s *ctx)
{
  freeHash(ctx->match_list);
  ctx->match_list = NULL;
}
