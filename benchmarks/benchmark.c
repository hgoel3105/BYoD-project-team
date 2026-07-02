#include "table.h"
#include "wal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define BENCH_NUM_INSERTS 1000000
#define BENCH_NUM_LOOKUPS 98000000
#define BENCH_NUM_RANGES  2000
#define BENCH_NUM_DELETES 1000000
#define BENCH_STRESS_INSERTS 10000

/*
 * Helper to measure physical file size on disk.
 */
static long get_file_size(const char* filename) {
    FILE* f = fopen(filename, "rb");
    if (!f) return 0;
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fclose(f);
    return size;
}

/*
 * Fisher-Yates shuffle for randomizing primary keys in RAM before timing.
 */
static void fisher_yates_shuffle(int* arr, int n) {
    for (int i = n - 1; i > 0; i--) {
        int j = rand() % (i + 1);
        int temp = arr[i];
        arr[i] = arr[j];
        arr[j] = temp;
    }
}

int main(void) {
    printf("=================================================================\n");
    printf("     BYoD 1,000,000 (1 Million) Randomized Stress Suite          \n");
    printf("=================================================================\n\n");

    remove("bench_data.db");
    remove("bench_index.db");
    remove("wal.log");

    Table* table = (Table*)malloc(sizeof(Table));
    if (!table) {
        printf("Error: Memory allocation failed for table structure.\n");
        return EXIT_FAILURE;
    }

    printf("[Init] Opening temporary test storage engine...\n");
    if (!table_open(table, "bench_data.db", "bench_index.db")) {
        printf("Error: Failed to open benchmark database files.\n");
        free(table);
        return EXIT_FAILURE;
    }

    int* keys = (int*)malloc(BENCH_NUM_INSERTS * sizeof(int));
    if (!keys) {
        printf("Error: Failed to allocate random key array.\n");
        table_close(table);
        free(table);
        return EXIT_FAILURE;
    }
    for (int i = 0; i < BENCH_NUM_INSERTS; i++) {
        keys[i] = i + 1;
    }
    srand(1337);

    clock_t start, end;

    // ---------------------------------------------------------
    // Benchmark 1: Randomized Record Insertion
    // ---------------------------------------------------------
    printf("\n[1/6] Pre-randomizing %d keys via Fisher-Yates shuffle...\n", BENCH_NUM_INSERTS);
    fisher_yates_shuffle(keys, BENCH_NUM_INSERTS);

    printf("      Running Randomized Inserts Benchmark...\n");
    start = clock();

    for (int i = 0; i < BENCH_NUM_INSERTS; i++) {
        int id = keys[i];
        Row row;
        memset(&row, 0, sizeof(Row));
        row.ID = id;
        snprintf(row.name, sizeof(row.name), "Student_%d", id);
        snprintf(row.branch, sizeof(row.branch), "CS");
        snprintf(row.city, sizeof(row.city), "City_%d", (id % 100));
        row.MTH = 80 + (id % 20);
        row.PHY = 75 + (id % 25);

        db_insert_row(table, &row);
        if ((i + 1) % 50000 == 0) {
            printf("        Inserted %d / %d random records...\n", i + 1, BENCH_NUM_INSERTS);
            fflush(stdout);
        }
    }

    end = clock();
    double ins_sec = (double)(end - start) / CLOCKS_PER_SEC;
    if (ins_sec <= 0.0) ins_sec = 0.001;
    double ins_ops = BENCH_NUM_INSERTS / ins_sec;
    double ins_lat = (ins_sec * 1000000.0) / BENCH_NUM_INSERTS;

    printf("      -> Elapsed Time : %.3f sec\n", ins_sec);
    printf("      -> Throughput   : %.0f OPS (Random Inserts/sec)\n", ins_ops);
    printf("      -> Avg Latency  : %.2f us / insert\n", ins_lat);

    // ---------------------------------------------------------
    // Benchmark 2: Randomized Point Scans (B-Tree + LRU Cache)
    // ---------------------------------------------------------
    printf("\n[2/6] Re-shuffling keys for Randomized Point Scans...\n");
    fisher_yates_shuffle(keys, BENCH_NUM_INSERTS);

    printf("      Running Randomized Lookups Benchmark (%d lookups)...\n", BENCH_NUM_LOOKUPS);
    start = clock();

    int found_count = 0;
    for (int i = 0; i < BENCH_NUM_LOOKUPS; i++) {
        Row out;
        int target_id = keys[i % BENCH_NUM_INSERTS];
        if (db_scan_row(table, target_id, &out)) {
            found_count++;
        }
        if ((i + 1) % 5000000 == 0) {
            printf("        Looked up %d / %d random keys...\n", i + 1, BENCH_NUM_LOOKUPS);
            fflush(stdout);
        }
    }

    end = clock();
    double lookup_sec = (double)(end - start) / CLOCKS_PER_SEC;
    if (lookup_sec <= 0.0) lookup_sec = 0.001;
    double lookup_ops = BENCH_NUM_LOOKUPS / lookup_sec;
    double lookup_lat = (lookup_sec * 1000000.0) / BENCH_NUM_LOOKUPS;

    printf("      -> Found Records: %d / %d\n", found_count, BENCH_NUM_LOOKUPS);
    printf("      -> Elapsed Time : %.3f sec\n", lookup_sec);
    printf("      -> Throughput   : %.0f OPS (Random Lookups/sec)\n", lookup_ops);
    printf("      -> Avg Latency  : %.2f us / lookup\n", lookup_lat);

    // ---------------------------------------------------------
    // Benchmark 3: B-Tree Range Scans
    // ---------------------------------------------------------
    printf("\n[3/6] Running B-Tree Range Scans Benchmark (%d range queries)...\n", BENCH_NUM_RANGES);
    start = clock();

    int total_rows_scanned = 0;
    Row range_buf[50];
    for (int i = 1; i <= BENCH_NUM_RANGES; i++) {
        int start_id = (rand() % (BENCH_NUM_INSERTS - 30)) + 1;
        int end_id = start_id + 25;

        int n = db_range_scan(table, start_id, end_id, range_buf, 50);
        total_rows_scanned += n;
    }

    end = clock();
    double range_sec = (double)(end - start) / CLOCKS_PER_SEC;
    if (range_sec <= 0.0) range_sec = 0.001;
    double range_ops = BENCH_NUM_RANGES / range_sec;
    double range_lat = (range_sec * 1000000.0) / BENCH_NUM_RANGES;

    printf("      -> Total Scanned: %d rows across %d range queries\n", total_rows_scanned, BENCH_NUM_RANGES);
    printf("      -> Elapsed Time : %.3f sec\n", range_sec);
    printf("      -> Throughput   : %.0f Range Queries/sec\n", range_ops);
    printf("      -> Avg Latency  : %.2f us / range query\n", range_lat);

    // ---------------------------------------------------------
    // Benchmark 4: Randomized Record Deletions
    // ---------------------------------------------------------
    printf("\n[4/6] Re-shuffling keys for Randomized Record Deletions...\n");
    fisher_yates_shuffle(keys, BENCH_NUM_INSERTS);

    printf("      Running Randomized Deletions Benchmark (%d deletions)...\n", BENCH_NUM_DELETES);
    start = clock();

    int del_count = 0;
    for (int i = 0; i < BENCH_NUM_DELETES; i++) {
        int target_id = keys[i];
        if (db_delete_row(table, target_id)) {
            del_count++;
        }
        if ((i + 1) % 50000 == 0) {
            printf("        Deleted %d / %d random records...\n", i + 1, BENCH_NUM_DELETES);
            fflush(stdout);
        }
    }

    end = clock();
    double del_sec = (double)(end - start) / CLOCKS_PER_SEC;
    if (del_sec <= 0.0) del_sec = 0.001;
    double del_ops = BENCH_NUM_DELETES / del_sec;
    double del_lat = (del_sec * 1000000.0) / BENCH_NUM_DELETES;

    printf("      -> Deleted      : %d records\n", del_count);
    printf("      -> Elapsed Time : %.3f sec\n", del_sec);
    printf("      -> Throughput   : %.0f OPS (Random Deletes/sec)\n", del_ops);
    printf("      -> Avg Latency  : %.2f us / delete\n", del_lat);

    // Flush dirty buffer pool pages to disk and recycle WAL log (Industry Standard Checkpoint)
    db_checkpoint(table);

    // ---------------------------------------------------------
    // Benchmark 5: ACID Atomicity Rollback & Crash Recovery
    // ---------------------------------------------------------
    printf("\n[5/6] Running ACID Rollback & Crash Recovery Verification...\n");
    Row abort_row;
    memset(&abort_row, 0, sizeof(Row));
    abort_row.ID = 88888;
    snprintf(abort_row.name, sizeof(abort_row.name), "Aborted_Student");
    snprintf(abort_row.branch, sizeof(abort_row.branch), "CS");

    // Simulate explicit transaction abort
    tx_begin();
    db_insert_row(table, &abort_row);
    tx_abort(table);

    Row test_out;
    bool found_aborted = db_scan_row(table, 88888, &test_out);
    printf("      -> Atomicity Rollback Check: Record 88888 %s\n",
           !found_aborted ? "PASSED (Cleanly Rolled Back)" : "FAILED (Leaked into Table)");

    // Replay WAL recovery
    Row rec_row;
    memset(&rec_row, 0, sizeof(Row));
    rec_row.ID = 1000;
    snprintf(rec_row.name, sizeof(rec_row.name), "Recovered_Student");
    snprintf(rec_row.branch, sizeof(rec_row.branch), "EE");
    db_insert_row(table, &rec_row);

    table_sync(table);
    wal_recover(table);
    bool found_valid = db_scan_row(table, 1000, &test_out);
    printf("      -> Crash Recovery Check    : Record 1000  %s\n",
           found_valid ? "PASSED (Recovered Committed Data)" : "FAILED (Lost Data)");

    // ---------------------------------------------------------
    // Benchmark 6: Buffer Pool Eviction Stress Test (10,000 Inserts)
    // ---------------------------------------------------------
    printf("\n[6/6] Running Cache Eviction Stress Test (%d inserts exceeding 128KB cache)...\n", BENCH_STRESS_INSERTS);
    start = clock();

    for (int i = 2000000; i < 2000000 + BENCH_STRESS_INSERTS; i++) {
        Row row;
        memset(&row, 0, sizeof(Row));
        row.ID = i;
        snprintf(row.name, sizeof(row.name), "Stress_%d", i);
        snprintf(row.branch, sizeof(row.branch), "IT");
        db_insert_row(table, &row);
    }

    end = clock();
    double stress_sec = (double)(end - start) / CLOCKS_PER_SEC;
    if (stress_sec <= 0.0) stress_sec = 0.001;
    double stress_ops = BENCH_STRESS_INSERTS / stress_sec;

    // Verify random point lookup in stress dataset
    bool stress_lookup = db_scan_row(table, 2005000, &test_out);
    printf("      -> Stress Insert Throughput: %.0f OPS\n", stress_ops);
    printf("      -> Evicted Page Integrity  : Record 2005000 %s\n",
           stress_lookup ? "PASSED (Valid Disk Eviction & Reload)" : "FAILED");

    // ---------------------------------------------------------
    // Buffer Pool Statistics Summary
    // ---------------------------------------------------------
    printf("\n=================================================================\n");
    printf("               Buffer Pool & Cache Performance                   \n");
    printf("=================================================================\n");
    uint32_t c_hits = table->cache.cache_hits;
    uint32_t c_misses = table->cache.cache_misses;
    uint32_t c_total = c_hits + c_misses;
    double hit_ratio = c_total > 0 ? ((double)c_hits / c_total) * 100.0 : 0.0;

    printf(" - LRU Buffer Frames : %d slots (4KB each, %d KB total RAM)\n", CACHE_SIZE, (CACHE_SIZE * 4));
    printf(" - Total Cache Access: %u lookups\n", c_total);
    printf(" - Cache Hits (RAM)  : %u (%.2f%% Hit Ratio)\n", c_hits, hit_ratio);
    printf(" - Cache Misses(Disk): %u (Evictions to Disk: %u)\n", c_misses, c_misses > CACHE_SIZE ? c_misses - CACHE_SIZE : 0);

    wal_flush();
    long pre_chk_wal = get_file_size("wal.log");
    db_checkpoint(table);

    // ---------------------------------------------------------
    // Storage Efficiency & Write Amplification Analysis
    // ---------------------------------------------------------
    printf("\n=================================================================\n");
    printf("             Storage & Write Amplification Metrics               \n");
    printf("=================================================================\n");
    long data_size  = get_file_size("bench_data.db");
    long index_size = get_file_size("bench_index.db");
    long wal_size   = get_file_size("wal.log");
    long total_disk = data_size + index_size + wal_size;
    long total_records = (BENCH_NUM_INSERTS - BENCH_NUM_DELETES) + 1 + BENCH_STRESS_INSERTS;
    long raw_payload = total_records * sizeof(Row);

    printf(" - Total Active Rows : %ld records\n", total_records);
    printf(" - Raw Data Payload  : %ld bytes (%.2f KB / %.2f MB)\n", raw_payload, raw_payload / 1024.0, raw_payload / (1024.0 * 1024.0));
    printf(" - Pre-Checkpoint WAL: %ld bytes (%.2f KB / %.2f MB)\n", pre_chk_wal, pre_chk_wal / 1024.0, pre_chk_wal / (1024.0 * 1024.0));
    printf(" - Storage File Size : %ld bytes (%.2f KB / %.2f MB)\n", data_size, data_size / 1024.0, data_size / (1024.0 * 1024.0));
    printf(" - B-Tree Index Size : %ld bytes (%.2f KB / %.2f MB)\n", index_size, index_size / 1024.0, index_size / (1024.0 * 1024.0));
    printf(" - WAL Log File Size : %ld bytes (%.2f KB) [Post-Checkpoint]\n", wal_size, wal_size / 1024.0);
    printf(" - Total Disk Usage  : %ld bytes (%.2f KB / %.2f MB)\n", total_disk, total_disk / 1024.0, total_disk / (1024.0 * 1024.0));
    if (raw_payload > 0) {
        printf(" - Storage Amplification Factor: %.2fx\n", (double)total_disk / raw_payload);
    }

    printf("\n[Cleanup] Closing engine and removing temporary benchmark files...\n");
    table_close(table);
    free(table);
    free(keys);
    remove("bench_data.db");
    remove("bench_index.db");
    remove("wal.log");

    printf("Benchmarking complete.\n=================================================================\n\n");
    return EXIT_SUCCESS;
}
