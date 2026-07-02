#ifndef WAL_H
#define WAL_H

#include "table.h"
#include <stdbool.h>

/*
 * Write-Ahead Logging (WAL) Subsystem
 * Implements physical delta logging with FNV-1a checksums for durability and crash recovery.
 */

#define WAL_FILE "wal.log"
#define WAL_BUFFER_CAPACITY 64

typedef enum {
    WAL_OP_INSERT = 1,
    WAL_OP_DELETE = 2,
    WAL_OP_UPDATE = 3,
    WAL_OP_COMMIT = 4
} WALOpType;

typedef struct {
    int lsn;
    int tx_id;
    uint32_t checksum;
    uint8_t op_type;
    int page_num;
    uint16_t slot_num;
    uint16_t length;
    int index_key;
} WALRecordHeader;

typedef struct {
    WALRecordHeader header;
    uint8_t payload[ROW_SIZE];
    bool committed;
} WALRecord;

// WAL lifecycle & buffer management
void wal_init(void);
void wal_flush(void);
void wal_close(void);
void wal_checkpoint(void);

// Transaction logging & recovery
uint32_t calculate_checksum(const void* payload, size_t length);
void log_write(WALOpType op_type, int tx_id, int page_num, uint16_t slot_num, const void* payload, uint16_t length, int index_key);
void wal_recover(Table* table);
bool was_committed(int tx_id);
void mark_commit(int tx_id);

// Transaction boundary controls
void tx_begin(void);
void tx_commit(void);
void tx_abort(Table* table);

extern int current_tx_id; // Active transaction ID (-1 if none)

#endif // WAL_H