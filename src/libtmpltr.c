/*****
 *
 * Description: Library entry points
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


#include "../include/libtmpltr.h"
#include "context.h"
#include "hash.h"
#include "io.h"
#include "match.h"
#include "mem.h"
#include "parser.h"
#include "parser_interface.h"
#include "tmpltr.h"

/****
 *
 * messages
 *
 ****/

PRIVATE void sendMessage(const struct tmpltr_s *ctx, int level, const char *format, va_list args)
{
  char buf[1024];
  char *big = NULL;
  va_list again;
  int len;

  va_copy(again, args);
  len = vsnprintf(buf, sizeof(buf), format, args);
  if (len >= (int)sizeof(buf) && (big = malloc((size_t)len + 1)) != NULL)
    vsnprintf(big, (size_t)len + 1, format, again);
  va_end(again);

  if (len >= 0)
    ctx->log_fn(level, big ? big : buf, ctx->log_user);
  free(big);
}

void tmpltrLog(const struct tmpltr_s *ctx, int level, const char *format, ...)
{
  va_list args;

  if (ctx->log_fn == NULL)
    return;
  va_start(args, format);
  sendMessage(ctx, level, format, args);
  va_end(args);
}

void tmpltrDebug(const struct tmpltr_s *ctx, const char *format, ...)
{
  va_list args;

  if (ctx->log_fn == NULL)
    return;
  va_start(args, format);
  sendMessage(ctx, TMPLTR_LOG_DEBUG, format, args);
  va_end(args);
}

/* save the reason for a failure and return its code, errno is not changed */
int tmpltrError(struct tmpltr_s *ctx, int code, const char *format, ...)
{
  int saved = errno;
  va_list args;

  va_start(args, format);
  vsnprintf(ctx->error, sizeof(ctx->error), format, args);
  va_end(args);
  errno = saved;
  return code;
}

/****
 *
 * library information
 *
 ****/

const char *tmpltr_version(void)
{
  return VERSION;
}

const char *tmpltr_strerror(int code)
{
  switch (code)
  {
  case TMPLTR_ERR_INVALID:
    return "Invalid argument";
  case TMPLTR_ERR_NOMEM:
    return "Out of memory";
  case TMPLTR_ERR_IO:
    return "Input error";
  case TMPLTR_ERR_CANCELLED:
    return "Cancelled";
  default:
    return code >= 0 ? "Success" : "Unknown error";
  }
}

const char *tmpltr_last_error(const tmpltr_t *ctx)
{
  return ctx ? ctx->error : "No context";
}

/****
 *
 * context
 *
 ****/

tmpltr_t *tmpltr_new(void)
{
  tmpltr_t *ctx = XMALLOC(sizeof(tmpltr_t));

  if (ctx == NULL)
    return NULL;
  XMEMSET(ctx, 0, sizeof(tmpltr_t));
  ctx->cluster_depth = TMPLTR_DEFAULT_CLUSTER_DEPTH;
  ctx->max_templates = TMPLTR_DEFAULT_MAX_TEMPLATES;
  ctx->max_memory = TMPLTR_DEFAULT_MAX_MEMORY;
  ctx->parser_ops = getParser(PARSER_TYPE_LEGACY);
  ctx->parser_ops->init(&ctx->parser, ctx);
  return ctx;
}

PRIVATE void freeMetaData(metaData_t *md)
{
  struct Fields_s *field;

  while ((field = md->head) != NULL)
  {
    md->head = field->next;
    freeField(field);
    XFREE(field);
  }
  XFREE(md);
}

PRIVATE int freeTemplate(const struct hashRec_s *hashRec, void *arg __attribute__((unused)))
{
  if (hashRec->data != NULL)
    freeMetaData((metaData_t *)hashRec->data);
  return FALSE;
}

