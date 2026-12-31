/*****
 *
 * Description: Line Parser Functions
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

/****
 *
 * includes
 *
 ****/

#include "parser.h"

/****
 *
 * local variables
 *
 ****/

/* Characters as one value, to compare them in one step */
#define PACK2(a, b) (((unsigned int)(a) << 8) | (unsigned int)(b))
#define PACK3(a, b, c) ((PACK2(a, b) << 8) | (unsigned int)(c))

/* First letters of the months */
PRIVATE const unsigned char month_table[256] = {
    ['J'] = 1, ['F'] = 1, ['M'] = 1, ['A'] = 1, ['S'] = 1, ['O'] = 1, ['N'] = 1, ['D'] = 1
};

/* Base64 character lookup table for O(1) validation */
/* Valid chars: A-Z (65-90), a-z (97-122), 0-9 (48-57), + (43), / (47), = (61) */
PRIVATE const unsigned char base64_table[256] = {
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, /* 0-15 */
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, /* 16-31 */
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 1, /* 32-47: + at 43, / at 47 */
    1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 2, 0, 0, /* 48-63: 0-9, = at 61 (2=padding) */
    0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, /* 64-79: A-O */
    1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, /* 80-95: P-Z */
    0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, /* 96-111: a-o */
    1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, /* 112-127: p-z */
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, /* 128-143 */
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, /* 144-159 */
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, /* 160-175 */
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, /* 176-191 */
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, /* 192-207 */
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, /* 208-223 */
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, /* 224-239 */
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0  /* 240-255 */
};

/* Characters that continue a string: 1=always, 2=only inside of quotes. Bytes
   that are not ASCII are text, for example UTF-8, and always continue it. A
   double quote and the end of the line are 0. */
PRIVATE const unsigned char string_table[256] = {
    0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 0, 0, 0, 2, 0, 0, /* 0-15 */
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, /* 16-31 */
    2, 2, 0, 1, 1, 1, 2, 2, 2, 2, 1, 2, 2, 1, 1, 2, /* 32-47 */
    1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 2, 2, 2, 2, 2, 2, /* 48-63 */
    1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, /* 64-79 */
    1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 2, 1, 2, 1, 1, /* 80-95 */
    2, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, /* 96-111 */
    1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 2, 0, 2, 1, 0, /* 112-127 */
    1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, /* 128-143 */
    1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, /* 144-159 */
    1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, /* 160-175 */
    1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, /* 176-191 */
    1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, /* 192-207 */
    1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, /* 208-223 */
    1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, /* 224-239 */
    1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1  /* 240-255 */
};

/* Characters that never start a field, they are copied to the template. A ":"
   is not here because it can start an IPv6 address. */
PRIVATE const unsigned char separator_table[256] = {
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, /* 0-15 */
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, /* 16-31 */
    1, 1, 0, 1, 0, 0, 1, 1, 1, 1, 0, 0, 1, 1, 1, 0, /* 32-47 */
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, /* 48-63 */
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, /* 64-79 */
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 1, 1, 1, /* 80-95 */
    1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, /* 96-111 */
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 0, /* 112-127 */
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, /* 128-143 */
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, /* 144-159 */
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, /* 160-175 */
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, /* 176-191 */
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, /* 192-207 */
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, /* 208-223 */
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, /* 224-239 */
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0  /* 240-255 */
};

/****
 *
 * functions
 *
 ****/

/****
 *
 * initialize parser
 *
 ****/

void initParser(parser_t *p, const struct tmpltr_s *ctx)
{
  XMEMSET(p, 0, sizeof(parser_t));
  p->ctx = ctx;
}

/****
 *
 * free field storage
 *
 ****/

void deInitParser(parser_t *p)
{
  if (p->template != NULL)
    XFREE(p->template);
  if (p->refs != NULL)
    XFREE(p->refs);
  if (p->field_buf != NULL)
    XFREE(p->field_buf);
}

/****
 *
 * make sure there is storage for the template and the fields of a line
 *
 * Each field uses one or more bytes of the line, or it is empty and between two
 * quotes. So there are not more fields than bytes. A field needs two characters
 * in the template. As a string it also needs a type and a NUL.
 *
 ****/

