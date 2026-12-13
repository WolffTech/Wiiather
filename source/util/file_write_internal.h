#pragma once
#include <stdbool.h>
#include <stddef.h>

typedef struct {
	int (*rename_fn)(const char *oldpath, const char *newpath);
	int (*remove_fn)(const char *path);
} FileWriteOps;

bool file_write_pair_ops(const char *path1, const void *data1, size_t len1,
			 const char *path2, const void *data2, size_t len2,
			 const FileWriteOps *ops);
