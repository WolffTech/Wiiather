#pragma once
#include <stdbool.h>
#include <stddef.h>

bool file_write_pair(const char *path1, const void *data1, size_t len1,
		     const char *path2, const void *data2, size_t len2);
