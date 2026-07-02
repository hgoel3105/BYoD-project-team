#ifndef ROW_H
#define ROW_H

/*
 * Schema Definitions for Row Store Database
 * Each row represents a student record with fixed-length fields
 * to guarantee an exact 60-byte binary size.
 */

#define NAME_SIZE 20
#define BRANCH_SIZE 4
#define CITY_SIZE 12

// Fixed-size row struct (Total: 4 + 20 + 4 + 12 + 5*4 = 60 bytes)
typedef struct {
    int ID;                  // Student Primary Key ID (4 bytes)
    char name[NAME_SIZE];    // Student name string (20 bytes)
    char branch[BRANCH_SIZE];// Student branch acronym (4 bytes)
    char city[CITY_SIZE];    // Student home city string (12 bytes)
    
    // Academic course marks (5 * 4 = 20 bytes)
    int MTH;
    int PHY;
    int CHM;
    int TA;
    int LIF;
} Row;

#endif // ROW_H
