#include "page.h"
#include <stdio.h>

/*
 * Sets bit 'i' in the bitmap to 1 (indicating slot i is occupied).
 * Returns true on success, false if index out of bounds.
 */
bool bitmap_set_bit(uint8_t *bitmap, int i) 
{
    if (!bitmap || i < 0 || i >= ROWS_PER_PAGE) {
        printf("Error: Slot index %d out of bounds for bitmap.\n", i);
        return false;
    }
    bitmap[i / 8] |= (1 << (i % 8));
    return true;
}

/*
 * Clears bit 'i' in the bitmap to 0 (indicating slot i is free).
 * Returns true on success, false if index out of bounds.
 */
bool bitmap_clear_bit(uint8_t *bitmap, int i) 
{
    if (!bitmap || i < 0 || i >= ROWS_PER_PAGE) {
        printf("Error: Slot index %d out of bounds for bitmap.\n", i);
        return false;
    }
    bitmap[i / 8] &= ~(1 << (i % 8));
    return true;
}

/*
 * Tests if bit 'i' in the bitmap is 1.
 * Returns true if occupied, false if free or out of bounds.
 */
bool bitmap_test_bit(const uint8_t *bitmap, int i) 
{
    if (!bitmap || i < 0 || i >= ROWS_PER_PAGE) {
        return false;
    }
    return (bitmap[i / 8] & (1 << (i % 8))) != 0;
}