#include <errno.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>

#include "util/file_write.h"
#include "util/file_write_internal.h"

static int failures;

#define CHECK(cond)                                                          \
	do {                                                                 \
		if (!(cond)) {                                               \
			fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #cond); \
			failures++;                                          \
		}                                                            \
	} while (0)

static char dir[64];
static char pem_path[128], pem_tmp[128], pem_bak[128];
static char sig_path[128], sig_tmp[128], sig_bak[128];

static const char *fail_rename_old_a;
static const char *fail_rename_new_a;
static const char *fail_rename_old_b;
static const char *fail_rename_new_b;

static void reset_rename_faults(void)
{
	fail_rename_old_a = NULL;
	fail_rename_new_a = NULL;
	fail_rename_old_b = NULL;
	fail_rename_new_b = NULL;
}

static bool path_exists(const char *path)
{
	struct stat st;
	return stat(path, &st) == 0;
}

static void write_raw(const char *path, const char *text)
{
	FILE *f = fopen(path, "wb");
	CHECK(f != NULL);
	if (!f)
		return;
	size_t n = strlen(text);
	CHECK(fwrite(text, 1, n, f) == n);
	CHECK(fclose(f) == 0);
}

static bool file_equals(const char *path, const char *expected)
{
	FILE *f = fopen(path, "rb");
	if (!f)
		return false;
	char buf[256];
	size_t n = fread(buf, 1, sizeof buf - 1, f);
	bool eof = feof(f);
	fclose(f);
	if (!eof)
		return false;
	buf[n] = '\0';
	return strcmp(buf, expected) == 0;
}

static void clean_test_files(void)
{
	remove(pem_path);
	remove(pem_tmp);
	remove(pem_bak);
	remove(sig_path);
	remove(sig_tmp);
	remove(sig_bak);
}

static bool matches_fault(const char *oldpath, const char *newpath,
			  const char *target_old, const char *target_new)
{
	return target_old && target_new &&
	       strcmp(oldpath, target_old) == 0 &&
	       strcmp(newpath, target_new) == 0;
}

static int libfat_rename(const char *oldpath, const char *newpath)
{
	if (matches_fault(oldpath, newpath, fail_rename_old_a, fail_rename_new_a) ||
	    matches_fault(oldpath, newpath, fail_rename_old_b, fail_rename_new_b)) {
		errno = EIO;
		return -1;
	}
	if (!path_exists(oldpath)) {
		errno = ENOENT;
		return -1;
	}
	if (path_exists(newpath)) {
		errno = EEXIST;
		return -1;
	}
	return rename(oldpath, newpath);
}

static const FileWriteOps libfat_ops = {
	.rename_fn = libfat_rename,
	.remove_fn = remove,
};

static void test_fresh_and_replace_posix(void)
{
	clean_test_files();
	CHECK(file_write_pair(pem_path, "pem-v1", 6, sig_path, "sig-v1", 6));
	CHECK(file_equals(pem_path, "pem-v1"));
	CHECK(file_equals(sig_path, "sig-v1"));
	CHECK(!path_exists(pem_tmp) && !path_exists(pem_bak));
	CHECK(!path_exists(sig_tmp) && !path_exists(sig_bak));

	CHECK(file_write_pair(pem_path, "pem-v2", 6, sig_path, "sig-v2", 6));
	CHECK(file_equals(pem_path, "pem-v2"));
	CHECK(file_equals(sig_path, "sig-v2"));
	CHECK(!path_exists(pem_tmp) && !path_exists(pem_bak));
	CHECK(!path_exists(sig_tmp) && !path_exists(sig_bak));
}

static void test_libfat_strict_rename_and_stale_bak(void)
{
	clean_test_files();
	reset_rename_faults();
	write_raw(pem_path, "pem-old");
	write_raw(sig_path, "sig-old");
	write_raw(pem_bak, "stale-pem-bak");
	write_raw(sig_bak, "stale-sig-bak");

	CHECK(file_write_pair_ops(pem_path, "pem-new", 7, sig_path, "sig-new", 7, &libfat_ops));
	CHECK(file_equals(pem_path, "pem-new"));
	CHECK(file_equals(sig_path, "sig-new"));
	CHECK(!path_exists(pem_tmp) && !path_exists(pem_bak));
	CHECK(!path_exists(sig_tmp) && !path_exists(sig_bak));
}