void tmpltr_free(tmpltr_t *ctx)
{
  if (ctx == NULL)
    return;
  if (ctx->templates != NULL)
  {
    traverseHash(ctx->templates, freeTemplate, NULL);
    freeHash(ctx->templates);
  }
  cleanMatchList(ctx);
  if (ctx->intern != NULL)
    freeStringIntern(ctx->intern);
  ctx->parser_ops->deinit(&ctx->parser);
  if (ctx->line_buf != NULL)
    XFREE(ctx->line_buf);
  if (ctx->cluster_buf != NULL)
    XFREE(ctx->cluster_buf);
  XFREE(ctx);
}

/****
 *
 * options
 *
 ****/

int tmpltr_set_cluster(tmpltr_t *ctx, int enabled)
{
  if (ctx == NULL)
    return TMPLTR_ERR_INVALID;
  ctx->cluster = (enabled != 0);
  return TMPLTR_OK;
}

int tmpltr_set_cluster_depth(tmpltr_t *ctx, int depth)
{
  if (ctx == NULL)
    return TMPLTR_ERR_INVALID;
  if (depth < 1 || depth > TMPLTR_MAX_CLUSTER_DEPTH)
    return tmpltrError(ctx, TMPLTR_ERR_INVALID, "Invalid cluster depth: %d (must be 1-%d)", depth,
                       TMPLTR_MAX_CLUSTER_DEPTH);
  ctx->cluster_depth = depth;
  return TMPLTR_OK;
}

int tmpltr_set_greedy(tmpltr_t *ctx, int enabled)
{
  if (ctx == NULL)
    return TMPLTR_ERR_INVALID;
  ctx->greedy = (enabled != 0);
  return TMPLTR_OK;
}

int tmpltr_set_max_templates(tmpltr_t *ctx, uint64_t max)
{
  if (ctx == NULL)
    return TMPLTR_ERR_INVALID;
  ctx->max_templates = max;
  return TMPLTR_OK;
}

int tmpltr_set_max_memory(tmpltr_t *ctx, uint64_t bytes)
{
  if (ctx == NULL)
    return TMPLTR_ERR_INVALID;
  ctx->max_memory = bytes;
  return TMPLTR_OK;
}

int tmpltr_set_debug(tmpltr_t *ctx, int level)
{
  if (ctx == NULL)
    return TMPLTR_ERR_INVALID;
  ctx->debug = level;
  return TMPLTR_OK;
}

int tmpltr_set_log_callback(tmpltr_t *ctx, tmpltr_log_fn fn, void *user)
{
  if (ctx == NULL)
    return TMPLTR_ERR_INVALID;
  ctx->log_fn = fn;
  ctx->log_user = user;
  return TMPLTR_OK;
}

int tmpltr_set_match_callback(tmpltr_t *ctx, tmpltr_match_fn fn, void *user)
{
  if (ctx == NULL)
    return TMPLTR_ERR_INVALID;
  ctx->match_fn = fn;
  ctx->match_user = user;
  return TMPLTR_OK;
}

int tmpltr_set_progress_callback(tmpltr_t *ctx, tmpltr_progress_fn fn, unsigned int interval,
                                 void *user)
{
  if (ctx == NULL)
    return TMPLTR_ERR_INVALID;
  if (fn != NULL && interval == 0)
    return tmpltrError(ctx, TMPLTR_ERR_INVALID, "Progress interval must not be 0");
  ctx->progress_fn = fn;
  ctx->progress_user = user;
  ctx->progress_interval = interval;
  return TMPLTR_OK;
}

/****
 *
 * parsing
 *
 ****/

/* copy a line and give it exactly one line ending, the parser needs one to
   recognize the last field. A NUL does not end the line, see replaceNuls(). */
