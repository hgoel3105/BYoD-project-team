#include "page_cache.h"
#include <stdlib.h>
#include <string.h>

/*
 * Initializes the LRU Page Cache structure with empty slots.
 * Connects the cache to the given B-Tree metadata handle.
 */
bool cache_init(PageCache* cache, BTreeMeta* btree_meta) {
    if (!cache || !btree_meta) {
        return false;
    }
    
    memset(cache, 0, sizeof(PageCache));
    cache->btree_meta = btree_meta;
    
    for (int i = 0; i < CACHE_SIZE; i++) {
        cache->entries[i].node = (BTreeNode*)malloc(sizeof(BTreeNode));
        if (!cache->entries[i].node) {
            cache_destroy(cache);
            return false;
        }
        cache->entries[i].page_id = INVALID_PAGE_ID;
        cache->entries[i].is_valid = false;
        cache->entries[i].is_dirty = false;
    }
    
    return true;
}

/*
 * Destroys cache, flushing any dirty entries back to disk and freeing heap memory.
 */
void cache_destroy(PageCache* cache) {
    if (!cache) {
        return;
    }
    
    cache_flush_all(cache);
    
    for (int i = 0; i < CACHE_SIZE; i++) {
        if (cache->entries[i].node) {
            free(cache->entries[i].node);
            cache->entries[i].node = NULL;
        }
    }
}

/*
 * Retrieves a B-Tree node from RAM cache by page_id.
 * If present (Cache Hit): updates LRU ordering and returns node pointer.
 * If absent (Cache Miss): evicts LRU tail if full, loads node from physical disk, and caches it.
 */
BTreeNode* cache_get_page(PageCache* cache, uint32_t page_id) {
    if (!cache || page_id == INVALID_PAGE_ID) {
        return NULL;
    }
    
    // Check if page already exists in cache
    for (int i = 0; i < CACHE_SIZE; i++) {
        if (cache->entries[i].is_valid && cache->entries[i].page_id == page_id) {
            cache_move_to_head(cache, &cache->entries[i]);
            cache->cache_hits++;
            cache->entries[i].access_time = cache->access_counter++;
            return cache->entries[i].node;
        }
    }
    
    // Cache miss: increment counter
    cache->cache_misses++;
    
    // Find an unoccupied slot
    CacheEntry* entry = NULL;
    for (int i = 0; i < CACHE_SIZE; i++) {
        if (!cache->entries[i].is_valid) {
            entry = &cache->entries[i];
            break;
        }
    }
    
    // If cache is full, evict the least recently used node (tail)
    if (!entry) {
        entry = cache_remove_tail(cache);
        if (!entry) {
            return NULL;
        }
        
        // Flush evicted node to physical disk if dirty
        if (entry->is_dirty) {
            btree_write_node_disk(cache->btree_meta, entry->page_id, entry->node);
            entry->is_dirty = false;
        }
    }
    
    // Read requested node from physical disk into the cache frame
    if (!btree_read_node_disk(cache->btree_meta, page_id, entry->node)) {
        entry->is_valid = false;
        return NULL;
    }
    
    entry->page_id = page_id;
    entry->is_valid = true;
    entry->is_dirty = false;
    entry->access_time = cache->access_counter++;
    
    cache_add_to_head(cache, entry);
    return entry->node;
}

/*
 * Inserts or overwrites a B-Tree node in cache and marks it dirty.
 */
bool cache_put_page(PageCache* cache, uint32_t page_id, BTreeNode* node) {
    if (!cache || !node || page_id == INVALID_PAGE_ID) {
        return false;
    }
    
    CacheEntry* entry = NULL;
    for (int i = 0; i < CACHE_SIZE; i++) {
        if (cache->entries[i].is_valid && cache->entries[i].page_id == page_id) {
            entry = &cache->entries[i];
            break;
        }
    }
    
    if (!entry) {
        for (int i = 0; i < CACHE_SIZE; i++) {
            if (!cache->entries[i].is_valid) {
                entry = &cache->entries[i];
                break;
            }
        }
        
        if (!entry) {
            entry = cache_remove_tail(cache);
            if (!entry) {
                return false;
            }
            if (entry->is_dirty) {
                btree_write_node_disk(cache->btree_meta, entry->page_id, entry->node);
            }
        }
    }
    
    memcpy(entry->node, node, sizeof(BTreeNode));
    entry->page_id = page_id;
    entry->is_valid = true;
    entry->is_dirty = true;
    entry->access_time = cache->access_counter++;
    
    cache_add_to_head(cache, entry);
    return true;
}