PRIVATE int needStorage(parser_t *p, size_t lineLen)
{
  size_t size = lineLen < 65536 ? 65536 : lineLen;

  if (p->template_size < 2 * lineLen + 8)
  {
    if (p->template != NULL)
      XFREE(p->template);
    p->template_size = 0;
    if ((p->template = (char *)XMALLOC(2 * size + 8)) == NULL)
      return FALSE;
    p->template_size = 2 * size + 8;
  }

  if (p->field_size < 3 * lineLen + 8)
  {
    if (p->field_buf != NULL)
      XFREE(p->field_buf);
    p->field_size = 0;
    if ((p->field_buf = (char *)XMALLOC(3 * size + 8)) == NULL)
      return FALSE;
    p->field_size = 3 * size + 8;
  }

  if (p->refs == NULL)
  {
    if ((p->refs = (fieldRef_t *)XMALLOC(FIRST_FIELDS * sizeof(fieldRef_t))) == NULL)
      return FALSE;
    p->refs_size = FIRST_FIELDS;
  }
  return TRUE;
}

/* make space for more fields, the ones that are there stay */
PRIVATE __attribute__((noinline)) int moreFields(parser_t *p)
{
  size_t count = (size_t)p->refs_size;
  fieldRef_t *refs = (fieldRef_t *)XMALLOC(2 * count * sizeof(fieldRef_t));

  if (refs == NULL)
  {
    p->out_of_memory = TRUE;
    return FALSE;
  }
  memcpy(refs, p->refs, count * sizeof(fieldRef_t));
  XFREE(p->refs);
  p->refs = refs;
  p->refs_size = (int)(2 * count);
  return TRUE;
}

/* remember where a field is, getParsedFieldPtr() makes the string */
PRIVATE inline void saveField(parser_t *p, int fieldNum, char type, int start, int len)
{
  p->refs[fieldNum].start = start;
  p->refs[fieldNum].len = len;
  p->refs[fieldNum].type = type;
}

/****
 *
 * IPv6 addresses
 *
 * The start of an address looks like a number, a time, a MAC address or a word,
 * and "::" is also used in names of programs. So the state machine goes on as
 * if there is no address, and this tracker gets the same bytes. If they are an
 * address, then it takes the place of the fields that were made from them.
 *
 * The tracker starts at the ":" after the first group, or at a "::". Times and
 * MAC addresses are much more frequent, so with two digits in each group it
 * starts when they do not look like one of these.
 *
 ****/

typedef struct {
  int start;       /* first byte of the address */
  int end;         /* first byte after it */
  int fieldPos;    /* what to go back to in the output */
  int templatePos;
  int inQuotes;
  int groups;      /* finished groups */
  int digits;      /* in this group or IPv4 part */
  int compressed;  /* there was a "::" */
  int doubled;     /* the last two bytes were "::" */
  unsigned int text; /* the last 4 digits of it, one in each byte */
  int dots;        /* the last part has the form of an IPv4 address */
  char separator;  /* the byte at "end" if the tracker is one byte after it */
} address_t;

PRIVATE inline int address_complete(const address_t *a, int groups)
{
  return a->compressed ? groups <= 7 : groups == 8;
}

/* value of a part of an IPv4 address, more than 255 if it is not one */
PRIVATE inline unsigned int address_part(const address_t *a)
{
  unsigned int value = 0;
  int i;

  if (a->digits < 1 || a->digits > 3)
    return 256;
  for (i = a->digits - 1; i >= 0; i--)
  {
    unsigned int digit = ((a->text >> (8 * i)) & 0xff) - '0';

    /* no leading zero, some programs read that as octal */
    if (digit > 9 || (digit == 0 && value == 0 && i > 0))
      return 256;
    value = value * 10 + digit;
  }
  return value;
}

/* what the tracker found */
#define ADDRESS_NEXT 0  /* needs the next byte */
#define ADDRESS_NONE 1  /* this is not an address */
#define ADDRESS_FOUND 2 /* the address ends before this byte, or one byte
                           earlier if that is a ":" or "." after it */