char *normalizeLine(struct tmpltr_s *ctx, const char *line, size_t len)
{
  size_t size;

  while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r'))
    len--;

  if (len > MAX_PARSE_LEN)
  {
    tmpltrError(ctx, TMPLTR_ERR_INVALID, "Line is too long");
    return NULL;
  }

  size = len + 2;
  if (ctx->line_size < size)
  {
    char *buf = XMALLOC(size);

    if (buf == NULL)
    {
      tmpltrError(ctx, TMPLTR_ERR_NOMEM, "Out of memory");
      return NULL;
    }
    if (ctx->line_buf != NULL)
      XFREE(ctx->line_buf);
    ctx->line_buf = buf;
    ctx->line_size = size;
  }

  if (len > 0)
    memcpy(ctx->line_buf, line, len);
  replaceNuls(ctx->line_buf, len);
  ctx->line_buf[len++] = '\n';
  ctx->line_buf[len] = '\0';
  ctx->line_len = len;
  return ctx->line_buf;
}

/* returns the number of fields including the template, 0 for an empty line */
int parseTemplate(struct tmpltr_s *ctx, const char *line, size_t len)
{
  ctx->parsed = ctx->parser_ops->parseLine(&ctx->parser, line, len);

  if (ctx->parser.out_of_memory)
  {
    ctx->parser.out_of_memory = FALSE;
    ctx->parsed = 0;
    return tmpltrError(ctx, TMPLTR_ERR_NOMEM, "Out of memory");
  }

  return ctx->parsed;
}

int tmpltr_parse_line(tmpltr_t *ctx, const char *line, size_t len)
{
  int ret;

  if (ctx == NULL)
    return TMPLTR_ERR_INVALID;
  ctx->parsed = 0;
  if (line == NULL)
    return tmpltrError(ctx, TMPLTR_ERR_INVALID, "Line is NULL");
  if ((line = normalizeLine(ctx, line, len)) == NULL)
    return len > MAX_PARSE_LEN ? TMPLTR_ERR_INVALID : TMPLTR_ERR_NOMEM;
  ret = parseTemplate(ctx, line, ctx->line_len);
  return ret > 0 ? ret - 1 : ret;
}

const char *tmpltr_parsed_template(const tmpltr_t *ctx)
{
  return (ctx == NULL || ctx->parsed < 1) ? NULL : ctx->parser.template;
}

const char *tmpltr_parsed_field(const tmpltr_t *ctx, unsigned int field, char *type)
{
  const char *value;

  if (ctx == NULL || ctx->parsed < 1 || field >= (unsigned int)ctx->parsed - 1)
    return NULL;
  /* the first character is the type */
  value = ctx->parser_ops->getParsedFieldPtr(&ctx->parser, field + 1);
  if (value == NULL)
    return NULL;
  if (type != NULL)
    *type = value[0];
  return value + 1;
}

/****
 *
 * process lines
 *
 ****/

/* the hash is created when it is first needed so the size fits the options */
PRIVATE int needHash(struct tmpltr_s *ctx)
{
  if (ctx->templates == NULL)
  {
    /* Use larger initial size for clustering to reduce early hash collisions */
    ctx->templates = initHash(ctx->cluster ? 12289 : 389, ctx); /* 12K vs 389 entries */
    if (ctx->templates == NULL)
      return tmpltrError(ctx, TMPLTR_ERR_NOMEM, "Out of memory");
  }
  return TMPLTR_OK;
}

/* what malloc() uses for itself */
#define BLOCK_COST 16

/* A template without its text: the record, its place in the index and in the
   buckets when these have their largest size for each record, and 3 blocks */
#define TEMPLATE_COST (sizeof(metaData_t) + sizeof(struct hashRec_s) +                       \
                       6 * sizeof(struct hashIndex_s) + 4 * sizeof(void *) + 3 * BLOCK_COST)

#define FIELD_COST (sizeof(struct Fields_s) + BLOCK_COST)

/* the place of a value in the array or the hash set of a field */
#define VALUE_COST (4 * sizeof(void *))

