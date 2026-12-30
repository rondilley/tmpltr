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
  struct templateMatchList_s *tmpMatch;

#ifdef DEBUG
  if (ctx->debug >= 1)
    tmpltrLog(ctx, TMPLTR_LOG_INFO, "Adding template to search list [%s]", template);
#endif

  if (templateLen > MAX_FIELD_LEN)
    return tmpltrError(ctx, TMPLTR_ERR_INVALID, "Match template too long");

  if ((tmpMatch = XMALLOC(sizeof(struct templateMatchList_s))) == NULL)
    return tmpltrError(ctx, TMPLTR_ERR_NOMEM, "Out of memory");
  XMEMSET(tmpMatch, 0, sizeof(struct templateMatchList_s));

  if ((tmpMatch->template = XMALLOC(templateLen + 1)) == NULL)
  {
    XFREE(tmpMatch);
    return tmpltrError(ctx, TMPLTR_ERR_NOMEM, "Out of memory");
  }
  memcpy(tmpMatch->template, template, templateLen + 1);
  tmpMatch->len = templateLen;

  if (ctx->match_tail == NULL)
    ctx->match_head = tmpMatch;
  else
    ctx->match_tail->next = tmpMatch;
  ctx->match_tail = tmpMatch;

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
  if ((ret = parseTemplate(ctx, tmpLine)) < 0)
    return ret;
  if (ret == 0)
    return tmpltrError(ctx, TMPLTR_ERR_INVALID, "Match line is empty");

  return addMatchTemplate(ctx, ctx->parser.fields[0]);
}

/****
 *
 * test for match
 *
 ****/

int templateMatches(const struct tmpltr_s *ctx, const char *template)
{
  int i, match = TRUE;
  int templateLen = strlen(template);
  struct templateMatchList_s *matchPtr = ctx->match_head;

  /* search templates for match */
  while (matchPtr != NULL)
  {
#ifdef DEBUG
    if (ctx->debug >= 3)
      tmpltrDebug(ctx, "DEBUG - Compairing [%s] to [%s]\n", template, matchPtr->template);
#endif
    if (matchPtr->len == templateLen)
    {
      for (i = templateLen; match == TRUE && i >= 0; i--)
        if (template[i] != matchPtr->template[i])
          match = FALSE;
      if (match == TRUE)
        return TRUE;
    }
    matchPtr = matchPtr->next;
    match = TRUE;
  }

  return FALSE;
}

/****
 *
 * cleanup match list
 *
 ****/

void cleanMatchList(struct tmpltr_s *ctx)
{
  struct templateMatchList_s *matchPtr;

  while ((matchPtr = ctx->match_head) != NULL)
  {
    ctx->match_head = matchPtr->next;
    XFREE(matchPtr->template);
    XFREE(matchPtr);
  }
  ctx->match_tail = NULL;
}
