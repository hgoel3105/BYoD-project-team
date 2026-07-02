#include "table.h"
#include "wal.h"
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#ifdef _WIN32
#include <io.h>
#endif

/*
 * Opens or creates database data file and B-Tree index file.
 * Initializes the LRU cache and links it to the index engine.
 */
bool table_open(Table* table, const char* data_filename, const char* index_filename) {
    if (!table || !data_filename || !index_filename) {
        return false;
    }
    
    memset(table, 0, sizeof(Table));
    
    table->data_filename = (char*)malloc(strlen(data_filename) + 1);
    if (!table->data_filename) {
        return false;
    }
    strcpy(table->data_filename, data_filename);
    
    table->data_file = fopen(data_filename, "r+b");
    if (!table->data_file) {
        table->data_file = fopen(data_filename, "w+b");
        if (!table->data_file) {
            printf("Error: Failed to create data file %s: %s\n", data_filename, strerror(errno));
            free(table->data_filename);
            return false;
        }
    }
    
    // Initialize B-Tree index
    if (!btree_init(index_filename, &table->btree_meta)) {
        printf("Error: Failed to initialize B-Tree index\n");
        fclose(table->data_file);
        free(table->data_filename);
        return false;
    }
    
    // Initialize LRU page cache for B-Tree index
    if (!cache_init(&table->cache, &table->btree_meta)) {
        printf("Error: Failed to initialize page cache\n");
        btree_close(&table->btree_meta);
        fclose(table->data_file);
        free(table->data_filename);
        return false;
    }
    
    // Wire the LRU cache into the B-Tree engine
    table->btree_meta.cache = &table->cache;
    
    for (int i = 0; i < MAX_TABLE_PAGES; i++) {
        table->pages[i] = NULL;
    }
    
    // Initialize WAL engine
    wal_init();
    
    return true;
}

/*
 * Flushes dirty cache frames and uncommitted changes, checkpoints WAL, closes files and frees RAM.
 */
void table_close(Table* table) {
    if (!table) {
        return;
    }
    
    // Checkpoint before exit ensures primary table/index files are durable and WAL is wiped
    db_checkpoint(table);
    
    wal_close();
    
    // Disconnect and destroy cache
    table->btree_meta.cache = NULL;
    cache_destroy(&table->cache);
    
    btree_close(&table->btree_meta);
    
    if (table->data_file) {
        fclose(table->data_file);
        table->data_file = NULL;
    }
    
    if (table->data_filename) {
        free(table->data_filename);
        table->data_filename = NULL;
    }
    
    for (int i = 0; i < MAX_TABLE_PAGES; i++) {
        if (table->pages[i]) {
            free(table->pages[i]);
            table->pages[i] = NULL;
        }
    }
}

/*
 * Writes a 4KB data page to a calculated offset in student_data.db.
 */
bool table_write_page(Table* table, int page_num, Page* page) {
    if (!table || !table->data_file || !page || page_num < 0 || page_num >= MAX_TABLE_PAGES) {
        return false;
    }
    
    long offset = (long)page_num * PAGE_SIZE;
    if (fseek(table->data_file, offset, SEEK_SET) != 0) {
        return false;
    }
    
    if (fwrite(page, PAGE_SIZE, 1, table->data_file) != 1) {
        return false;
    }
    
    fflush(table->data_file);
    return true;
}

/*
 * Reads a 4KB data page from student_data.db.
 * If page does not exist yet on disk, initializes an empty page in RAM.
 */
bool table_read_page(Table* table, int page_num, Page* page) {
    if (!table || !table->data_file || !page || page_num < 0 || page_num >= MAX_TABLE_PAGES) {
        return false;
    }
    
    long offset = (long)page_num * PAGE_SIZE;
    if (fseek(table->data_file, offset, SEEK_SET) != 0) {
        return false;
    }
    
    size_t bytes_read = fread(page, 1, PAGE_SIZE, table->data_file);
    if (bytes_read < PAGE_SIZE) {
        // Page allocated in memory but not yet written to disk
        memset((char*)page + bytes_read, 0, PAGE_SIZE - bytes_read);
    }
    return true;
}

/*
 * Synchronizes dirty pages and WAL logs to disk.
 */
void table_sync(Table* table) {
    if (!table) {
        return;
    }
    
    wal_flush();
    cache_flush_all(&table->cache);
    
    for (int i = 0; i < MAX_TABLE_PAGES; i++) {
        if (table->pages[i]) {
            table_write_page(table, i, table->pages[i]);
        }
    }
    
    if (table->data_file) {
        fflush(table->data_file);
    }
}

/*
 * Flushes dirty pages and index buffers, forces OS disk synchronization,
 * and truncates the WAL file to reclaim space.
 */
bool db_checkpoint(Table* table) {
    if (!table) {
        return false;
    }
    
    wal_flush();
    
    for (int i = 0; i < MAX_TABLE_PAGES; i++) {
        if (table->pages[i]) {
            table_write_page(table, i, table->pages[i]);
        }
    }
    cache_flush_all(&table->cache);
    
    if (table->data_file) {
        fflush(table->data_file);
#ifdef _WIN32
        _commit(fileno(table->data_file));
#endif
    }
    if (table->btree_meta.file) {
        fflush(table->btree_meta.file);
#ifdef _WIN32
        _commit(fileno(table->btree_meta.file));
#endif
    }
    
    wal_checkpoint();
    return true;
}

/*
 * Fetches data page pointer from memory array or loads it from disk.
 */
Page* table_get_page(Table* table, int page_num) {
    if (!table || page_num < 0 || page_num >= MAX_TABLE_PAGES) {
        return NULL;
    }
    
    if (table->pages[page_num]) {
        return table->pages[page_num];
    }
    
    table->pages[page_num] = (Page*)malloc(sizeof(Page));
    if (!table->pages[page_num]) {
        return NULL;
    }
    
    if (!table_read_page(table, page_num, table->pages[page_num])) {
        free(table->pages[page_num]);
        table->pages[page_num] = NULL;
        return NULL;
    }
    
    return table->pages[page_num];
}