/* the most memory that the values of a line can use */
PRIVATE uint64_t valuesCost(const struct tmpltr_s *ctx, int fields, size_t len)
{
  uint64_t cost, unused;

  if (fields > MAX_TRACKED_FIELDS)
    fields = MAX_TRACKED_FIELDS;
  /* a type, a NUL, up to 7 bytes to align and a place in the hash table */
  cost = len + (uint64_t)fields * (sizeof(interned_string_t) + 9 + sizeof(void *) + VALUE_COST);
  if (ctx->intern != NULL)
  {
    /* the end of a pool is lost if the next value does not fit */
    unused = ctx->intern->pools->size - ctx->intern->pools->used;
    if (cost > unused)
      cost += unused;
  }
  return cost;
}

/* TRUE if there is space for this number of bytes */
PRIVATE inline int memoryFits(const struct tmpltr_s *ctx, uint64_t bytes)
{
  return ctx->max_memory == 0 || tmpltr_memory_used(ctx) + bytes <= ctx->max_memory;
}

/* keep is FALSE if there is no space for the values, then they are only compared */
PRIVATE int trackFields(struct tmpltr_s *ctx, metaData_t *md, int fields, int keep)
{
  struct Fields_s **field = &md->head;
  int i, added;

  if (fields > MAX_TRACKED_FIELDS)
    fields = MAX_TRACKED_FIELDS;
  for (i = 1; i < fields; i++)
  {
    const char *value = ctx->parser_ops->getParsedFieldPtr(&ctx->parser, (unsigned int)i);

#ifdef DEBUG
    if (ctx->debug >= 4)
      tmpltrDebug(ctx, "DEBUG - Processing argument [%s]\n", value);
#endif

    if (*field == NULL)
    {
      if (!keep)
        break;
      if ((*field = (struct Fields_s *)XMALLOC(sizeof(struct Fields_s))) == NULL)
        return tmpltrError(ctx, TMPLTR_ERR_NOMEM, "Out of memory");
      initField(*field);
      ctx->template_memory += FIELD_COST;
    }
    if ((added = keep ? trackFieldValue(ctx, *field, value) : compareFieldValue(*field, value)) < 0)
      return tmpltrError(ctx, TMPLTR_ERR_NOMEM, "Out of memory");
    if (added && (*field)->count > FIELD_INLINE_SIZE)
      ctx->template_memory += VALUE_COST;
    field = &(*field)->next;
  }
  return TMPLTR_OK;
}

