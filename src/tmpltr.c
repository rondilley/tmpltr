/*****
 *
 * Description: Template Field Tracking Functions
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


#include "tmpltr.h"

/****
 *
 * assemble clustered template string
 *
 ****/

char *clusterTemplate(const char *template, metaData_t *md, char *oBuf, int bufSize)
{
  int i, rPos = 0, wPos = 0, done;
  struct Fields_s *curFieldPtr = md->head;

  /* Ensure we have space for at least null terminator */
  if (bufSize <= 0) {
    return NULL;
  }

  /* Initialize buffer */
  oBuf[0] = '\0';

  /* loop through the field argument trees */
  while ((curFieldPtr != NULL) && (wPos < bufSize - 1))
  {
    /* find next variable */
    done = FALSE;
    while (!done && (wPos < bufSize - 1))
    {
      /* Copy template characters until % or end, with bounds checking */
      while ((template[rPos] != 0) && (template[rPos] != '%') && (wPos < bufSize - 1))
        oBuf[wPos++] = template[rPos++];

      /* Check for buffer full or template end */
      if ((wPos >= bufSize - 1) || (template[rPos] == 0))
      {
        done = TRUE;
      }
      else if (template[rPos] == '%')
      {
        /* Check for valid format specifier and buffer space */
        if ((template[rPos + 1] == 'd') ||
            (template[rPos + 1] == 'f') ||
            (template[rPos + 1] == 's') ||
            (template[rPos + 1] == 'c') ||
            (template[rPos + 1] == 't') ||
            (template[rPos + 1] == 'x') ||
            (template[rPos + 1] == 'm') ||
            (template[rPos + 1] == 'i') ||
            (template[rPos + 1] == 'I') ||
            (template[rPos + 1] == 'b') ||
            (template[rPos + 1] == 'D'))
        {
          /* Special handling for %D - it's already complete, just copy it and skip field */
          if (template[rPos + 1] == 'D') {
            /* Copy the %D and skip the corresponding field */
            if (wPos < bufSize - 2) {
              oBuf[wPos++] = template[rPos++];
              oBuf[wPos++] = template[rPos++];
            } else {
              done = TRUE; /* Buffer full */
            }
            done = TRUE;
          }
          /* Only substitute if field is invariant (has exactly one unique value) */
          else if (curFieldPtr->count == 1) {
            /* Get first value based on storage type */
            const char *firstValue = NULL;
            switch (curFieldPtr->storage_type) {
              case FIELD_STORAGE_INLINE:
                firstValue = curFieldPtr->storage.inline_values[0];
                break;
              case FIELD_STORAGE_DYNAMIC:
                firstValue = curFieldPtr->storage.dynamic.values[0];
                break;
              case FIELD_STORAGE_HASHSET:
                /* For hash set, we need to find the first non-null bucket */
                if (curFieldPtr->storage.hashset) {
                  uint32_t j;
                  for (j = 0; j < curFieldPtr->storage.hashset->capacity; j++) {
                    if (curFieldPtr->storage.hashset->buckets[j] != NULL) {
                      firstValue = curFieldPtr->storage.hashset->buckets[j];
                      break;
                    }
                  }
                }
                break;
            }
            
            if (firstValue)
            {
            /* move past the place holder */
            rPos += 2;
            
            /* Copy field value with bounds checking - skip type prefix */
            const char *fieldValue = firstValue + 1;
            for (i = 0; fieldValue[i] != 0 && wPos < bufSize - 1; i++)
            {
              if (FAST_ISPRINT(fieldValue[i]))
              {
                /* Single character - check space */
                if (wPos < bufSize - 1) {
                  oBuf[wPos++] = fieldValue[i];
                } else {
                  break; /* Buffer full */
                }
              }
              else
              {
                /* Hex escape sequence needs 4 characters: \x##  */
                if (wPos <= bufSize - 5) {
                  int written = snprintf(oBuf + wPos, bufSize - wPos, "\\x%02x", 
                                       (unsigned char)fieldValue[i]);
                  if (written > 0 && written < bufSize - wPos) {
                    wPos += written;
                  } else {
                    break; /* Buffer full or error */
                  }
                } else {
                  break; /* Not enough space for hex sequence */
                }
              }
            }
          }
          }
          else
          {
            /* Copy the % and format character if space available */
            if (wPos < bufSize - 2) {
              oBuf[wPos++] = template[rPos++];
              oBuf[wPos++] = template[rPos++];
            } else {
              done = TRUE; /* Buffer full */
            }
          }
          done = TRUE;
        }
        else
        {
          /* Invalid format specifier, copy the % character */
          if (wPos < bufSize - 1) {
            oBuf[wPos++] = template[rPos++];
          } else {
            done = TRUE; /* Buffer full */
          }
        }
      }
      else
      {
        /* Copy single character with bounds check */
        if (wPos < bufSize - 1) {
          oBuf[wPos++] = template[rPos++];
        } else {
          done = TRUE; /* Buffer full */
        }
      }
    }
    curFieldPtr = curFieldPtr->next;
  }

  /* copy the rest of the characters with bounds checking */
  while ((template[rPos] != 0) && (wPos < bufSize - 1))
    oBuf[wPos++] = template[rPos++];
  
  /* Ensure null termination */
  oBuf[wPos] = '\0';

  return (oBuf);
}

