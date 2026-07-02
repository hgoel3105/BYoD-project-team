#ifndef TABLE_H
#define TABLE_H

#include "page.h"
#include "btree.h"
#include "page_cache.h"
#include <stdio.h>
#include <stdbool.h>

#define MAX_TABLE_PAGES 25000

/*
 * Table Engine Structure
 * Manages slotted data pages in memory/disk alongside a B-Tree primary index
 * and an LRU page cache for index node lookups.
 */
typedef struct {
    Page* pages[MAX_TABLE_PAGES]; // In-memory directory of loaded data pages
    int num_pages;                // Number of allocated data pages
    
    // Persistent disk storage handles
    FILE* data_file;
    char* data_filename;
    
    // B-Tree primary index metadata
    BTreeMeta btree_meta;
    
    // LRU buffer pool for B-Tree index nodes
    PageCache cache;
} Table;

// Core Database Engine API (Cleanly separated from user CLI)
bool db_insert_row(Table* table, const Row* row);
bool db_delete_row(Table* table, int id);
bool db_scan_row(Table* table, int id, Row* out_row);
int db_range_scan(Table* table, int start_id, int end_id, Row* out_rows, int max_rows);
void db_print_table(Table* table);

// Disk storage & buffer management
bool table_open(Table* table, const char* data_filename, const char* index_filename);
void table_close(Table* table);
bool table_write_page(Table* table, int page_num, Page* page);
bool table_read_page(Table* table, int page_num, Page* page);
void table_sync(Table* table);
bool db_checkpoint(Table* table);
Page* table_get_page(Table* table, int page_num);

#endif // TABLE_H
