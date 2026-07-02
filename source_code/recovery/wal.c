#include "wal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int global_lsn = 0;
int current_tx_id = -1;

typedef struct {
    WALRecord entries[WAL_BUFFER_CAPACITY];
    int count;
} WALBuffer;

static WALBuffer wal_buf = { .count = 0 };
static FILE* wal_file = NULL;

/*
 * Initializes the Write-Ahead Log engine and opens the log file.
 */
void wal_init(void) {
    wal_buf.count = 0;
    if (!wal_file) {
        wal_file = fopen(WAL_FILE, "ab");
    }
}

/*
 * Flushes all pending buffered log records to disk using sequential header/payload serialization.
 */
void wal_flush(void) {
    if (wal_buf.count <= 0) {
        return;
    }
    if (!wal_file) {
        wal_file = fopen(WAL_FILE, "ab");
    }
    if (wal_file) {
        for (int i = 0; i < wal_buf.count; i++) {
            WALRecord* rec = &wal_buf.entries[i];
            fwrite(&rec->header, sizeof(WALRecordHeader), 1, wal_file);
            if (rec->header.length > 0) {
                fwrite(rec->payload, 1, rec->header.length, wal_file);
            }
        }
        fflush(wal_file);
    }
    wal_buf.count = 0;
}

/*
 * Flushes pending records and closes active log handles.
 */
void wal_close(void) {
    wal_flush();
    if (wal_file) {
        fclose(wal_file);
        wal_file = NULL;
    }
}

/*
 * Checkpoints the WAL once primary storage files are durable on disk.
 * Truncates wal.log to 0 bytes and resets LSN tracking.
 */
void wal_checkpoint(void) {
    wal_flush();
    if (wal_file) {
        fclose(wal_file);
        wal_file = NULL;
    }
    
    FILE* f = fopen(WAL_FILE, "wb");
    if (f) {
        fclose(f);
    }
    
    wal_file = fopen(WAL_FILE, "ab");
    wal_buf.count = 0;
    global_lsn = 0;
}

/*
 * Calculates a 32-bit FNV-1a checksum over the record payload.
 */
uint32_t calculate_checksum(const void* payload, size_t length) {
    if (!payload || length == 0) {
        return 0;
    }
    const uint8_t* bytes = (const uint8_t*)payload;
    uint32_t hash = 2166136261u;
    for (size_t i = 0; i < length; i++) {
        hash ^= bytes[i];
        hash *= 16777619u;
    }
    return hash;
}

/*
 * Appends a delta log entry to the in-memory WAL buffer.
 */
void log_write(WALOpType op_type, int tx_id, int page_num, uint16_t slot_num, const void* payload, uint16_t length, int index_key) {
    if (wal_buf.count >= WAL_BUFFER_CAPACITY) {
        wal_flush();
    }
    WALRecord* rec = &wal_buf.entries[wal_buf.count++];
    memset(rec, 0, sizeof(WALRecord));
    rec->header.lsn = global_lsn++;
    rec->header.tx_id = tx_id;
    rec->header.op_type = (uint8_t)op_type;
    rec->header.page_num = page_num;
    rec->header.slot_num = slot_num;
    rec->header.length = length;
    rec->header.index_key = index_key;
    rec->header.checksum = calculate_checksum(payload, length);
    
    if (payload && length > 0 && length <= ROW_SIZE) {
        memcpy(rec->payload, payload, length);
    }
    rec->committed = false;
}

/*
 * Checks if a specific transaction ID was marked committed in the log.
 */
bool was_committed(int tx_id) {
    for (int i = 0; i < wal_buf.count; i++) {
        if (wal_buf.entries[i].header.tx_id == tx_id && wal_buf.entries[i].header.op_type == WAL_OP_COMMIT) {
            return true;
        }
    }
    
    wal_flush();
    if (wal_file) {
        fclose(wal_file);
        wal_file = NULL;
    }
    
    FILE* f = fopen(WAL_FILE, "rb");
    if (!f) {
        wal_file = fopen(WAL_FILE, "ab");
        return false;
    }
    WALRecordHeader hdr;
    while (fread(&hdr, sizeof(WALRecordHeader), 1, f) == 1) {
        if (hdr.length > 0) {
            fseek(f, hdr.length, SEEK_CUR);
        }
        if (hdr.tx_id == tx_id && hdr.op_type == WAL_OP_COMMIT) {
            fclose(f);
            wal_file = fopen(WAL_FILE, "ab");
            return true;
        }
    }
    fclose(f);
    wal_file = fopen(WAL_FILE, "ab");
    return false;
}