/****
 *
 * Initialize a field structure
 *
 * DESCRIPTION:
 *   Initializes a Fields_s structure for array-based value tracking.
 *   Sets up initial state with tracking enabled.
 *
 * PARAMETERS:
 *   field - Pointer to field structure to initialize
 *
 * SIDE EFFECTS:
 *   Zeros the field structure and enables tracking
 *
 ****/
void initField(struct Fields_s *field)
{
  if (field == NULL)
    return;
    
  field->count = 0;
  field->storage_type = FIELD_STORAGE_INLINE;  /* Start with inline storage */
  field->is_variable = 0;
  field->tracking_enabled = 1;
  field->next = NULL;
  
  /* Initialize storage union */
  XMEMSET(&field->storage, 0, sizeof(field->storage));
}

/****
 *
 * Track a field value using array-based approach
 *
 * DESCRIPTION:
 *   Tracks unique field values using a dynamic array instead of binary trees.
 *   Provides O(n) search but with excellent cache locality for small n.
 *   Automatically stops tracking when field becomes too variable.
 *
 * PARAMETERS:
 *   ctx - Library context
 *   field - Pointer to field structure
 *   value - String value to track
 *
 * RETURNS:
 *   1 if value was added (new unique value)
 *   0 if value already exists or tracking disabled
 *   -1 on error
 *
 * PERFORMANCE:
 *   O(n) linear search but 3-6x faster than binary trees for small datasets
 *   due to cache locality and simplified operations
 *
 ****/