PRIVATE __attribute__((noinline)) int track_address(address_t *a, unsigned char c, int pos)
{
  int ends, complete;

  if (FAST_ISXDIGIT(c))
  {
    a->text = (a->text << 8) | c;
    a->doubled = FALSE;
    return ++a->digits <= 4 ? ADDRESS_NEXT : ADDRESS_NONE;
  }

  if (c == ':' && a->dots == 0 && (a->digits > 0 || !a->compressed))
  {
    if (a->digits > 0)
      a->groups++;
    else
      a->compressed = a->doubled = TRUE;
    a->digits = 0;
    return a->groups <= 8 ? ADDRESS_NEXT : ADDRESS_NONE;
  }

  if (c == '.' && a->dots < 3 && address_part(a) <= 255)
  {
    a->dots++;
    a->digits = 0;
    return ADDRESS_NEXT;
  }

  ends = c != '\0' && c != '_' && c != ':' && c < 128 && !FAST_ISALNUM(c);
  if (a->dots > 0 && c == ':')
    ends = TRUE;
  if (!ends)
    return ADDRESS_NONE;

  a->end = pos;
  if (a->dots == 3)
    complete = address_part(a) <= 255 && address_complete(a, a->groups + 2);
  else if (a->dots > 0)
  {
    /* the end of a sentence */
    a->end--;
    a->separator = '.';
    complete = a->dots == 1 && a->digits == 0 && address_complete(a, a->groups + 1);
  }
  else if (a->digits > 0)
    complete = address_complete(a, a->groups + 1);
  else if (a->doubled)
    /* "::" after one group can be a name, and alone it can be anything */
    complete = (a->groups > 1 || a->end - a->start == 6 || c == '/') && address_complete(a, a->groups);
  else
  {
    a->end--;
    a->separator = ':';
    complete = address_complete(a, a->groups);
  }
  return complete ? ADDRESS_FOUND : ADDRESS_NONE;
}

/* start after a "::", or after some groups that end with ":" */
PRIVATE inline void start_address(address_t *a, int start, int groups, int fieldPos, int templatePos,
                                  int inQuotes)
{
  a->start = start;
  a->fieldPos = fieldPos;
  a->templatePos = templatePos;
  a->inQuotes = inQuotes;
  a->groups = groups;
  a->digits = 0;
  a->dots = 0;
  a->text = 0;
  a->compressed = a->doubled = (groups == 0);
}

/****
 *
 * the state machine
 *
 * Each byte of the line is read one time, in order, and never again:
 *
 *  - READ_FAST() is the only access to the line and it always goes forward.
 *    READ() also gives the byte to the tracker for IPv6 addresses.
 *  - "c" is the last byte that was read. A state that cannot use it hands it
 *    on to the next state, it is not read again for that.
 *  - what is needed later (values of numbers, case of hex digits) is collected
 *    when the bytes go by
 *  - dates are not recognized by looking ahead. If the text stops to look like
 *    a date, then the state tells which fields went by, see time_failed.
 *
 * check_parser.c makes sure that it stays this way.
 *
 * Almost no line has the start of an IPv6 address, and a check for the tracker
 * after each byte costs time. So there are two versions of this function. The
 * first one has no tracker. When it needs one, it stops and the second version
 * goes on at the same place, with the same values and the same "c".
 *
 * Each label is a state. A state gets the first byte it has to examine in "c".
 *
 ****/

#ifndef PARSER_READ
#define PARSER_READ(line, pos) ((unsigned char)(line)[pos])
#endif

#define READ_FAST() (c = PARSER_READ(line, next), next++)
#define READ()                                                     \
  do                                                               \
  {                                                                \
    READ_FAST();                                                   \
    if (withTracker && tracking)                                   \
    {                                                              \
      int found = track_address(&address, c, HERE);                \
                                                                   \
      tracking = (found == ADDRESS_NEXT);                          \
      if (found == ADDRESS_FOUND)                                  \
        goto address_found;                                        \
    }                                                              \
  } while (0)

/* go over all characters that fit */
#define READ_WHILE(condition)  \
  do                           \
  {                            \
    while (withTracker && tracking && (condition)) \
      READ();                  \
    while (condition)          \
      READ_FAST();             \
  } while (0)
#define HERE (next - 1) /* position of c */
#define IS_ASCII(ch) ((ch) < 128)

/* needStorage() made the template large enough for all lines. This is only here
   to make sure that an error in a state cannot write after its end. */
#define NEED_TEMPLATE(count)                        \
  do                                                \
  {                                                 \
    if (templatePos > templateSize - 1 - (count))   \
      goto done;                                    \
  } while (0)

/* add one character to the template */
#define ADD_CHAR(ch)                      \
  do                                      \
  {                                       \
    NEED_TEMPLATE(1);                     \
    template[templatePos++] = (char)(ch); \
  } while (0)

/* Add a field and its place in the template. A field can be as long as the
   line, only its position is recorded. */
#define ADD_FIELD(fieldType, fieldStart, fieldLen)                 \
  do                                                               \
  {                                                                \
    NEED_TEMPLATE(2);                                              \
    saveField(p, fieldPos, (fieldType), (fieldStart), (fieldLen)); \
    template[templatePos++] = '%';                                 \
    template[templatePos++] = (fieldType);                         \
    fieldPos++;                                                    \
  } while (0)

