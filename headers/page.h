#ifndef PAGE_H
#define PAGE_H

#include <stdint.h>
#include <stdbool.h>
#include "row.h"

/*
 * Slotted Page Architecture
 * A page is the atomic unit of disk I/O, fixed at exactly 4096 bytes (4KB).
 * It uses a bitmap header to track valid/empty slots within the rows array.
 */

#define PAGE_SIZE 4096
#define ROW_SIZE 60
#define ROWS_PER_PAGE 68
#define BITMAP_SIZE ((ROWS_PER_PAGE + 7) / 8) // 9 bytes for 68 slots

typedef struct {
    uint8_t bitmap[BITMAP_SIZE];    // 9 bytes: Bit i is 1 if slot i is occupied, 0 if free
    uint8_t padding[3];             // 3 bytes explicit padding for 4-byte struct alignment
    Row rows[ROWS_PER_PAGE];        // 4080 bytes (68 rows * 60 bytes each)
    int num_rows;                   // 4 bytes: Count of occupied rows in this page
} Page;

// Compile-time assertion to verify exact 4KB binary alignment across platforms
_Static_assert(sizeof(Page) == PAGE_SIZE, "Page struct must equal exactly 4096 bytes");

// Bitmap utilities for page slot management
bool bitmap_set_bit(uint8_t *bitmap, int i);
bool bitmap_clear_bit(uint8_t *bitmap, int i);
bool bitmap_test_bit(const uint8_t *bitmap, int i);

#endif // PAGE_H
