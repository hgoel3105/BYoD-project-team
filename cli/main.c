#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "table.h"
#include "wal.h"

/*
 * CLI Helper: Flushes remaining characters in stdin input buffer.
 */
static void flush_stdin(void) {
    int c;
    while ((c = getchar()) != '\n' && c != EOF);
}

/*
 * CLI Helper: Safely reads a positive integer from stdin.
 */
static int cli_get_integer(const char* prompt) {
    char buffer[64];
    while (1) {
        printf("%s", prompt);
        if (!fgets(buffer, sizeof(buffer), stdin)) {
            clearerr(stdin);
            continue;
        }
        if (strchr(buffer, '\n') == NULL) {
            flush_stdin();
        } else {
            buffer[strcspn(buffer, "\n")] = '\0';
        }
        if (strlen(buffer) == 0) continue;

        char* endptr;
        long val = strtol(buffer, &endptr, 10);
        if (*endptr == '\0' && val >= 0) {
            return (int)val;
        }
        printf("Invalid input. Please enter a positive integer.\n");
    }
}

/*
 * CLI Helper: Safely reads a string from stdin up to max_len characters.
 */
static void cli_get_string(const char* prompt, char* dest, size_t max_len) {
    char buffer[256];
    while (1) {
        printf("%s", prompt);
        if (!fgets(buffer, sizeof(buffer), stdin)) {
            clearerr(stdin);
            continue;
        }
        if (strchr(buffer, '\n') == NULL) {
            flush_stdin();
        } else {
            buffer[strcspn(buffer, "\n")] = '\0';
        }
        if (strlen(buffer) == 0) {
            printf("Input cannot be empty.\n");
            continue;
        }
        strncpy(dest, buffer, max_len - 1);
        dest[max_len - 1] = '\0';
        break;
    }
}

/*
 * CLI Layer: Collects all row fields from user prompts.
 */
static bool cli_collect_row(Row* row) {
    memset(row, 0, sizeof(Row));
    row->ID = cli_get_integer("Enter Student ID (integer): ");
    cli_get_string("Enter Student Name (max 19 chars): ", row->name, NAME_SIZE);
    cli_get_string("Enter Branch acronym (max 3 chars): ", row->branch, BRANCH_SIZE);
    cli_get_string("Enter City name (max 11 chars): ", row->city, CITY_SIZE);

    row->MTH = cli_get_integer("Enter Math (MTH) marks: ");
    row->PHY = cli_get_integer("Enter Physics (PHY) marks: ");
    row->CHM = cli_get_integer("Enter Chemistry (CHM) marks: ");
    row->TA  = cli_get_integer("Enter TA marks: ");
    row->LIF = cli_get_integer("Enter Life Sciences (LIF) marks: ");
    return true;
}

int main(void) {
    Table* table = (Table*)malloc(sizeof(Table));
    if (!table) {
        fprintf(stderr, "Fatal Error: Memory allocation failed for table structure.\n");
        return EXIT_FAILURE;
    }

    printf("Initializing Row Store Database Engine...\n");
    if (!table_open(table, "student_data.db", "student_index.db")) {
        fprintf(stderr, "Fatal Error: Could not open database storage files.\n");
        free(table);
        return EXIT_FAILURE;
    }

    wal_recover(table);

    printf("Database successfully opened.\n");
    printf(" - Storage File: student_data.db\n");
    printf(" - B-Tree Index: student_index.db\n");
    printf(" - Buffer Pool : %d LRU cache frames initialized\n", CACHE_SIZE);

    while (1) {
        printf("\n=== Database Operation Menu ===\n");
        printf("1. Insert New Student Record\n");
        printf("2. Delete Record by ID\n");
        printf("3. Point Scan (Exact ID Lookup)\n");
        printf("4. Range Scan (Find ID between Start & End)\n");
        printf("5. Print Full Table Contents\n");
        printf("6. Display B-Tree LRU Cache Statistics\n");
        printf("7. Sync & Exit\n");

        int choice = cli_get_integer("Select choice (1-7): ");

        switch (choice) {
            case 1: {
                Row new_row;
                printf("\n--- Insert Record ---\n");
                if (cli_collect_row(&new_row)) {
                    if (db_insert_row(table, &new_row)) {
                        printf("Success: Record ID %d inserted into database.\n", new_row.ID);
                    } else {
                        printf("Failure: Could not insert record ID %d.\n", new_row.ID);
                    }
                }
                break;
            }
            case 2: {
                printf("\n--- Delete Record ---\n");
                int id = cli_get_integer("Enter Student ID to delete: ");
                if (db_delete_row(table, id)) {
                    printf("Success: Record ID %d deleted.\n", id);
                } else {
                    printf("Failure: Could not delete record ID %d.\n", id);
                }
                break;
            }
            case 3: {
                printf("\n--- Point Scan (Exact Lookup) ---\n");
                int id = cli_get_integer("Enter Student ID to scan: ");
                Row found;
                if (db_scan_row(table, id, &found)) {
                    printf("\nRecord Found via B-Tree Index:\n");
                    printf("  ID     : %d\n", found.ID);
                    printf("  Name   : %s\n", found.name);
                    printf("  Branch : %s\n", found.branch);
                    printf("  City   : %s\n", found.city);
                    printf("  Marks  : MTH=%d, PHY=%d, CHM=%d, TA=%d, LIF=%d\n",
                           found.MTH, found.PHY, found.CHM, found.TA, found.LIF);
                } else {
                    printf("No record found with ID %d.\n", id);
                }
                break;
            }
            case 4: {
                printf("\n--- B-Tree Index Range Scan ---\n");
                int start_id = cli_get_integer("Enter Start ID (inclusive): ");
                int end_id   = cli_get_integer("Enter End ID (inclusive)  : ");
                if (start_id > end_id) {
                    printf("Error: Start ID must be less than or equal to End ID.\n");
                    break;
                }
                Row results[100];
                int found_count = db_range_scan(table, start_id, end_id, results, 100);
                printf("\nRange Scan Results (%d records found between ID %d and %d):\n", found_count, start_id, end_id);
                for (int i = 0; i < found_count; i++) {
                    Row* r = &results[i];
                    printf("  [%2d] ID: %-5d | Name: %-18s | Branch: %-4s | City: %-10s\n",
                           i + 1, r->ID, r->name, r->branch, r->city);
                }
                break;
            }
            case 5:
                db_print_table(table);
                break;
            case 6:
                printf("\n--- Buffer Pool Stats ---\n");
                cache_print_stats(&table->cache);
                break;
            case 7:
                printf("\nSyncing dirty buffers to disk...\n");
                table_close(table);
                free(table);
                printf("Database shutdown complete\n");
                return EXIT_SUCCESS;
            default:
                printf("Invalid option. Please enter a number between 1 and 7.\n");
        }
    }
}