/* line must be the result of readLine() or normalizeLine() */
PRIVATE int processLine(struct tmpltr_s *ctx, const char *line, size_t len)
{
  const char *template;
  struct hashRec_s *rec;
  metaData_t *md;
  int fields, templateLen, ret;
  size_t sampleLen;
  uint64_t cost, clusterCost = 0;

  if (ctx->debug >= 3)
    tmpltrDebug(ctx, "DEBUG - Before [%s]", line);

  if ((fields = parseTemplate(ctx, line, len)) < 0)
    return fields;
  if (fields == 0)
    return TMPLTR_LINE_EMPTY;

  template = ctx->parser.template;
  templateLen = ctx->parser.template_len;
  ctx->lines++;

  /* from here on the line ending is not needed */
  if (line[len - 1] == '\n')
    len--;
  if (ctx->cluster && len > ctx->longest_line)
    ctx->longest_line = len;

  if (ctx->match)
  {
    if (!templateMatches(ctx, template, templateLen))
      return TMPLTR_LINE_NO_MATCH;
    ctx->matches++;
    if (ctx->match_fn != NULL)
    {
      /* the callback gets the text without a line ending */
      char *text = ctx->line_buf;

      if (line != text)
        text = normalizeLine(ctx, line, len);
      if (text == NULL)
        return TMPLTR_ERR_NOMEM;
      text[len] = '\0';
      ctx->match_fn(text, len, ctx->match_user);
    }
    return TMPLTR_LINE_MATCH;
  }

  if ((ret = needHash(ctx)) != TMPLTR_OK)
    return ret;

  templateLen++;
  if ((rec = getHashRecord(ctx->templates, template, templateLen)) != NULL)
  {
    if (rec->data == NULL)
      return TMPLTR_LINE_IGNORED;

    md = (metaData_t *)rec->data;
    md->count++;
    /* only the first few occurrences are needed for clustering */
    if (ctx->cluster && md->count <= (size_t)ctx->cluster_depth &&
        (ret = trackFields(ctx, md, fields, memoryFits(ctx, valuesCost(ctx, fields, len)))) != TMPLTR_OK)
      return ret;
    return TMPLTR_LINE_KNOWN;
  }

  if (ctx->max_templates != 0 && ctx->template_count >= ctx->max_templates)
  {
    if (ctx->dropped++ == 0)
      tmpltrLog(ctx, TMPLTR_LOG_ERROR, "Limit of %llu templates reached, no more are collected",
                (unsigned long long)ctx->max_templates);
    return TMPLTR_LINE_LIMIT;
  }

  sampleLen = len < LINEBUF_SIZE ? len : LINEBUF_SIZE - 1;
  cost = TEMPLATE_COST + (uint64_t)templateLen + sampleLen + 1;
  if (ctx->cluster)
    clusterCost = valuesCost(ctx, fields, len) +
                  (uint64_t)(fields < MAX_TRACKED_FIELDS ? fields : MAX_TRACKED_FIELDS) * FIELD_COST;
  if (!memoryFits(ctx, cost + clusterCost))
  {
    if (ctx->dropped++ == 0)
      tmpltrLog(ctx, TMPLTR_LOG_ERROR, "Limit of %llu bytes reached, templates that do not fit are not collected",
                (unsigned long long)ctx->max_memory);
    return TMPLTR_LINE_LIMIT;
  }

#ifdef DEBUG
  if (ctx->debug >= 3)
    tmpltrDebug(ctx, "%s||%s", template, line);
#endif

  if ((md = (metaData_t *)XMALLOC(sizeof(metaData_t) + sampleLen + 1)) == NULL)
    return tmpltrError(ctx, TMPLTR_ERR_NOMEM, "Out of memory");
  md->count = 1;
  memcpy(md->lBuf, line, sampleLen);

  if (addUniqueHashRec(ctx->templates, template, templateLen, md) == NULL)
  {
    freeMetaData(md);
    return tmpltrError(ctx, TMPLTR_ERR_NOMEM, "Unable to add hash record");
  }
  ctx->template_count++;
  ctx->template_memory += cost;

  if (ctx->cluster && (ret = trackFields(ctx, md, fields, TRUE)) != TMPLTR_OK)
    return ret;

  /* grow the hash if load factor exceeds 0.75 for better performance */
  if (ctx->templates->totalRecords * 4 > ctx->templates->size * 3)
    ctx->templates = dyGrowHash(ctx->templates);

  return TMPLTR_LINE_NEW;
}

int tmpltr_process_line(tmpltr_t *ctx, const char *line, size_t len)
{
  if (ctx == NULL)
    return TMPLTR_ERR_INVALID;
  if (line == NULL)
    return tmpltrError(ctx, TMPLTR_ERR_INVALID, "Line is NULL");
  if ((line = normalizeLine(ctx, line, len)) == NULL)
    return len > MAX_PARSE_LEN ? TMPLTR_ERR_INVALID : TMPLTR_ERR_NOMEM;
  return processLine(ctx, line, ctx->line_len);
}

/****
 *
 * process files
 *
 ****/

/* reader and line buffer, too large for the stack of a small thread */

