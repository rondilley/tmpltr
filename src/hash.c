/*****
 *
 * Description: Optimized Hash Table Implementation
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
 * includes
 *
 ****/

#include "hash.h"
#include "mem.h"
#include <stdint.h>
#ifdef HAVE_SYS_RANDOM_H
#include <sys/random.h>
#endif

/****
 *
 * local variables
 *
 ****/

/* Prime numbers for hash table sizing */
static const size_t hashPrimes[] = {
    53, 97, 193, 389, 769, 1543, 3079,
    6151, 12289, 24593, 49157, 98317, 196613, 393241,
    786433, 1572869, 3145739, 6291469, 12582917, 25165843, 50331653,
    100663319, 201326611, 402653189, 805306457, 1610612741, 0
};

/* FNV-1a hash constants */
#define FNV_OFFSET_BASIS 2166136261U
#define FNV_PRIME 16777619U

/* Initial number of index entries, must be a power of 2 */
#define INDEX_SIZE 1024

/* Memory pool constants */
#define POOL_SIZE 1024

/****
 *
 * Memory pool management
 *
 ****/

static struct hashRec_s *allocHashRecord(struct hash_s *hash)
{
  struct hashRecPool_s *pool = hash->pools;
  struct hashRec_s *record;
  
  /* Find pool with available space */
  while (pool && pool->used >= pool->capacity) {
    pool = pool->next;
  }
  
  /* Create new pool if needed */
  if (!pool) {
    if ((pool = (struct hashRecPool_s *)XMALLOC(sizeof(struct hashRecPool_s))) == NULL)
      return NULL;
      
    if ((pool->records = (struct hashRec_s *)XMALLOC(sizeof(struct hashRec_s) * POOL_SIZE)) == NULL) {
      XFREE(pool);
      return NULL;
    }
    
    pool->capacity = POOL_SIZE;
    pool->used = 0;
    pool->next = hash->pools;
    hash->pools = pool;
  }
  
  /* Return next available record */
  record = &pool->records[pool->used++];
  XMEMSET(record, 0, sizeof(struct hashRec_s));
  return record;
}

static void freePools(struct hash_s *hash)
{
  struct hashRecPool_s *pool = hash->pools;
  struct hashRecPool_s *next;
  
  while (pool) {
    next = pool->next;
    if (pool->records)
      XFREE(pool->records);
    XFREE(pool);
    pool = next;
  }
  hash->pools = NULL;
}

/****
 *
 * FNV-1a hash function
 *
 ****/

uint32_t fnv1aHash(const char *keyString, int keyLen)
{
  uint32_t hash = FNV_OFFSET_BASIS;
  int i;
  
  for (i = 0; i < keyLen; i++) {
    hash ^= (uint8_t)keyString[i];
    hash *= FNV_PRIME;
  }
  
  return hash;
}

/****
 *
 * Make a random key for keyedHash()
 *
 ****/

void newHashKey(uint64_t key[2])
{
#ifdef _WIN32
  if (win32Random(key, 2 * sizeof(uint64_t)))
    return;
#else
  ssize_t ret;
  int fd;

#ifdef HAVE_GETENTROPY
  if (getentropy(key, 2 * sizeof(uint64_t)) == 0)
    return;
#endif

  if ((fd = open("/dev/urandom", O_RDONLY)) != -1)
  {
    do
    {
      ret = read(fd, key, 2 * sizeof(uint64_t));
    } while (ret < 0 && errno == EINTR);
    close(fd);
    if (ret == (ssize_t)(2 * sizeof(uint64_t)))
      return;
  }
#endif

  /* not a good key, but better than one that is known */
  key[0] = (uint64_t)time(NULL) ^ ((uint64_t)getpid() << 32);
  key[1] = (uint64_t)(uintptr_t)key ^ ((uint64_t)clock() << 40);
}

/****
 *
 * SipHash-1-3, a fast hash that cannot be predicted without the key
 *
 ****/

#define ROTL64(x, b) (((x) << (b)) | ((x) >> (64 - (b))))
#define SIPROUND          \
  do                      \
  {                       \
    v0 += v1;             \
    v1 = ROTL64(v1, 13);  \
    v1 ^= v0;             \
    v0 = ROTL64(v0, 32);  \
    v2 += v3;             \
    v3 = ROTL64(v3, 16);  \
    v3 ^= v2;             \
    v0 += v3;             \
    v3 = ROTL64(v3, 21);  \
    v3 ^= v0;             \
    v2 += v1;             \
    v1 = ROTL64(v1, 17);  \
    v1 ^= v2;             \
    v2 = ROTL64(v2, 32);  \
  } while (0)