static void test_full_disk_fwrite_and_fclose(void)
{
	clean_test_files();
	write_raw(pem_path, "pem-good");
	write_raw(sig_path, "sig-good");

	signal(SIGXFSZ, SIG_IGN);
	struct rlimit saved;
	CHECK(getrlimit(RLIMIT_FSIZE, &saved) == 0);
	struct rlimit tight = saved;
	tight.rlim_cur = 64;

	char large[32768];
	memset(large, 'A', sizeof large);
	char medium[256];
	memset(medium, 'B', sizeof medium);

	CHECK(setrlimit(RLIMIT_FSIZE, &tight) == 0);
	bool fwrite_ok = file_write_pair(pem_path, large, sizeof large, sig_path, "sig-new", 7);
	CHECK(setrlimit(RLIMIT_FSIZE, &saved) == 0);
	CHECK(!fwrite_ok);
	CHECK(file_equals(pem_path, "pem-good"));
	CHECK(file_equals(sig_path, "sig-good"));
	CHECK(!path_exists(pem_tmp) && !path_exists(pem_bak));
	CHECK(!path_exists(sig_tmp) && !path_exists(sig_bak));

	CHECK(setrlimit(RLIMIT_FSIZE, &tight) == 0);
	bool fclose_ok = file_write_pair(pem_path, medium, sizeof medium, sig_path, "sig-new", 7);
	CHECK(setrlimit(RLIMIT_FSIZE, &saved) == 0);
	CHECK(!fclose_ok);
	CHECK(file_equals(pem_path, "pem-good"));
	CHECK(file_equals(sig_path, "sig-good"));
	CHECK(!path_exists(pem_tmp) && !path_exists(pem_bak));
	CHECK(!path_exists(sig_tmp) && !path_exists(sig_bak));

	CHECK(setrlimit(RLIMIT_FSIZE, &tight) == 0);
	bool second_ok = file_write_pair(pem_path, "pem-fits", 8, sig_path, medium, sizeof medium);
	CHECK(setrlimit(RLIMIT_FSIZE, &saved) == 0);
	CHECK(!second_ok);
	CHECK(file_equals(pem_path, "pem-good"));
	CHECK(file_equals(sig_path, "sig-good"));
	CHECK(!path_exists(pem_tmp) && !path_exists(pem_bak));
	CHECK(!path_exists(sig_tmp) && !path_exists(sig_bak));
}

static void test_first_file_promotion_failure_rollback(void)
{
	clean_test_files();
	reset_rename_faults();
	write_raw(pem_path, "pem-old");
	write_raw(sig_path, "sig-old");

	fail_rename_old_a = pem_tmp;
	fail_rename_new_a = pem_path;
	CHECK(!file_write_pair_ops(pem_path, "pem-new", 7, sig_path, "sig-new", 7, &libfat_ops));
	reset_rename_faults();

	CHECK(file_equals(pem_path, "pem-old"));
	CHECK(file_equals(sig_path, "sig-old"));
	CHECK(!path_exists(pem_tmp) && !path_exists(pem_bak));
	CHECK(!path_exists(sig_tmp) && !path_exists(sig_bak));
}

static void test_partial_replacement_failure_rollback(void)
{
	clean_test_files();
	reset_rename_faults();
	write_raw(pem_path, "pem-old");
	write_raw(sig_path, "sig-old");

	fail_rename_old_a = sig_tmp;
	fail_rename_new_a = sig_path;
	CHECK(!file_write_pair_ops(pem_path, "pem-new", 7, sig_path, "sig-new", 7, &libfat_ops));
	reset_rename_faults();

	CHECK(file_equals(pem_path, "pem-old"));
	CHECK(file_equals(sig_path, "sig-old"));
	CHECK(!path_exists(pem_tmp) && !path_exists(pem_bak));
	CHECK(!path_exists(sig_tmp) && !path_exists(sig_bak));
}

static void test_partial_replacement_fresh_install_cleans_orphan(void)
{
	clean_test_files();
	reset_rename_faults();

	fail_rename_old_a = sig_tmp;
	fail_rename_new_a = sig_path;
	CHECK(!file_write_pair_ops(pem_path, "pem-new", 7, sig_path, "sig-new", 7, &libfat_ops));
	reset_rename_faults();

	CHECK(!path_exists(pem_path) && !path_exists(sig_path));
	CHECK(!path_exists(pem_tmp) && !path_exists(pem_bak));
	CHECK(!path_exists(sig_tmp) && !path_exists(sig_bak));
}