int tmpltr_process_fd(tmpltr_t *ctx, int fd)
{
  lineReader_t *in;
  uint64_t start;
  unsigned int since = 0;
  int ret = TMPLTR_OK;
#ifdef DEBUG
  size_t lineLen, minLineLen = LINE_MAX_LEN + 1, maxLineLen = 0, totLineLen = 0;
#endif

  if (ctx == NULL)
    return TMPLTR_ERR_INVALID;
  if ((in = XMALLOC(sizeof(lineReader_t))) == NULL)
    return tmpltrError(ctx, TMPLTR_ERR_NOMEM, "Out of memory");

  if (ctx->debug >= 2)
    tmpltrLog(ctx, TMPLTR_LOG_INFO, "DEBUG - Using parser: %s", ctx->parser_ops->name);

  start = ctx->lines;
  initLineReader(in, fd, LINE_MAX_LEN);
  while (readLine(in) != NULL)
  {
    if (ctx->progress_fn != NULL && ++since >= ctx->progress_interval)
    {
      since = 0;
      if (ctx->progress_fn(ctx->lines - start, in->bytes, ctx->progress_user))
      {
        ret = tmpltrError(ctx, TMPLTR_ERR_CANCELLED, "Cancelled");
        break;
      }
    }

#ifdef DEBUG
    lineLen = in->line_len;
    totLineLen += lineLen;
    if (lineLen < minLineLen)
      minLineLen = lineLen;
    if (lineLen > maxLineLen)
      maxLineLen = lineLen;
#endif

    if ((ret = processLine(ctx, in->line, in->line_len)) < 0)
      break;
    ret = TMPLTR_OK;
  }

  if (ret == TMPLTR_OK && in->out_of_memory)
    ret = tmpltrError(ctx, TMPLTR_ERR_NOMEM, "Out of memory");
  if (ret == TMPLTR_OK && in->error != 0)
  {
    errno = in->error;
    ret = tmpltrError(ctx, TMPLTR_ERR_IO, "Unable to read %d (%s)", errno, strerror(errno));
  }

#ifdef DEBUG
  if (ctx->debug && ctx->lines > start)
    tmpltrLog(ctx, TMPLTR_LOG_INFO, "Line length: min=%lu, max=%lu, avg=%2.0f",
              (unsigned long)minLineLen, (unsigned long)maxLineLen,
              (double)totLineLen / (double)(ctx->lines - start));
#endif

  /* the last line goes away with the buffer */
  ctx->parsed = 0;
  freeLineReader(in);
  XFREE(in);
  return ret;
}

int tmpltr_process_file(tmpltr_t *ctx, const char *path)
{
  int fd, ret;

  if (ctx == NULL)
    return TMPLTR_ERR_INVALID;
  if (path == NULL)
    return tmpltrError(ctx, TMPLTR_ERR_INVALID, "Path is NULL");

#ifdef DEBUG
  if (ctx->debug >= 1)
    tmpltrLog(ctx, TMPLTR_LOG_INFO, "Opening [%s] for read", path);
#endif

  if ((fd = openForRead(ctx, path)) == -1)
    return tmpltrError(ctx, TMPLTR_ERR_IO, "Unable to open file [%s] %d (%s)", path, errno,
                       strerror(errno));
  ret = tmpltr_process_fd(ctx, fd);
  close(fd);
  return ret;
}

/****
 *
 * ignore and match lists
 *
 ****/

/* call add() for every line of a file that is not a comment */
PRIVATE int loadList(struct tmpltr_s *ctx, const char *path, const char *what,
                     int (*add)(struct tmpltr_s *ctx, const char *line))
{
  lineReader_t *in;
  size_t count = 0;
  int fd, ret = TMPLTR_OK;

  if (path == NULL)
    return tmpltrError(ctx, TMPLTR_ERR_INVALID, "Path is NULL");
  if ((fd = openForRead(ctx, path)) == -1)
    return tmpltrError(ctx, TMPLTR_ERR_IO, "Unable to open %s file [%s]", what, path);
  if ((in = XMALLOC(sizeof(lineReader_t))) == NULL)
  {
    close(fd);
    return tmpltrError(ctx, TMPLTR_ERR_NOMEM, "Out of memory");
  }

  initLineReader(in, fd, TEMPLATE_MAX_LEN);
  while (readLine(in) != NULL)
  {
    if (in->line[0] == '#')
      continue;
    if (in->line[in->line_len - 1] == '\n')
      in->line[in->line_len - 1] = '\0';

    /* skip an entry that is not usable but do not go on without memory */
    if ((ret = add(ctx, in->line)) == TMPLTR_ERR_NOMEM)
      break;
    if (ret != TMPLTR_OK)
      tmpltrLog(ctx, TMPLTR_LOG_ERROR, "%s", ctx->error);
    else
      count++;
    ret = TMPLTR_OK;
  }
  if (ret == TMPLTR_OK && in->out_of_memory)
    ret = tmpltrError(ctx, TMPLTR_ERR_NOMEM, "Out of memory");
  if (ret == TMPLTR_OK && in->error != 0)
  {
    errno = in->error;
    ret = tmpltrError(ctx, TMPLTR_ERR_IO, "Unable to read %s file [%s]", what, path);
  }

#ifdef DEBUG
  if (ctx->debug >= 1)
    tmpltrDebug(ctx, "DEBUG - Loaded [%lu] entries from %s file\n", (unsigned long)count, what);
#else
  (void)count;
#endif

  freeLineReader(in);
  XFREE(in);
  close(fd);
  return ret;
}