uint64_t keyedHash(const uint64_t key[2], const char *data, size_t len)
{
  uint64_t v0 = key[0] ^ 0x736f6d6570736575ULL;
  uint64_t v1 = key[1] ^ 0x646f72616e646f6dULL;
  uint64_t v2 = key[0] ^ 0x6c7967656e657261ULL;
  uint64_t v3 = key[1] ^ 0x7465646279746573ULL;
  uint64_t block, last = (uint64_t)len << 56;
  size_t i;

  /* the byte order does not matter, hashes stay inside of the process */
  for (i = len / 8; i > 0; i--, data += 8)
  {
    memcpy(&block, data, 8);
    v3 ^= block;
    SIPROUND;
    v0 ^= block;
  }
  for (i = 0; i < (len & 7); i++)
    last |= (uint64_t)(unsigned char)data[i] << (8 * i);

  v3 ^= last;
  SIPROUND;
  v0 ^= last;
  v2 ^= 0xff;
  SIPROUND;
  SIPROUND;
  SIPROUND;
  return v0 ^ v1 ^ v2 ^ v3;
}

/****
 *
 * Lookup index
 *
 ****/

/* returns the entry of a key, or the free entry where it belongs */
static struct hashIndex_s *findEntry(const struct hash_s *hash, uint64_t value, const char *keyString, int keyLen)
{
  size_t mask = hash->indexSize - 1;
  size_t i = (size_t)value & mask;
  struct hashIndex_s *entry;

  while ((entry = &hash->index[i])->record != NULL)
  {
    if (entry->hash == value && entry->record->keyLen == keyLen &&
        memcmp(entry->record->keyString, keyString, (size_t)keyLen) == 0)
      break;
    i = (i + 1) & mask;
  }
  return entry;
}

static int growIndex(struct hash_s *hash)
{
  size_t size = hash->indexSize * 2;
  size_t i, j;
  struct hashIndex_s *index;

  if (size > SIZE_MAX / sizeof(struct hashIndex_s) ||
      (index = (struct hashIndex_s *)XMALLOC(size * sizeof(struct hashIndex_s))) == NULL)
    return FALSE;

  for (i = 0; i < hash->indexSize; i++)
  {
    if (hash->index[i].record == NULL)
      continue;
    for (j = (size_t)hash->index[i].hash & (size - 1); index[j].record != NULL; j = (j + 1) & (size - 1))
      ;
    index[j] = hash->index[i];
  }
  XFREE(hash->index);
  hash->index = index;
  hash->indexSize = size;
  return TRUE;
}

/****
 *
 * Initialize hash table
 *
 ****/

struct hash_s *initHash(uint32_t hashSize, const struct tmpltr_s *ctx)
{
  struct hash_s *tmpHash;
  int i;
  
  if ((tmpHash = (struct hash_s *)XMALLOC(sizeof(struct hash_s))) == NULL) {
    tmpltrLog(ctx, TMPLTR_LOG_ERROR, "Unable to allocate hash");
    return NULL;
  }
  XMEMSET(tmpHash, 0, sizeof(struct hash_s));
  
  /* Pick a good prime hash size */
  for (i = 0; ((hashSize > hashPrimes[i]) && (hashPrimes[i] > 0)); i++)
    ;
  
  if (hashPrimes[i] == 0) {
    tmpltrLog(ctx, TMPLTR_LOG_ERROR, "Hash size too large");
    XFREE(tmpHash);
    return NULL;
  }
  
  tmpHash->primeOff = i;
  tmpHash->size = hashPrimes[i];
  
  /* Allocate bucket array */
  if ((tmpHash->buckets = (struct hashRec_s **)XMALLOC(
           sizeof(struct hashRec_s *) * tmpHash->size)) == NULL) {
    tmpltrLog(ctx, TMPLTR_LOG_ERROR, "Unable to allocate hash buckets");
    XFREE(tmpHash);
    return NULL;
  }

  /* Allocate lookup index */
  if ((tmpHash->index = (struct hashIndex_s *)XMALLOC(sizeof(struct hashIndex_s) * INDEX_SIZE)) == NULL) {
    tmpltrLog(ctx, TMPLTR_LOG_ERROR, "Unable to allocate hash index");
    XFREE(tmpHash->buckets);
    XFREE(tmpHash);
    return NULL;
  }
  tmpHash->indexSize = INDEX_SIZE;
  newHashKey(tmpHash->key);
  
  tmpHash->ctx = ctx;
  tmpHash->pools = NULL;
  
#ifdef DEBUG
  if (tmpHash->ctx->debug >= 4)
    tmpltrDebug(tmpHash->ctx, "DEBUG - Hash initialized [%u]\n", tmpHash->size);
#endif
  
  return tmpHash;
}

/****
 *
 * Free hash table
 *
 ****/

void freeHash(struct hash_s *hash)
{
  uint32_t key;
  struct hashRec_s *record, *next;
  
  if (hash == NULL)
    return;
    
  /* Free bucket chains and key strings */
  if (hash->buckets != NULL) {
    for (key = 0; key < hash->size; key++) {
      record = hash->buckets[key];
      while (record) {
        next = record->next;
        if (record->keyString)
          XFREE(record->keyString);
        record = next;
      }
    }
    XFREE(hash->buckets);
  }
  
  if (hash->index != NULL)
    XFREE(hash->index);

  /* Free memory pools */
  freePools(hash);
  
  XFREE(hash);
}

/****
 *
 * Add unique record to hash
 *
 ****/