/* the field ends before c */
#define END_FIELD(fieldType)                      \
  do                                              \
  {                                               \
    ADD_FIELD((fieldType), start, HERE - start);  \
    goto next_field;                              \
  } while (0)

/* An integer ends before a separator that was already read. The number state
   gave it to another state, because the text could go on as an address, a date
   or a number with a fraction. */
#define END_INTEGER(separator)                     \
  do                                               \
  {                                                \
    ADD_FIELD('d', start, HERE - 1 - start);       \
    ADD_CHAR(separator);                           \
    goto next_field;                               \
  } while (0)

/* TRUE if c cannot be a part of the field before it */
#define ENDS_FIELD() (string_table[c] != 1 && c != '"')

/* The tracker has to start here. "place" is a label for the second version. */
#define NEED_TRACKER(place)                              \
  do                                                     \
  {                                                      \
    if (!withTracker)                                    \
    {                                                    \
      *state = (scan_t){place, next, start, fieldPos, templatePos, inQuotes, first, hexCase, group, \
                        groupLen, dashes, number, isNumber, isHex, fieldEnd, len, c};               \
      return SCAN_NEEDS_TRACKER;                         \
    }                                                    \
  } while (0)

/* "xx:xx:x" goes on as something that is not a MAC address, c is not used yet */
#define TRACK_GROUPS(place)                                                      \
  do                                                                             \
  {                                                                              \
    if (!tracking && !dashes && isHex && (c == ':' || FAST_ISXDIGIT(c)))         \
    {                                                                            \
      NEED_TRACKER(place);                                                       \
      start_address(&address, start, group, fieldPos, templatePos, inQuotes);    \
      address.digits = groupLen;                                                 \
      tracking = (track_address(&address, c, HERE) == ADDRESS_NEXT);             \
    }                                                                            \
  } while (0)

#define CHECK_FIELD_COUNT()             \
  do                                    \
  {                                     \
    if (fieldPos >= p->refs_size && !moreFields(p)) \
      goto done;                        \
  } while (0)

/* "hh:mm:ss", sets matched to the number of characters that fit */
#define MATCH_TIME()                                                \
  do                                                                \
  {                                                                 \
    number = 0;                                                     \
    for (matched = 0; matched < 8; matched++)                       \
    {                                                               \
      if (matched == 2 || matched == 5 ? c != ':' : !FAST_ISDIGIT(c)) \
        break;                                                      \
      if (matched < 2)                                              \
        number = number * 10 + c - '0';                             \
      READ();                                                       \
    }                                                               \
  } while (0)

/* type of a field with one character */
PRIVATE inline char single_type(int first)
{
  return first == FIELD_TYPE_NUM_INT ? 'd' : first == FIELD_TYPE_NUM_HEX ? 'x' : 'c';
}

#define SCAN_NEEDS_TRACKER -1

/* where the second version goes on */
#define AT_FIRST_GROUP 1
#define AT_COLON 2
#define AT_BAD_GROUP 3
#define AT_GROUPS_END 4
#define AT_MAC_END 5

/* all values of the state machine */
typedef struct {
  int place, next, start, fieldPos, templatePos, inQuotes, first, hexCase, group;
  int groupLen, dashes, number, isNumber, isHex, fieldEnd, len;
  unsigned char c;
} scan_t;

