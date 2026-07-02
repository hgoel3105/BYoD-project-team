# BYoD: Custom Relational Database Storage Engine

BYoD is a custom, ACID-compliant relational database storage engine built from scratch in C/C++. It implements fixed-size slotted page storage, B-Tree primary indexing, LRU buffer caching, and write-ahead logging with crash recovery.

## Architecture Overview

The engine operates across four primary subsystems to balance low-latency execution with strict durability guarantees:

- **Slotted Page Storage Layer (`source_code/storage`)**: Manages physical disk I/O using fixed 4KB page structures. Each page utilizes a bitmap header to track up to 68 slotted records, maintaining high storage density and deterministic access patterns.
- **B-Tree Primary Index (`source_code/index`)**: Implements a disk-backed B-Tree data structure for primary key lookups (`O(log N)` complexity) and ordered range scans. Handles node splitting, underflow redistribution, and structural merging during deletions.
- **LRU Buffer Pool (`source_code/buffer`)**: A 128KB in-memory page cache (32 frames of 4KB) that buffers frequently accessed B-Tree nodes. Employs a Least Recently Used (LRU) replacement policy to minimize physical disk I/O under memory pressure.
- **Write-Ahead Logging & Checkpointing (`source_code/recovery`)**: Guarantees atomicity and durability through physical delta logging (`WALRecordHeader` + dynamic binary payload) verified via 32-bit FNV-1a checksums. A 4-phase checkpointing architecture forces kernel disk synchronization (`_commit`/`fsync`) and periodically truncates the log file to reclaim disk space and maintain low storage amplification.

## Build & Run

### Prerequisites
- Windows OS with MinGW/GCC toolchain installed (`mingw32-make` and `gcc`).

### Building the Engine
Open a terminal in the project root directory and run:

```powershell
mingw32-make clean
mingw32-make
```

### Running the Benchmarking Suite
To execute the automated performance, durability, and stress testing suite:

```powershell
.\benchmark.exe
```

### Running the Interactive CLI
To launch the interactive command-line interface for manual record manipulation:

```powershell
.\row_store.exe
```