PRIVATE int addIgnoreTemplate(struct tmpltr_s *ctx, const char *pattern)
{
  int len = (int)strlen(pattern) + 1;
  int ret;

  if ((ret = needHash(ctx)) != TMPLTR_OK)
    return ret;
  /* a record without data is ignored */
  if (addUniqueHashRec(ctx->templates, pattern, len, NULL) == NULL &&
      getHashRecord(ctx->templates, pattern, len) == NULL)
    return tmpltrError(ctx, TMPLTR_ERR_NOMEM, "Out of memory");
  return TMPLTR_OK;
}

int tmpltr_ignore_template(tmpltr_t *ctx, const char *pattern)
{
  if (ctx == NULL)
    return TMPLTR_ERR_INVALID;
  if (pattern == NULL || strlen(pattern) > 2 * (size_t)MAX_PARSE_LEN)
    return tmpltrError(ctx, TMPLTR_ERR_INVALID, "Template is not valid");
  return addIgnoreTemplate(ctx, pattern);
}

int tmpltr_ignore_template_file(tmpltr_t *ctx, const char *path)
{
  int ret;

  if (ctx == NULL)
    return TMPLTR_ERR_INVALID;
  if ((ret = needHash(ctx)) != TMPLTR_OK)
    return ret;
  return loadList(ctx, path, "template", addIgnoreTemplate);
}

/* turn on match mode if the list was changed */
PRIVATE int matchMode(struct tmpltr_s *ctx, int ret)
{
  if (ret == TMPLTR_OK)
    ctx->match = TRUE;
  return ret;
}

int tmpltr_match_template(tmpltr_t *ctx, const char *pattern)
{
  if (ctx == NULL)
    return TMPLTR_ERR_INVALID;
  if (pattern == NULL)
    return tmpltrError(ctx, TMPLTR_ERR_INVALID, "Template is NULL");
  return matchMode(ctx, addMatchTemplate(ctx, pattern));
}

int tmpltr_match_template_file(tmpltr_t *ctx, const char *path)
{
  if (ctx == NULL)
    return TMPLTR_ERR_INVALID;
  return matchMode(ctx, loadList(ctx, path, "match template", addMatchTemplate));
}

int tmpltr_match_line(tmpltr_t *ctx, const char *line)
{
  if (ctx == NULL)
    return TMPLTR_ERR_INVALID;
  if (line == NULL)
    return tmpltrError(ctx, TMPLTR_ERR_INVALID, "Line is NULL");
  return matchMode(ctx, addMatchLine(ctx, line));
}

int tmpltr_match_line_file(tmpltr_t *ctx, const char *path)
{
  if (ctx == NULL)
    return TMPLTR_ERR_INVALID;
  return matchMode(ctx, loadList(ctx, path, "match line", addMatchLine));
}

/****
 *
 * results
 *
 ****/

typedef struct {
  tmpltr_t *ctx;
  tmpltr_template_fn fn;
  void *user;
} visit_t;