PRIVATE inline __attribute__((always_inline)) int scanBytes(parser_t *p, const char *line, int lineLen,
                                                            scan_t *state, const int withTracker)
{
  char *template = p->template;
  const int templateSize = (int)p->template_size;
  unsigned char c;
  int next = 0;         /* position of the next byte to read */
  int start = 0;        /* first byte of the field */
  int fieldPos = 1;     /* 0 is where we store the template */
  int templatePos = 0;
  int inQuotes = FALSE;
  int first = 0;        /* what a BASE64 field starts with, FIELD_TYPE_ */
  int hexCase = 0;      /* 0=unset, 1=lower, 2=upper */
  int group = 0;        /* finished parts of an address */
  int groupLen = 0;     /* digits in this part */
  int dashes = FALSE;   /* there is a "-" between the parts */
  int number = 0;       /* value of the first digits of a field or part */
  int isNumber = FALSE; /* only digits in the field until now */
  int isHex = FALSE;    /* only hex digits in the first 4 characters */
  int fieldEnd = -1;    /* end of the last field, or of a ":" */
  int tracking = FALSE; /* the bytes can be an IPv6 address */
  address_t address;
  int len = 0, matched, day, dayLen;
  unsigned int month;

  if (withTracker)
  {
    next = state->next;
    start = state->start;
    fieldPos = state->fieldPos;
    templatePos = state->templatePos;
    inQuotes = state->inQuotes;
    first = state->first;
    hexCase = state->hexCase;
    group = state->group;
    groupLen = state->groupLen;
    dashes = state->dashes;
    number = state->number;
    isNumber = state->isNumber;
    isHex = state->isHex;
    fieldEnd = state->fieldEnd;
    len = state->len;
    c = state->c;
    switch (state->place)
    {
    case AT_FIRST_GROUP:
      goto first_group;
    case AT_COLON:
      goto colon;
    case AT_BAD_GROUP:
      goto bad_group;
    case AT_MAC_END:
      goto mac_end;
    default:
      goto groups_end;
    }
  }

  READ_FAST();
  if (c == '\0')
  {
    template[0] = '\0';
    p->template_len = 0;
    return 0;
  }

  /******************************************************************
   ****************************** SYSLOG DATE ***********************
   ******************************************************************/

  /* "Mmm dd hh:mm:ss" or "Mmm  d hh:mm:ss", only at the start of a line */
  if (month_table[c])
  {
    first = FAST_ISXDIGIT(c) ? FIELD_TYPE_NUM_HEX : FIELD_TYPE_CHAR;
    hexCase = 2;
    isHex = (first == FIELD_TYPE_NUM_HEX);

    month = c;
    READ();
    switch ((month << 8) | c)
    {
    case PACK2('J', 'a'): case PACK2('J', 'u'): case PACK2('F', 'e'):
    case PACK2('M', 'a'): case PACK2('A', 'p'): case PACK2('A', 'u'):
    case PACK2('S', 'e'): case PACK2('O', 'c'): case PACK2('N', 'o'):
    case PACK2('D', 'e'):
      break;
    default:
      goto field_start;
    }
    isHex = isHex && FAST_ISXDIGIT(c);
    month = (month << 8) | c;
    READ();
    switch ((month << 8) | c)
    {
    case PACK3('J', 'a', 'n'): case PACK3('F', 'e', 'b'): case PACK3('M', 'a', 'r'):
    case PACK3('A', 'p', 'r'): case PACK3('M', 'a', 'y'): case PACK3('J', 'u', 'n'):
    case PACK3('J', 'u', 'l'): case PACK3('A', 'u', 'g'): case PACK3('S', 'e', 'p'):
    case PACK3('O', 'c', 't'): case PACK3('N', 'o', 'v'): case PACK3('D', 'e', 'c'):
      break;
    default:
      goto field_start;
    }
    isHex = isHex && FAST_ISXDIGIT(c);
    READ();
    if (c != ' ')
      goto field_start;
    READ();
    day = 4;
    dayLen = 0;
    if (c == ' ')
    {
      day = 5;
      READ();
    }
    if (FAST_ISDIGIT(c))
    {
      number = c - '0';
      dayLen = 1;
      READ();
      if (day == 4 && FAST_ISDIGIT(c))
      {
        number = number * 10 + c - '0';
        dayLen = 2;
        READ();
      }
    }

    if (c != ' ' || day + dayLen != 6)
    {
      /* not a date, the name and maybe a number went by */
      ADD_FIELD('s', 0, 3);
      ADD_CHAR(' ');
      if (day == 5)
        ADD_CHAR(' ');
      if (dayLen == 0)
        goto undef;
      start = day;
      goto number_start;
    }

    READ();
    MATCH_TIME();
    if (matched == 8)
    {
      ADD_FIELD('D', 0, 15);
      goto next_field;
    }

    ADD_FIELD('s', 0, 3);
    ADD_CHAR(' ');
    if (day == 5)
      ADD_CHAR(' ');
    ADD_FIELD('d', day, dayLen);
    ADD_CHAR(' ');
    goto time_failed;
  }
  goto undef;

address_found:
  fieldPos = address.fieldPos;
  templatePos = address.templatePos;
  inQuotes = address.inQuotes;
  ADD_FIELD('I', address.start, address.end - address.start);
  if (address.end < HERE)
  {
    CHECK_FIELD_COUNT();
    ADD_CHAR(address.separator);
    goto undef;
  }

next_field:
  fieldEnd = HERE;
  if (c == '\0')
    goto done;
  CHECK_FIELD_COUNT();

undef:
  /******************************************************************
   ****************************** UNDEF *****************************
   ******************************************************************/

  /* between fields */
  while (separator_table[c])
  {
    ADD_CHAR(c);
    READ();
  }

  if (c == ':')
  {
    len = HERE;
    ADD_CHAR(c);
    READ();
  colon:
    if (c == ':' && !tracking && len != fieldEnd)
    {
      NEED_TRACKER(AT_COLON);
      /* "::" can start an address, but not directly after a field */
      start_address(&address, len, 0, fieldPos, templatePos - 1, inQuotes);
      tracking = TRUE;
      ADD_CHAR(c);
      READ();
    }
    fieldEnd = HERE;
    goto undef;
  }

  if (base64_table[c] == 1)
  {
    start = HERE;
    if (FAST_ISDIGIT(c))
    {
      number = c - '0';
      READ();
      goto number_start;
    }
    if (FAST_ISXDIGIT(c))
    {
      first = FIELD_TYPE_NUM_HEX;
      hexCase = (c >= 'a') ? 1 : 2;
      isHex = TRUE;
      isNumber = FALSE;
      READ();
      goto field_start;
    }
    first = FIELD_TYPE_CHAR;
    isNumber = FALSE;
    READ();
    goto base64;
  }

  switch (c)
  {
  case '\0':
    goto done;
  case '*':
  case '@':
  case '%':
  case '$':
  case '\\':
    start = HERE;
    READ();
    goto character;
  case '"':
    if (inQuotes)
    {
      /* something is really broke */
      inQuotes = FALSE;
      READ();
      goto undef;
    }
    ADD_CHAR(c);
    READ();
    if (p->ctx->greedy)
      goto undef;
    inQuotes = TRUE;
    start = HERE;
    goto string;
  default:
    if (!IS_ASCII(c))
    {
      start = HERE;
      READ();
      goto string;
    }
    /* a control character, ignore it for now */
    READ();
    goto undef;
  }

number_start:
  /******************************************************************
   ****************************** NUMBER ****************************
   ******************************************************************/

  /* The first digits were read, "number" is their value. It is needed if this
     is the first part of an IPv4 address, that has not more than 3 digits. */
  first = FIELD_TYPE_NUM_INT;
  isNumber = isHex = TRUE;

field_start:
  /* the first 4 characters tell if this can be an address */
  while (HERE - start < 4 && base64_table[c] == 1)
  {
    if (!FAST_ISDIGIT(c))
    {
      isNumber = FALSE;
      if (!FAST_ISXDIGIT(c))
        isHex = FALSE;
    }
    else if (isNumber)
      number = number * 10 + c - '0';
    READ();
  }

  /* the other digits of an integer */
  if (isNumber)
  {
    READ_WHILE(FAST_ISDIGIT(c));
    isNumber = (base64_table[c] != 1);
  }

base64:
  /******************************************************************
   ****************************** BASE64 ****************************
   ******************************************************************/

  /* Every field that starts with one of its characters is in this state until
     another character tells what it is */
  READ_WHILE(base64_table[c] == 1);
  len = HERE - start;

  if (c == '=')
  {
    /* padding, only if the field is then long enough */
    if ((len & 3) >= 2 && ((len + 3) & ~3) >= 16)
    {
      if (!isNumber || len < 16)
      {
        isNumber = FALSE;
        READ();
        if (((len + 1) & 3) != 0)
          goto base64;
        END_FIELD('b');
      }
    }
    END_FIELD(isNumber ? 'd' : len > 1 ? 's' : single_type(first));
  }

  if (!IS_ASCII(c))
  {
    /* a word with letters that are not ASCII */
    READ();
    goto string;
  }

  if (len >= 16 && !isNumber && ((len & 3) == 0 || c == '\0'))
    END_FIELD('b');

  if (first == FIELD_TYPE_CHAR && len > 1)
    goto string;

first_group:
  if (c == ':' && isHex && len <= 4 && len != 2 && first != FIELD_TYPE_CHAR && !tracking)
  {
    NEED_TRACKER(AT_FIRST_GROUP);
    start_address(&address, start, 1, fieldPos, templatePos, inQuotes);
    tracking = TRUE;
  }

  if (first == FIELD_TYPE_NUM_INT)
  {
    switch (c)
    {
    case '.':
      READ();
      if (len > 3 || number > 255)
        goto number_float;
      group = 1;
      groupLen = number = 0;
      goto ip4;
    case '-':
      if (len == 4 && HERE + 12 <= lineLen)
      {
        READ();
        goto date;
      }
      if (len == 2)
      {
        dashes = (c == '-');
        READ();
        hexCase = 0;
        goto mac_start;
      }
      break;
    case ':':
      if (len == 2)
      {
        dashes = (c == '-');
        READ();
        hexCase = 0;
        goto mac_start;
      }
      if (len == 4)
      {
        READ();
        goto ip6;
      }
      break;
    case '@':
    case '\\':
      READ();
      goto string;
    default:
      break;
    }
  }
  else if (first == FIELD_TYPE_NUM_HEX && (c == ':' || c == '-'))
  {
    if (len == 2)
    {
      dashes = (c == '-');
      READ();
      goto mac_start;
    }
    END_FIELD('x');
  }
  END_FIELD(isNumber ? 'd' : len > 1 ? 's' : single_type(first));

string:
  /******************************************************************
   ****************************** STRING ****************************
   ******************************************************************/

  if (inQuotes)
    READ_WHILE(string_table[c]);
  else
    READ_WHILE(string_table[c] == 1);

  if (c == '"')
  {
    if (!inQuotes && !p->ctx->greedy)
    {
      /* at the start */
      inQuotes = TRUE;
      READ();
      goto string;
    }
    NEED_TEMPLATE(3);
    ADD_FIELD('s', start, HERE - start);
    ADD_CHAR(c);
    inQuotes = FALSE;
    READ();
    goto next_field;
  }
  if (c == '\0' && HERE == start)
    goto done;
  END_FIELD('s');

character:
  /******************************************************************
   ****************************** CHAR ******************************
   ******************************************************************/

  if (FAST_ISALNUM(c) || !IS_ASCII(c) || c == '/' || c == '@' || c == '\\' || c == '-' ||
      c == ':' || c == '*' || (inQuotes && (c == ' ' || c == '=')))
  {
    READ();
    goto string;
  }
  if (c == '\0')
    goto string;
  END_FIELD('c');

number_float:
  /******************************************************************
   ****************************** NUM FLOAT *************************
   ******************************************************************/

  while (FAST_ISDIGIT(c))
    READ();
  if (FAST_ISALPHA(c) || !IS_ASCII(c) || c == '@' || c == '\\' || c == '.' || c == ':' || c == '-' ||
      (inQuotes && c == ' '))
  {
    READ();
    goto string;
  }
  if (c == '\0')
    goto string;
  /* a period with no digits after it, for example at the end of a sentence */
  if (isNumber && HERE - 1 - start == len)
    END_INTEGER('.');
  END_FIELD('f');

ip4:
  /******************************************************************
   ****************************** IPv4 ******************************
   ******************************************************************/

  for (;;)
  {
    if (FAST_ISDIGIT(c))
    {
      if (++groupLen <= 3)
        number = number * 10 + c - '0';
    }
    else if (c == '.')
    {
      if (group == 3 || groupLen == 0 || groupLen > 3 || number > 255)
      {
        READ();
        goto string;
      }
      group++;
      groupLen = number = 0;
    }
    else
      break;
    READ();
  }
  if (c == '\0')
    goto string;
  if (group == 1 && groupLen == 0 && isNumber)
    END_INTEGER('.');
  if (group == 1)
    END_FIELD('f');
  if (group == 3 && groupLen > 0 && groupLen <= 3 && number <= 255)
    END_FIELD('i');
  goto string;

mac_start:
  group = 1;
  groupLen = 0;

mac:
  /******************************************************************
   ****************************** MAC ADDR **************************
   ******************************************************************/

  /* xx:xx:xx:xx:xx:xx or xx-xx-xx-xx-xx-xx, all letters have the same case */
  for (;;)
  {
    if (FAST_ISXDIGIT(c) && groupLen < 2)
    {
      if (FAST_ISALPHA(c))
      {
        len = (c >= 'a') ? 1 : 2;
        if (hexCase != 0 && hexCase != len)
          goto bad_group;
        hexCase = len;
      }
      groupLen++;
    }
    else if (group < 5 && (c == ':' || c == '-'))
    {
      if (groupLen != 2)
        goto bad_group;
      dashes = dashes || c == '-';
      group++;
      groupLen = 0;
    }
    else
      break;
    READ();
  }
  if (group == 5 && groupLen == 2 && c != '\0')
  {
    /* these can also be the first 6 groups of an IPv6 address */
mac_end:
    TRACK_GROUPS(AT_MAC_END);
    END_FIELD('m');
  }

groups_end:
  TRACK_GROUPS(AT_GROUPS_END);
  if (group == 1 && groupLen == 0 && isNumber && ENDS_FIELD())
    END_INTEGER(dashes ? '-' : ':');
  goto string;

bad_group:
  TRACK_GROUPS(AT_BAD_GROUP);
  READ();
  goto string;

ip6:
  /******************************************************************
   ****************************** IPv6 ******************************
   ******************************************************************/

  /* a number with 4 digits, then ":". The tracker finds the addresses, this is
     for everything else that looks like the start of one. */
  group = 1;
  groupLen = 0;
  for (;;)
  {
    if (FAST_ISXDIGIT(c) && groupLen < 4)
      groupLen++;
    else if (c == ':' && group < 8)
    {
      if (groupLen == 0)
      {
        READ();
        goto string;
      }
      group++;
      groupLen = 0;
    }
    else
      break;
    READ();
  }
  if (group == 1 && groupLen == 0 && isNumber && ENDS_FIELD())
    END_INTEGER(':');
  goto string;

date:
  /******************************************************************
   ****************************** DATE/TIME *************************
   ******************************************************************/

  /* 2020-12-14 00:14:59.912, the year and the first "-" were read. Until the
     space all of it can also be a string. */
  for (matched = 0; matched < 5; matched++)
  {
    if (matched == 2 ? c != '-' : !FAST_ISDIGIT(c))
    {
      if (matched == 0 && isNumber && ENDS_FIELD())
        END_INTEGER('-');
      goto string;
    }
    READ();
  }
  if (c != ' ')
    goto string;
  READ();
  MATCH_TIME();

  if (matched == 8)
  {
    if (FAST_ISDIGIT(c))
    {
      /* too many digits in seconds, must be a string */
      READ();
      goto string;
    }
    if (c == '.')
    {
      do
        READ();
      while (FAST_ISDIGIT(c));
    }
    END_FIELD('t');
  }
  if (inQuotes)
    goto string;

  /* the date is a string, then came a space */
  ADD_FIELD('s', start, 10);
  CHECK_FIELD_COUNT();
  ADD_CHAR(' ');

time_failed:
  /* go on in the state that these bytes lead to without a date: nothing,
     a number, or a MAC address (hh:, hh:m, hh:mm, hh:mm:, hh:mm:s) */
  if (matched == 0)
    goto undef;
  start = HERE - matched;
  if (matched <= 2)
    goto number_start;
  hexCase = 0;
  dashes = FALSE;
  isHex = isNumber = TRUE;
  group = matched < 6 ? 1 : 2;
  groupLen = matched - 3 * group;
  goto mac;

done:
  template[templatePos] = '\0';
  p->template_len = templatePos;
  return fieldPos;
}