struct hashRec_s *addUniqueHashRec(struct hash_s *hash, const char *keyString, int keyLen, void *data)
{
  uint64_t value;
  uint32_t bucket;
  struct hashRec_s *newRecord;
  struct hashIndex_s *entry;
  
  if (!hash || !keyString)
    return NULL;
    
  if (keyLen == 0)
    keyLen = strlen(keyString) + 1;
    
  /* Check for existing record */
  value = keyedHash(hash->key, keyString, (size_t)keyLen);
  if (findEntry(hash, value, keyString, keyLen)->record != NULL)
    return NULL; /* Duplicate */
  
  /* The index must have free entries or a lookup does not end */
  if (((size_t)hash->totalRecords + 1) * 2 > hash->indexSize && !growIndex(hash)) {
    tmpltrLog(hash->ctx, TMPLTR_LOG_ERROR, "Unable to grow hash index");
    return NULL;
  }
  entry = findEntry(hash, value, keyString, keyLen);
  
  /* Allocate new record from pool */
  if ((newRecord = allocHashRecord(hash)) == NULL) {
    tmpltrLog(hash->ctx, TMPLTR_LOG_ERROR, "Unable to allocate hash record");
    return NULL;
  }
  
  /* Allocate and copy key string */
  if ((newRecord->keyString = (char *)XMALLOC((size_t)keyLen)) == NULL) {
    tmpltrLog(hash->ctx, TMPLTR_LOG_ERROR, "Unable to allocate key string");
    return NULL;
  }
  memcpy(newRecord->keyString, keyString, (size_t)keyLen);
  
  /* Initialize record */
  newRecord->keyLen = keyLen;
  newRecord->hashValue = fnv1aHash(keyString, keyLen);
  newRecord->data = data;
  
  /* Add to front of bucket chain, the chain is not searched */
  bucket = newRecord->hashValue % hash->size;
  newRecord->next = hash->buckets[bucket];
  hash->buckets[bucket] = newRecord;
  
  entry->hash = value;
  entry->record = newRecord;
  hash->totalRecords++;
    
#ifdef DEBUG
  if (hash->ctx->debug >= 4)
    tmpltrDebug(hash->ctx, "DEBUG - Added hash record [bucket:%u, total:%u]\n",
           bucket, hash->totalRecords);
#endif
  
  return newRecord;
}

/****
 *
 * Get hash record
 *
 ****/

struct hashRec_s *getHashRecord(struct hash_s *hash, const char *keyString, int keyLen)
{
  if (!hash || !keyString)
    return NULL;
    
  if (keyLen == 0)
    keyLen = strlen(keyString) + 1;
    
  return findEntry(hash, keyedHash(hash->key, keyString, (size_t)keyLen), keyString, keyLen)->record;
}

/****
 *
 * Traverse hash table
 *
 ****/

int traverseHash(const struct hash_s *hash, int (*fn)(const struct hashRec_s *hashRec, void *arg), void *arg)
{
  uint32_t bucket;
  struct hashRec_s *record;
  
  
  if (!hash || !fn)
    return FAILED;
    
#ifdef DEBUG
  if (hash->ctx->debug >= 3)
    tmpltrDebug(hash->ctx, "DEBUG - Traversing hash table\n");
#endif
  
  /* Traverse all buckets and their chains */
  for (bucket = 0; bucket < hash->size; bucket++) {
    record = hash->buckets[bucket];
    while (record) {
      if (fn(record, arg))
        return FAILED;
      record = record->next;
    }
  }
  
  return TRUE;
}

/****
 *
 * Grow hash table dynamically
 *
 ****/

struct hash_s *dyGrowHash(struct hash_s *hash)
{
  uint32_t bucket, newBucket, newSize;
  struct hashRec_s **buckets;
  struct hashRec_s *record, *next;
  
  if (!hash || hash->primeOff >= (sizeof(hashPrimes)/sizeof(hashPrimes[0]) - 2))
    return hash;
    
  /* Without memory the hash still works, only the chains get longer */
  newSize = (uint32_t)hashPrimes[hash->primeOff + 1];
  if ((buckets = (struct hashRec_s **)XMALLOC(sizeof(struct hashRec_s *) * newSize)) == NULL) {
    tmpltrLog(hash->ctx, TMPLTR_LOG_ERROR, "Unable to allocate new hash");
    return hash;
  }
  
  /* Move all records */
  for (bucket = 0; bucket < hash->size; bucket++) {
    for (record = hash->buckets[bucket]; record; record = next) {
      next = record->next;
      newBucket = record->hashValue % newSize;
      record->next = buckets[newBucket];
      buckets[newBucket] = record;
    }
  }
  
#ifdef DEBUG
  if (hash->ctx->debug >= 2)
    tmpltrDebug(hash->ctx, "DEBUG - Grew hash from %u to %u buckets\n", hash->size, newSize);
#endif
  
  XFREE(hash->buckets);
  hash->buckets = buckets;
  hash->size = newSize;
  hash->primeOff++;
  
  return hash;
}