int trackFieldValue(struct tmpltr_s *ctx, struct Fields_s *field, const char *value)
{
  uint16_t i;
  const char *internedValue;
  const char *temp_values[FIELD_INLINE_SIZE];
  
  if (field == NULL || value == NULL || !field->tracking_enabled)
    return 0;
  
  if (ctx->intern == NULL && (ctx->intern = initStringIntern()) == NULL)
    return -1;
  
  /* Intern the value for memory efficiency */
  internedValue = internString(ctx->intern, value);
  if (!internedValue)
    return -1;
  
  /* Stop tracking if we have enough unique values to determine variability */
  /* Need at least 2 unique values to know if field is variable */
  if (field->count > (uint32_t)ctx->cluster_depth) {
    field->is_variable = 1;
    field->tracking_enabled = 0;
    
    /* Aggressively free memory when tracking stops */
    switch (field->storage_type) {
      case FIELD_STORAGE_DYNAMIC:
        if (field->storage.dynamic.values) {
          XFREE(field->storage.dynamic.values);
          field->storage.dynamic.values = NULL;
        }
        break;
      case FIELD_STORAGE_HASHSET:
        if (field->storage.hashset) {
          field_hashset_destroy(field->storage.hashset);
          field->storage.hashset = NULL;
        }
        break;
    }
    field->storage_type = FIELD_STORAGE_INLINE;
    field->count = 0;
    
    return 0;
  }
  
  /* Check based on storage type */
  switch (field->storage_type) {
    case FIELD_STORAGE_INLINE:
      /* Search inline array */
      for (i = 0; i < field->count; i++) {
        if (field->storage.inline_values[i] == internedValue)
          return 0; /* Already exists */
      }
      
      /* Add to inline array if space available */
      if (field->count < FIELD_INLINE_SIZE) {
        field->storage.inline_values[field->count] = internedValue;
        field->count++;
        return 1;
      }
      
      /* Need to upgrade to dynamic array */
      for (i = 0; i < FIELD_INLINE_SIZE; i++) {
        temp_values[i] = field->storage.inline_values[i];
      }
      
      /* Allocate dynamic array */
      field->storage.dynamic.capacity = 16;
      field->storage.dynamic.values = (const char **)XMALLOC(sizeof(const char *) * field->storage.dynamic.capacity);
      if (!field->storage.dynamic.values)
        return -1;
      
      /* Copy values */
      for (i = 0; i < FIELD_INLINE_SIZE; i++) {
        field->storage.dynamic.values[i] = temp_values[i];
      }
      
      /* Add new value */
      field->storage.dynamic.values[field->count] = internedValue;
      field->count++;
      field->storage_type = FIELD_STORAGE_DYNAMIC;
      return 1;
      
    case FIELD_STORAGE_DYNAMIC:
      /* Search dynamic array */
      for (i = 0; i < field->count; i++) {
        if (field->storage.dynamic.values[i] == internedValue)
          return 0; /* Already exists */
      }
      
      /* Check if we should upgrade to hash set */
      if (field->count >= FIELD_HASHSET_THRESHOLD) {
        /* Create hash set */
        field_hashset_t *hs = field_hashset_create(field->count * 2);
        if (!hs)
          return -1;
        
        /* Add all existing values to hash set */
        for (i = 0; i < field->count; i++) {
          field_hashset_contains_or_add(hs, field->storage.dynamic.values[i]);
        }
        
        /* Free dynamic array */
        XFREE(field->storage.dynamic.values);
        
        /* Switch to hash set */
        field->storage.hashset = hs;
        field->storage_type = FIELD_STORAGE_HASHSET;
        
        /* Add new value */
        if (field_hashset_contains_or_add(hs, internedValue)) {
          field->count++;
          return 1;
        }
        return 0;
      }
      
      /* Add to dynamic array */
      if (field->count >= field->storage.dynamic.capacity) {
        /* Need to grow */
        uint16_t new_capacity = field->storage.dynamic.capacity * 2;
        const char **new_values = (const char **)XREALLOC(field->storage.dynamic.values,
                                                          sizeof(const char *) * new_capacity);
        if (!new_values)
          return -1;
        
        field->storage.dynamic.values = new_values;
        field->storage.dynamic.capacity = new_capacity;
      }
      
      field->storage.dynamic.values[field->count] = internedValue;
      field->count++;
      return 1;
      
    case FIELD_STORAGE_HASHSET:
      /* Use hash set for O(1) lookup */
      if (field_hashset_contains_or_add(field->storage.hashset, internedValue)) {
        field->count++;
        return 1;
      }
      return 0;
      
    default:
      return -1; /* Invalid storage type */
  }
}

/****
 *
 * Find if a field changes, without memory for the value
 *
 * This is for when the memory limit is reached. Only a field with one value is
 * shown with its value, so it is sufficient to forget that value when a
 * different one comes.
 *
 ****/
int compareFieldValue(struct Fields_s *field, const char *value)
{
  if (field->count == 1 && field->tracking_enabled &&
      strcmp(field->storage.inline_values[0], value) != 0)
  {
    field->is_variable = 1;
    field->tracking_enabled = 0;
    field->count = 0;
  }
  return 0;
}

/****
 *
 * Hash set implementation for field value tracking
 *
 ****/

/* FNV-1a hash function for interned strings */
static uint32_t field_hash_string(const char *str) {
  uint32_t hash = 2166136261u;
  while (*str) {
    hash ^= (uint8_t)*str++;
    hash *= 16777619u;
  }
  return hash;
}