PRIVATE __attribute__((noinline)) int scanTracked(parser_t *p, const char *line, int lineLen, scan_t *state)
{
  return scanBytes(p, line, lineLen, state, TRUE);
}

PRIVATE int scanLine(parser_t *p, const char *line, int lineLen)
{
  scan_t state = {0};
  int fields = scanBytes(p, line, lineLen, &state, FALSE);

  return fields == SCAN_NEEDS_TRACKER ? scanTracked(p, line, lineLen, &state) : fields;
}

#undef READ
#undef READ_FAST
#undef READ_WHILE
#undef HERE

/****
 *
 * parse a line, see scanLine()
 *
 * lineLen does not count the NUL at the end, and there must be no other NUL.
 * The fields point into the line, it must not change until they are not needed.
 *
 ****/

int parseLine(parser_t *p, const char *line, size_t lineLen)
{
  if (lineLen > MAX_PARSE_LEN + 1 || !needStorage(p, lineLen))
  {
    p->out_of_memory = TRUE;
    tmpltrLog(p->ctx, TMPLTR_LOG_ERROR, "Unable to allocate memory for string");
    return (0);
  }
  p->line = line;
  p->count = scanLine(p, line, (int)lineLen);
  return p->count;
}

/****
 *
 * Get a parsed field
 *
 * PARAMETERS:
 *   fieldNum - Index of field to retrieve (0 = template)
 *
 * RETURNS:
 *   Pointer to the type character that is followed by the field
 *   NULL if field doesn't exist
 *
 * The string is made here, most lines do not need their fields. It is valid
 * until the next line is parsed. Fields do not share storage.
 *
 ****/
const char *getParsedFieldPtr(const parser_t *p, const unsigned int fieldNum)
{
  const fieldRef_t *ref;
  char *field;

  if (p->count < 1 || fieldNum >= (unsigned int)p->count)
    return NULL;
  if (fieldNum == 0)
    return p->template;

  ref = &p->refs[fieldNum];
  field = p->field_buf + ref->start + 2 * (size_t)(fieldNum - 1);
  field[0] = ref->type;
  memcpy(field + 1, p->line + ref->start, (size_t)ref->len);
  field[ref->len + 1] = '\0';
  return field;
}
