#include "file_write.h"
#include "file_write_internal.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#define PATH_BUF_SIZE 512

typedef struct {
	const char *path;
	const void *data;
	size_t len;
	char tmp[PATH_BUF_SIZE];
	char bak[PATH_BUF_SIZE];
	bool backed_up;
} TargetFile;

static bool build_derived_paths(TargetFile *t)
{
	if (!t->path || !t->path[0])
		return false;
	int tmp_len = snprintf(t->tmp, sizeof t->tmp, "%s.tmp", t->path);
	int bak_len = snprintf(t->bak, sizeof t->bak, "%s.bak", t->path);
	return tmp_len > 0 && (size_t)tmp_len < sizeof t->tmp &&
	       bak_len > 0 && (size_t)bak_len < sizeof t->bak;
}

static bool stage_file(const TargetFile *t, const FileWriteOps *ops)
{
	FILE *f = fopen(t->tmp, "wb");
	if (!f)
		return false;
	bool ok = t->len == 0 || fwrite(t->data, 1, t->len, f) == t->len;
	ok = fclose(f) == 0 && ok;
	if (!ok)
		ops->remove_fn(t->tmp);
	return ok;
}

static bool backup_existing(TargetFile *t, const FileWriteOps *ops)
{
	struct stat st;
	if (stat(t->path, &st) != 0)
		return errno == ENOENT;
	if (ops->remove_fn(t->bak) != 0 && errno != ENOENT)
		return false;
	if (ops->rename_fn(t->path, t->bak) != 0)
		return false;
	t->backed_up = true;
	return true;
}

static void restore_backups(const TargetFile targets[2], const FileWriteOps *ops)
{
	for (size_t i = 0; i < 2; i++) {
		if (targets[i].backed_up)
			ops->rename_fn(targets[i].bak, targets[i].path);
	}
}

bool file_write_pair_ops(const char *path1, const void *data1, size_t len1,
			 const char *path2, const void *data2, size_t len2,
			 const FileWriteOps *ops)
{
	if (!ops || !ops->rename_fn || !ops->remove_fn)
		return false;
	if ((len1 > 0 && !data1) || (len2 > 0 && !data2))
		return false;

	TargetFile targets[2] = {
		{ .path = path1, .data = data1, .len = len1 },
		{ .path = path2, .data = data2, .len = len2 },
	};

	for (size_t i = 0; i < 2; i++) {
		if (!build_derived_paths(&targets[i]))
			return false;
	}
	if (strcmp(path1, path2) == 0)
		return false;

	for (size_t i = 0; i < 2; i++) {
		if (!stage_file(&targets[i], ops)) {
			for (size_t j = 0; j < i; j++)
				ops->remove_fn(targets[j].tmp);
			return false;
		}
	}

	for (size_t i = 0; i < 2; i++) {
		if (!backup_existing(&targets[i], ops)) {
			restore_backups(targets, ops);
			for (size_t j = 0; j < 2; j++)
				ops->remove_fn(targets[j].tmp);
			return false;
		}
	}

	for (size_t i = 0; i < 2; i++) {
		if (ops->rename_fn(targets[i].tmp, targets[i].path) != 0) {
			for (size_t j = 0; j < i; j++)
				ops->remove_fn(targets[j].path);
			restore_backups(targets, ops);
			for (size_t j = i; j < 2; j++)
				ops->remove_fn(targets[j].tmp);
			return false;
		}
	}

	for (size_t i = 0; i < 2; i++)
		ops->remove_fn(targets[i].bak);
	return true;
}

bool file_write_pair(const char *path1, const void *data1, size_t len1,
		     const char *path2, const void *data2, size_t len2)
{
	const FileWriteOps ops = {
		.rename_fn = rename,
		.remove_fn = remove,
	};
	return file_write_pair_ops(path1, data1, len1, path2, data2, len2, &ops);
}
