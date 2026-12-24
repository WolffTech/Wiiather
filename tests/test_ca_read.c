#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define CA_UPDATE_TEST_READ_FILE
#include "net/ca_update.c"

static int failures;

#define CHECK(cond)                                                          \
	do {                                                                 \
		if (!(cond)) {                                               \
			fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #cond); \
			failures++;                                          \
		}                                                            \
	} while (0)

static void write_bytes(const char *path, const void *data, size_t len)
{
	FILE *f = fopen(path, "wb");
	CHECK(f != NULL);
	if (!f)
		return;
	if (len > 0)
		CHECK(fwrite(data, 1, len, f) == len);
	CHECK(fclose(f) == 0);
}

int main(void)
{
	char dir[] = "/tmp/wiiather-ca-read-XXXXXX";
	if (!mkdtemp(dir))
		return 1;
	char path[128];
	snprintf(path, sizeof path, "%s/sample.bin", dir);

	size_t len = 999;
	CHECK(read_file(path, 16, &len) == NULL && len == 0);

	write_bytes(path, "", 0);
	len = 999;
	CHECK(read_file(path, 16, &len) == NULL && len == 0);

	const unsigned char payload[] = { 0x30, 0x00, 0x45, 0x02, 0x21, 0x00, 0xFF };
	write_bytes(path, payload, sizeof payload);

	char *got = read_file(path, sizeof payload + 1, &len);
	CHECK(got != NULL && len == sizeof payload && memcmp(got, payload, sizeof payload) == 0);
	free(got);

	len = 999;
	CHECK(read_file(path, sizeof payload, &len) == NULL && len == 0);

	len = 999;
	CHECK(read_file(path, sizeof payload - 1, &len) == NULL && len == 0);

	write_bytes(path, "x", 1);
	got = read_file(path, 2, &len);
	CHECK(got != NULL && len == 1 && got[0] == 'x');
	free(got);

	remove(path);
	rmdir(dir);

	if (failures) {
		fprintf(stderr, "%d check(s) failed\n", failures);
		return 1;
	}
	puts("all tests passed");
	return 0;
}
