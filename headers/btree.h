#ifndef BTREE_H
#define BTREE_H

#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>

/*
 * Persistent B-Tree Index Architecture
 * Nodes are sized to fit exactly in 4096-byte blocks on disk.
 * Maps 64-bit primary key (student ID) to physical (page_num, slot_num).
 */

#define BTREE_PAGE_SIZE 4096
#define BTREE_ORDER 128
#define MAX_KEYS (BTREE_ORDER - 1)
#define MAX_CHILDREN BTREE_ORDER

struct PageCache; // Forward declaration for LRU cache integration

// B-Tree node aligned to 4KB blocks
typedef struct {
    uint32_t page_id;           // Node ID on disk
    bool is_leaf;               // True if leaf node
    uint16_t num_keys;          // Current count of valid keys
    uint16_t num_children;      // Current count of child pointers (internal nodes)
    bool is_dirty;              // Dirty flag for in-memory caching
    
    // Key values and corresponding data file locations
    struct {
        long long key;          // Primary key (Student ID)
        uint32_t page_num;      // Data page number in student_data.db
        uint16_t slot_num;      // Row slot index within the data page
    } entries[MAX_KEYS];
    
    uint32_t children[MAX_CHILDREN];  // Child node page IDs
    
    // Explicit padding to align structure to exactly 4096 bytes
    uint8_t padding[BTREE_PAGE_SIZE - 
        (sizeof(uint32_t) + sizeof(bool) + 2*sizeof(uint16_t) + sizeof(bool) +
         MAX_KEYS * (sizeof(long long) + sizeof(uint32_t) + sizeof(uint16_t)) +
         MAX_CHILDREN * sizeof(uint32_t))];
} BTreeNode;

// B-Tree index metadata
typedef struct {
    uint32_t root_page_id;
    uint32_t next_page_id;
    uint32_t num_pages;
    FILE* file;
    struct PageCache* cache; // Pointer to LRU Page Cache
} BTreeMeta;

// B-Tree core operations
bool btree_init(const char* filename, BTreeMeta* meta);
void btree_close(BTreeMeta* meta);
bool btree_insert(BTreeMeta* meta, long long key, uint32_t page_num, uint16_t slot_num);
bool btree_find(BTreeMeta* meta, long long key, uint32_t* page_num, uint16_t* slot_num);
bool btree_delete(BTreeMeta* meta, long long key);

// Node I/O operations (buffered via LRU cache when attached)
bool btree_read_node(BTreeMeta* meta, uint32_t page_id, BTreeNode* node);
bool btree_write_node(BTreeMeta* meta, uint32_t page_id, BTreeNode* node);

// Direct physical disk I/O (used by LRU cache during misses/flushes)
bool btree_read_node_disk(BTreeMeta* meta, uint32_t page_id, BTreeNode* node);
bool btree_write_node_disk(BTreeMeta* meta, uint32_t page_id, BTreeNode* node);

uint32_t btree_allocate_page(BTreeMeta* meta);

#endif // BTREE_H
