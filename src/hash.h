/*****
 *
 * Description: Hash Function Headers
 *
 * Copyright (c) 2009-2025, Ron Dilley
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

#ifndef HASH_DOT_H
#define HASH_DOT_H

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

#include "mem.h"
#include "context.h"
#include "../include/common.h"
#include <stdint.h>

/****
 *
 * typedefs and enums
 *
 ****/

struct hashRec_s
{
  char *keyString;
  int keyLen;
  uint32_t hashValue;    /* FNV-1a, for the output order */
  void *data;
  struct hashRec_s *next;  /* For linked list in buckets */
};

/* Memory pool for hash records */
struct hashRecPool_s
{
  struct hashRec_s *records;
  size_t capacity;
  size_t used;
  struct hashRecPool_s *next;
};

/* entry of the lookup index */
struct hashIndex_s
{
  uint64_t hash;
  struct hashRec_s *record; /* NULL if the entry is free */
};

/****
 *
 * Records are in two structures. The buckets give the order of the output, it
 * depends only on the keys and stays the same from run to run. The index finds
 * a record. It uses a hash with a random key, so that log data cannot be made
 * to collide and slow down the lookup.
 *
 ****/

struct hash_s
{
  uint32_t size;
  uint32_t totalRecords;
  uint8_t primeOff;
  struct hashRec_s **buckets;      /* Output order, uses FNV-1a */
  struct hashIndex_s *index;       /* Lookup, uses keyedHash() */
  size_t indexSize;                /* Power of 2, always more than half free */
  uint64_t key[2];
  struct hashRecPool_s *pools;     /* Memory pools for records */
  const struct tmpltr_s *ctx;      /* For messages */
};

/****
 *
 * function prototypes
 *
 ****/

uint32_t fnv1aHash(const char *keyString, int keyLen);
void newHashKey(uint64_t key[2]);
uint64_t keyedHash(const uint64_t key[2], const char *data, size_t len);
struct hash_s *initHash(uint32_t hashSize, const struct tmpltr_s *ctx);
void freeHash(struct hash_s *hash);

struct hashRec_s *addUniqueHashRec(struct hash_s *hash, const char *keyString, int keyLen, void *data);

struct hashRec_s *getHashRecord(struct hash_s *hash, const char *keyString, int keyLen);

struct hash_s *dyGrowHash(struct hash_s *oldHash);

int traverseHash(const struct hash_s *hash, int (*fn)(const struct hashRec_s *hashRec, void *arg), void *arg);

#endif /* end of HASH_DOT_H */
