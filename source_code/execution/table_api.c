#include "table.h"
#include "wal.h"
#include <stdlib.h>
#include <string.h>

/*
 * Scans existing pages for an unoccupied slot using the bitmap header.
 * If all slots across existing pages are occupied, allocates a new page.
 */
static bool find_empty_slot(Table* table, Page** out_page, int* out_page_num, int* out_slot_num) {
    if (table->num_pages > 0) {
        int last_idx = table->num_pages - 1;
        Page* page = table_get_page(table, last_idx);
        if (page && page->num_rows < ROWS_PER_PAGE) {
            for (int s = 0; s < ROWS_PER_PAGE; s++) {
                if (!bitmap_test_bit(page->bitmap, s)) {
                    *out_page = page;
                    *out_page_num = last_idx;
                    *out_slot_num = s;
                    return true;
                }
            }
        }
    }
    
    for (int i = 0; i < table->num_pages; i++) {
        Page* page = table_get_page(table, i);
        if (!page) {
            continue;
        }
        
        if (page->num_rows < ROWS_PER_PAGE) {
            for (int s = 0; s < ROWS_PER_PAGE; s++) {
                if (!bitmap_test_bit(page->bitmap, s)) {
                    *out_page = page;
                    *out_page_num = i;
                    *out_slot_num = s;
                    return true;
                }
            }
        }
    }
    
    if (table->num_pages < MAX_TABLE_PAGES) {
        int new_idx = table->num_pages;
        Page* new_page = table_get_page(table, new_idx);
        if (!new_page) {
            return false;
        }
        memset(new_page, 0, PAGE_SIZE);
        table->num_pages++;
        
        *out_page = new_page;
        *out_page_num = new_idx;
        *out_slot_num = 0;
        return true;
    }
    return false;
}

/*
 * Core Database API: Inserts a structured student record into the engine.
 */
bool db_insert_row(Table *table, const Row *input_row) {
    if (!table || !input_row) {
        return false;
    }
    
    uint32_t exist_page;
    uint16_t exist_slot;
    if (btree_find(&table->btree_meta, input_row->ID, &exist_page, &exist_slot)) {
        return false;
    }
    
    bool auto_tx = (current_tx_id == -1);
    if (auto_tx) {
        tx_begin();
    }
    
    Page* page = NULL;
    int page_num = -1;
    int slot_num = -1;
    if (!find_empty_slot(table, &page, &page_num, &slot_num)) {
        if (auto_tx) tx_abort(table);
        return false;
    }
    
    if (!btree_insert(&table->btree_meta, input_row->ID, page_num, slot_num)) {
        if (auto_tx) tx_abort(table);
        return false;
    }
    
    page->rows[slot_num] = *input_row;
    if (!bitmap_set_bit(page->bitmap, slot_num)) {
        btree_delete(&table->btree_meta, input_row->ID);
        if (auto_tx) tx_abort(table);
        return false;
    }
    
    page->num_rows++;
    
    log_write(WAL_OP_INSERT, current_tx_id, page_num, slot_num, input_row, sizeof(Row), input_row->ID);
    table_write_page(table, page_num, page);
    
    if (auto_tx) {
        tx_commit();
    }
    return true;
}

/*
 * Core Database API: Deletes a student record by ID.
 */
bool db_delete_row(Table* table, int id) {
    if (!table) {
        return false;
    }
    
    uint32_t page_num;
    uint16_t slot_num;
    if (!btree_find(&table->btree_meta, id, &page_num, &slot_num)) {
        return false;
    }
    
    bool auto_tx = (current_tx_id == -1);
    if (auto_tx) {
        tx_begin();
    }
    
    Page* page = table_get_page(table, page_num);
    if (!page || !bitmap_test_bit(page->bitmap, slot_num)) {
        if (auto_tx) tx_abort(table);
        return false;
    }
    
    memset(&page->rows[slot_num], 0, sizeof(Row));
    if (!bitmap_clear_bit(page->bitmap, slot_num)) {
        if (auto_tx) tx_abort(table);
        return false;
    }
    
    page->num_rows--;
    
    log_write(WAL_OP_DELETE, current_tx_id, page_num, slot_num, NULL, 0, id);
    table_write_page(table, page_num, page);
    
    if (!btree_delete(&table->btree_meta, id)) {
        if (auto_tx) tx_abort(table);
        return false;
    }
    
    if (auto_tx) {
        tx_commit();
    }
    return true;
}

/*
 * Core Database API: Point Scan (Exact ID lookup via B-Tree index).
 */
bool db_scan_row(Table* table, int id, Row* out_row) {
    if (!table || !out_row) {
        return false;
    }
    
    uint32_t page_num;
    uint16_t slot_num;
    if (!btree_find(&table->btree_meta, id, &page_num, &slot_num)) {
        return false;
    }
    
    Page* page = table_get_page(table, page_num);
    if (!page || !bitmap_test_bit(page->bitmap, slot_num)) {
        return false;
    }
    
    *out_row = page->rows[slot_num];
    return true;
}

/*
 * Recursive B-Tree in-order traversal helper for Range Scanning.
 */
static int btree_range_scan_node(BTreeMeta* meta, uint32_t page_id, int start_id, int end_id, Table* table, Row* out_rows, int count, int max_rows) {
    if (page_id == 0 || count >= max_rows) {
        return count;
    }
    
    BTreeNode node;
    if (!btree_read_node(meta, page_id, &node)) {
        return count;
    }
    
    for (int i = 0; i < node.num_keys && count < max_rows; i++) {
        if (!node.is_leaf && start_id < node.entries[i].key) {
            count = btree_range_scan_node(meta, node.children[i], start_id, end_id, table, out_rows, count, max_rows);
        }
        
        if (node.entries[i].key >= start_id && node.entries[i].key <= end_id && count < max_rows) {
            Page* page = table_get_page(table, node.entries[i].page_num);
            if (page && bitmap_test_bit(page->bitmap, node.entries[i].slot_num)) {
                out_rows[count++] = page->rows[node.entries[i].slot_num];
            }
        }
        
        if (node.entries[i].key > end_id) {
            break;
        }
    }
    
    if (!node.is_leaf && count < max_rows) {
        count = btree_range_scan_node(meta, node.children[node.num_keys], start_id, end_id, table, out_rows, count, max_rows);
    }
    
    return count;
}

/*
 * Core Database API: Range Scan between start_id and end_id (inclusive).
 */
int db_range_scan(Table* table, int start_id, int end_id, Row* out_rows, int max_rows) {
    if (!table || !out_rows || max_rows <= 0 || start_id > end_id) {
        return 0;
    }
    
    return btree_range_scan_node(&table->btree_meta, table->btree_meta.root_page_id, start_id, end_id, table, out_rows, 0, max_rows);
}

/*
 * Prints all occupied student records in the table to stdout.
 */
void db_print_table(Table* table) {
    if (!table) {
        return;
    }
    printf("\n--- Database Table Dump ---\n");
    for (int i = 0; i < table->num_pages; i++) {
        Page* page = table_get_page(table, i);
        if (!page) continue;
        for (int s = 0; s < ROWS_PER_PAGE; s++) {
            if (bitmap_test_bit(page->bitmap, s)) {
                Row* r = &page->rows[s];
                printf("ID: %4d | Name: %-15s | Branch: %-3s | City: %-10s | Marks: MTH:%d PHY:%d CHM:%d TA:%d LIF:%d\n",
                       r->ID, r->name, r->branch, r->city, r->MTH, r->PHY, r->CHM, r->TA, r->LIF);
            }
        }
    }
    printf("--- End Dump ---\n\n");
}