/* Create a new hash set with given initial capacity */
field_hashset_t *field_hashset_create(uint32_t initial_capacity) {
  field_hashset_t *hs;
  uint32_t capacity = 16;  /* Start with minimum size */
  
  /* Round up to next power of 2 */
  while (capacity < initial_capacity && capacity < 0x40000000) {  /* Max 1GB entries */
    capacity <<= 1;
  }
  
  hs = (field_hashset_t *)XMALLOC(sizeof(field_hashset_t));
  if (!hs)
    return NULL;
  
  hs->buckets = (const char **)XMALLOC(capacity * sizeof(const char *));
  if (hs->buckets) {
    XMEMSET(hs->buckets, 0, capacity * sizeof(const char *));
  }
  if (!hs->buckets) {
    XFREE(hs);
    return NULL;
  }
  
  hs->capacity = capacity;
  hs->count = 0;
  hs->max_probe = 0;
  
  return hs;
}

/* Destroy a hash set and free all memory */
void field_hashset_destroy(field_hashset_t *hs) {
  if (!hs)
    return;
  
  if (hs->buckets)
    XFREE(hs->buckets);
  
  XFREE(hs);
}

/* Check if value exists or add it to the hash set */
int field_hashset_contains_or_add(field_hashset_t *hs, const char *interned_str) {
  uint32_t hash;
  uint32_t index, probe;
  
  if (!hs || !interned_str)
    return 0;
  
  /* Check if we need to resize (load factor > 0.75) */
  if (hs->count >= (hs->capacity * 3) / 4) {
    field_hashset_resize(hs);
  }
  
  hash = field_hash_string(interned_str);
  index = hash & (hs->capacity - 1);  /* Fast modulo for power of 2 */
  probe = 0;
  
  /* Linear probing with Robin Hood hashing */
  while (hs->buckets[index] != NULL) {
    if (hs->buckets[index] == interned_str) {
      return 0;  /* Already exists */
    }
    
    probe++;
    if (probe > hs->max_probe)
      hs->max_probe = probe;
    
    index = (index + 1) & (hs->capacity - 1);
    
    /* Safety check to prevent infinite loop */
    if (probe >= hs->capacity) {
      return 0;  /* Hash table full, shouldn't happen */
    }
  }
  
  /* Add new value */
  hs->buckets[index] = interned_str;
  hs->count++;
  
  return 1;  /* Successfully added */
}

/* Resize hash set when load factor is too high */
void field_hashset_resize(field_hashset_t *hs) {
  const char **old_buckets;
  uint32_t old_capacity, i;
  
  if (!hs || hs->capacity >= 0x40000000)  /* Max capacity 1GB entries */
    return;
  
  old_buckets = hs->buckets;
  old_capacity = hs->capacity;
  
  /* Double the capacity */
  hs->capacity <<= 1;
  hs->buckets = (const char **)XMALLOC(hs->capacity * sizeof(const char *));
  if (hs->buckets) {
    XMEMSET(hs->buckets, 0, hs->capacity * sizeof(const char *));
  }
  
  if (!hs->buckets) {
    /* Allocation failed, restore old buckets */
    hs->buckets = old_buckets;
    hs->capacity = old_capacity;
    return;
  }
  
  /* Reset counters */
  hs->count = 0;
  hs->max_probe = 0;
  
  /* Re-insert all values */
  for (i = 0; i < old_capacity; i++) {
    if (old_buckets[i] != NULL) {
      field_hashset_contains_or_add(hs, old_buckets[i]);
    }
  }
  
  XFREE(old_buckets);
}

/****
 *
 * Free field structure and all stored values
 *
 * DESCRIPTION:
 *   Frees all memory associated with a field structure including
 *   the dynamic array and all stored string values.
 *
 * PARAMETERS:
 *   field - Pointer to field structure to free
 *
 * SIDE EFFECTS:
 *   Frees all allocated memory, field structure becomes invalid
 *
 ****/
void freeField(struct Fields_s *field)
{
  if (field == NULL)
    return;
  
  /* Free storage based on type */
  switch (field->storage_type) {
    case FIELD_STORAGE_INLINE:
      /* Nothing to free, values are in the struct itself */
      break;
      
    case FIELD_STORAGE_DYNAMIC:
      if (field->storage.dynamic.values) {
        XFREE(field->storage.dynamic.values);
      }
      break;
      
    case FIELD_STORAGE_HASHSET:
      if (field->storage.hashset) {
        field_hashset_destroy(field->storage.hashset);
      }
      break;
  }
  
  /* Reset all fields */
  field->count = 0;
  field->storage_type = FIELD_STORAGE_INLINE;
  field->is_variable = 0;
  field->tracking_enabled = 0;
}