/*
 * Replays committed WAL records on startup and validates record checksums.
 */
void wal_recover(Table* table) {
    wal_flush();
    if (wal_file) {
        fclose(wal_file);
        wal_file = NULL;
    }
    
    FILE* f = fopen(WAL_FILE, "rb");
    if (!f) {
        wal_file = fopen(WAL_FILE, "ab");
        return;
    }
    
    WALRecordHeader hdr;
    while (fread(&hdr, sizeof(WALRecordHeader), 1, f) == 1) {
        uint8_t payload[ROW_SIZE];
        if (hdr.length > 0 && hdr.length <= ROW_SIZE) {
            if (fread(payload, 1, hdr.length, f) != hdr.length) {
                printf("Warning: Partial payload read during WAL recovery (Torn Log detected).\n");
                break;
            }
            uint32_t csum = calculate_checksum(payload, hdr.length);
            if (csum != hdr.checksum) {
                printf("Warning: WAL payload checksum mismatch (Torn Log detected). Discarding partial writes.\n");
                break;
            }
        } else if (hdr.length > ROW_SIZE) {
            printf("Warning: Corrupt WAL payload length (Torn Log detected).\n");
            break;
        }
        
        if (hdr.op_type == WAL_OP_INSERT && was_committed(hdr.tx_id) && table) {
            Page* page = table_get_page(table, hdr.page_num);
            if (page && hdr.length == sizeof(Row)) {
                memcpy(&page->rows[hdr.slot_num], payload, sizeof(Row));
                bitmap_set_bit(page->bitmap, hdr.slot_num);
                table_write_page(table, hdr.page_num, page);
            }
        }
    }
    fclose(f);
    wal_file = fopen(WAL_FILE, "ab");
}

/*
 * Marks all log records belonging to transaction tx_id as committed in buffer.
 */
void mark_commit(int tx_id) {
    for (int i = 0; i < wal_buf.count; i++) {
        if (wal_buf.entries[i].header.tx_id == tx_id) {
            wal_buf.entries[i].committed = true;
        }
    }
}

/*
 * Starts a new transaction boundary.
 */
void tx_begin(void) {
    static int next_tx_id = 1;
    current_tx_id = next_tx_id++;
}

/*
 * Appends a commit marker to the WAL stream and flushes buffer.
 */
void tx_commit(void) {
    if (current_tx_id < 0) {
        return;
    }
    mark_commit(current_tx_id);
    log_write(WAL_OP_COMMIT, current_tx_id, 0, 0, NULL, 0, 0);
    wal_flush();
    current_tx_id = -1;
}

/*
 * Rolls back uncommitted transaction operations from buffer.
 */
void tx_abort(Table* table) {
    if (current_tx_id < 0) {
        return;
    }

    for (int i = wal_buf.count - 1; i >= 0; i--) {
        if (wal_buf.entries[i].header.tx_id == current_tx_id && !wal_buf.entries[i].committed) {
            WALRecordHeader* hdr = &wal_buf.entries[i].header;
            if (hdr->op_type == WAL_OP_INSERT && table) {
                Page* page = table_get_page(table, hdr->page_num);
                if (page) {
                    if (bitmap_clear_bit(page->bitmap, hdr->slot_num)) {
                        if (page->num_rows > 0) page->num_rows--;
                        table_write_page(table, hdr->page_num, page);
                    }
                }
                if (hdr->index_key > 0) {
                    btree_delete(&table->btree_meta, hdr->index_key);
                }
            }
        }
    }
    
    int new_count = 0;
    for (int i = 0; i < wal_buf.count; i++) {
        if (wal_buf.entries[i].header.tx_id != current_tx_id) {
            wal_buf.entries[new_count++] = wal_buf.entries[i];
        }
    }
    wal_buf.count = new_count;
    current_tx_id = -1;
}