/*
 * Flushes a specific page to physical disk if dirty.
 */
bool cache_flush_page(PageCache* cache, uint32_t page_id) {
    if (!cache) {
        return false;
    }
    
    for (int i = 0; i < CACHE_SIZE; i++) {
        if (cache->entries[i].is_valid && cache->entries[i].page_id == page_id) {
            if (cache->entries[i].is_dirty) {
                if (!btree_write_node_disk(cache->btree_meta, page_id, cache->entries[i].node)) {
                    return false;
                }
                cache->entries[i].is_dirty = false;
            }
            return true;
        }
    }
    return false;
}

/*
 * Flushes all dirty cached pages to physical disk.
 */
bool cache_flush_all(PageCache* cache) {
    if (!cache) {
        return false;
    }
    
    for (int i = 0; i < CACHE_SIZE; i++) {
        if (cache->entries[i].is_valid && cache->entries[i].is_dirty) {
            if (!btree_write_node_disk(cache->btree_meta, cache->entries[i].page_id, cache->entries[i].node)) {
                return false;
            }
            cache->entries[i].is_dirty = false;
        }
    }
    return true;
}

/*
 * Marks a cached page as modified (dirty).
 */
void cache_mark_dirty(PageCache* cache, uint32_t page_id) {
    if (!cache) {
        return;
    }
    for (int i = 0; i < CACHE_SIZE; i++) {
        if (cache->entries[i].is_valid && cache->entries[i].page_id == page_id) {
            cache->entries[i].is_dirty = true;
            return;
        }
    }
}

/*
 * Moves an entry to the most recently used position (LRU head).
 */
void cache_move_to_head(PageCache* cache, CacheEntry* entry) {
    if (!cache || !entry || entry == cache->lru_head) {
        return;
    }
    
    if (entry->prev) {
        entry->prev->next = entry->next;
    }
    if (entry->next) {
        entry->next->prev = entry->prev;
    }
    if (entry == cache->lru_tail) {
        cache->lru_tail = entry->prev;
    }
    
    entry->prev = NULL;
    entry->next = cache->lru_head;
    if (cache->lru_head) {
        cache->lru_head->prev = entry;
    }
    cache->lru_head = entry;
    if (!cache->lru_tail) {
        cache->lru_tail = entry;
    }
}

/*
 * Removes and returns the least recently used entry (LRU tail).
 */
CacheEntry* cache_remove_tail(PageCache* cache) {
    if (!cache || !cache->lru_tail) {
        return NULL;
    }
    
    CacheEntry* entry = cache->lru_tail;
    if (entry->prev) {
        entry->prev->next = NULL;
    }
    cache->lru_tail = entry->prev;
    if (!cache->lru_tail) {
        cache->lru_head = NULL;
    }
    return entry;
}

/*
 * Inserts a new entry at the most recently used position (LRU head).
 */
void cache_add_to_head(PageCache* cache, CacheEntry* entry) {
    if (!cache || !entry) {
        return;
    }
    entry->prev = NULL;
    entry->next = cache->lru_head;
    if (cache->lru_head) {
        cache->lru_head->prev = entry;
    }
    cache->lru_head = entry;
    if (!cache->lru_tail) {
        cache->lru_tail = entry;
    }
}

/*
 * Prints cache statistics to stdout.
 */
void cache_print_stats(PageCache* cache) {
    if (!cache) {
        return;
    }
    printf("B-Tree Cache Statistics -> Hits: %u | Misses: %u\n", cache->cache_hits, cache->cache_misses);
}
