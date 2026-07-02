# Prepend MinGW bin directory to PATH during build to avoid Windows DLL conflicts
export PATH := C:/msys64/ucrt64/bin;$(PATH)

CC = gcc
CFLAGS = -Wall -Wextra -Iheaders

ENGINE_SRCS = source_code/storage/table_disk.c \
              source_code/storage/bitmap.c \
              source_code/index/btree.c \
              source_code/buffer/page_cache.c \
              source_code/recovery/wal.c \
              source_code/execution/table_api.c

ENGINE_OBJS = $(ENGINE_SRCS:.c=.o)

CLI_SRC = cli/main.c
CLI_OBJ = $(CLI_SRC:.c=.o)

BENCH_SRC = benchmarks/benchmark.c
BENCH_OBJ = $(BENCH_SRC:.c=.o)

TARGET_CLI = row_store.exe
TARGET_BENCH = benchmark.exe

all: $(TARGET_CLI) $(TARGET_BENCH)

$(TARGET_CLI): $(ENGINE_OBJS) $(CLI_OBJ)
	$(CC) $(CFLAGS) -o $@ $^

$(TARGET_BENCH): $(ENGINE_OBJS) $(BENCH_OBJ)
	$(CC) $(CFLAGS) -o $@ $^

%.o: %.c
	$(CC) $(CFLAGS) -c $< -o $@

clean:
	-del /F /S /Q *.o *.exe 2>nul || rm -f $(ENGINE_OBJS) $(CLI_OBJ) $(BENCH_OBJ) $(TARGET_CLI) $(TARGET_BENCH)

.PHONY: all clean