static void test_backup_phase_second_file_failure_rollback(void)
{
	clean_test_files();
	reset_rename_faults();
	write_raw(pem_path, "pem-old");
	write_raw(sig_path, "sig-old");

	fail_rename_old_a = sig_path;
	fail_rename_new_a = sig_bak;
	CHECK(!file_write_pair_ops(pem_path, "pem-new", 7, sig_path, "sig-new", 7, &libfat_ops));
	reset_rename_faults();

	CHECK(file_equals(pem_path, "pem-old"));
	CHECK(file_equals(sig_path, "sig-old"));
	CHECK(!path_exists(pem_tmp) && !path_exists(pem_bak));
	CHECK(!path_exists(sig_tmp) && !path_exists(sig_bak));
}

static void test_failed_rollback_preserves_backup_across_subsequent_updates(void)
{
	clean_test_files();
	reset_rename_faults();
	write_raw(pem_path, "pem-old");
	write_raw(sig_path, "sig-old");

	fail_rename_old_a = pem_tmp;
	fail_rename_new_a = pem_path;
	fail_rename_old_b = pem_bak;
	fail_rename_new_b = pem_path;
	CHECK(!file_write_pair_ops(pem_path, "pem-v2", 6, sig_path, "sig-v2", 6, &libfat_ops));
	reset_rename_faults();

	CHECK(!path_exists(pem_path));
	CHECK(file_equals(pem_bak, "pem-old"));
	CHECK(file_equals(sig_path, "sig-old"));
	CHECK(!path_exists(pem_tmp) && !path_exists(sig_tmp) && !path_exists(sig_bak));

	fail_rename_old_a = pem_tmp;
	fail_rename_new_a = pem_path;
	CHECK(!file_write_pair_ops(pem_path, "pem-v3", 6, sig_path, "sig-v3", 6, &libfat_ops));
	reset_rename_faults();

	CHECK(!path_exists(pem_path));
	CHECK(file_equals(pem_bak, "pem-old"));
	CHECK(file_equals(sig_path, "sig-old"));
	CHECK(!path_exists(pem_tmp) && !path_exists(sig_tmp) && !path_exists(sig_bak));

	CHECK(file_write_pair_ops(pem_path, "pem-v4", 6, sig_path, "sig-v4", 6, &libfat_ops));
	CHECK(file_equals(pem_path, "pem-v4"));
	CHECK(file_equals(sig_path, "sig-v4"));
	CHECK(!path_exists(pem_tmp) && !path_exists(pem_bak));
	CHECK(!path_exists(sig_tmp) && !path_exists(sig_bak));
}

static void test_path_truncation_and_invalid_args(void)
{
	clean_test_files();
	char overlong[600];
	memset(overlong, 'x', sizeof overlong - 1);
	overlong[sizeof overlong - 1] = '\0';

	CHECK(!file_write_pair(overlong, "a", 1, sig_path, "b", 1));
	CHECK(!file_write_pair(pem_path, "a", 1, overlong, "b", 1));
	CHECK(!file_write_pair("", "a", 1, sig_path, "b", 1));
	CHECK(!file_write_pair(pem_path, "a", 1, pem_path, "b", 1));
	CHECK(!file_write_pair(pem_path, NULL, 1, sig_path, "b", 1));
	CHECK(!path_exists(pem_path) && !path_exists(sig_path));
	CHECK(!path_exists(pem_tmp) && !path_exists(sig_tmp));
}

int main(void)
{
	snprintf(dir, sizeof dir, "/tmp/wiiather-test-XXXXXX");
	if (!mkdtemp(dir))
		return 1;
	snprintf(pem_path, sizeof pem_path, "%s/cacert.pem", dir);
	snprintf(pem_tmp, sizeof pem_tmp, "%s/cacert.pem.tmp", dir);
	snprintf(pem_bak, sizeof pem_bak, "%s/cacert.pem.bak", dir);
	snprintf(sig_path, sizeof sig_path, "%s/cacert.pem.sig", dir);
	snprintf(sig_tmp, sizeof sig_tmp, "%s/cacert.pem.sig.tmp", dir);
	snprintf(sig_bak, sizeof sig_bak, "%s/cacert.pem.sig.bak", dir);

	test_fresh_and_replace_posix();
	test_libfat_strict_rename_and_stale_bak();
	test_full_disk_fwrite_and_fclose();
	test_first_file_promotion_failure_rollback();
	test_partial_replacement_failure_rollback();
	test_partial_replacement_fresh_install_cleans_orphan();
	test_backup_phase_second_file_failure_rollback();
	test_failed_rollback_preserves_backup_across_subsequent_updates();
	test_path_truncation_and_invalid_args();

	clean_test_files();
	rmdir(dir);
	if (failures) {
		fprintf(stderr, "%d check(s) failed\n", failures);
		return 1;
	}
	puts("all tests passed");
	return 0;
}