PRIVATE int visitTemplate(const struct hashRec_s *hashRec, void *arg)
{
  visit_t *visit = (visit_t *)arg;
  metaData_t *md = (metaData_t *)hashRec->data;
  tmpltr_template_t record;

  /* on the ignore list */
  if (md == NULL)
    return FALSE;

  record.pattern = hashRec->keyString;
  record.clustered = NULL;
  record.sample = md->lBuf;
  record.count = md->count;
  if (visit->ctx->cluster)
    record.clustered = clusterTemplate(hashRec->keyString, md, visit->ctx->cluster_buf,
                                       (int)visit->ctx->cluster_size);

  return visit->fn(&record, visit->user);
}

/* The values in a clustered template are from one line, and each byte can become
   4 characters */
PRIVATE int needClusterBuffer(struct tmpltr_s *ctx)
{
  size_t size = INT_MAX;

  if (ctx->longest_line < INT_MAX / 4 - 2)
    size = 4 * ctx->longest_line + 8;
  if (ctx->cluster_size >= size)
    return TRUE;
  if (ctx->cluster_buf != NULL)
    XFREE(ctx->cluster_buf);
  ctx->cluster_size = 0;
  if ((ctx->cluster_buf = XMALLOC(size)) == NULL)
    return FALSE;
  ctx->cluster_size = size;
  return TRUE;
}

int tmpltr_foreach(tmpltr_t *ctx, tmpltr_template_fn fn, void *user)
{
  visit_t visit;

  if (ctx == NULL)
    return TMPLTR_ERR_INVALID;
  if (fn == NULL)
    return tmpltrError(ctx, TMPLTR_ERR_INVALID, "Callback is NULL");
  if (ctx->templates == NULL)
    return TMPLTR_OK;
  if (ctx->cluster && !needClusterBuffer(ctx))
    return tmpltrError(ctx, TMPLTR_ERR_NOMEM, "Out of memory");

  visit.ctx = ctx;
  visit.fn = fn;
  visit.user = user;
  if (traverseHash(ctx->templates, visitTemplate, &visit) != TRUE)
    return tmpltrError(ctx, TMPLTR_ERR_CANCELLED, "Cancelled");
  return TMPLTR_OK;
}

PRIVATE int visitIgnored(const struct hashRec_s *hashRec, void *arg)
{
  visit_t *visit = (visit_t *)arg;
  tmpltr_template_t record;

  if (hashRec->data != NULL)
    return FALSE;

  record.pattern = hashRec->keyString;
  record.clustered = NULL;
  record.sample = NULL;
  record.count = 0;
  return visit->fn(&record, visit->user);
}

int tmpltr_foreach_ignored(tmpltr_t *ctx, tmpltr_template_fn fn, void *user)
{
  visit_t visit;

  if (ctx == NULL)
    return TMPLTR_ERR_INVALID;
  if (fn == NULL)
    return tmpltrError(ctx, TMPLTR_ERR_INVALID, "Callback is NULL");
  if (ctx->templates == NULL)
    return TMPLTR_OK;

  visit.ctx = ctx;
  visit.fn = fn;
  visit.user = user;
  if (traverseHash(ctx->templates, visitIgnored, &visit) != TRUE)
    return tmpltrError(ctx, TMPLTR_ERR_CANCELLED, "Cancelled");
  return TMPLTR_OK;
}

uint64_t tmpltr_line_count(const tmpltr_t *ctx)
{
  return ctx ? ctx->lines : 0;
}

uint64_t tmpltr_match_count(const tmpltr_t *ctx)
{
  return ctx ? ctx->matches : 0;
}

uint64_t tmpltr_template_count(const tmpltr_t *ctx)
{
  return ctx ? ctx->template_count : 0;
}

uint64_t tmpltr_dropped_count(const tmpltr_t *ctx)
{
  return ctx ? ctx->dropped : 0;
}

uint64_t tmpltr_memory_used(const tmpltr_t *ctx)
{
  return ctx ? ctx->template_memory + internMemory(ctx->intern) : 0;
}
