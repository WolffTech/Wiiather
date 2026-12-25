#include "radar_fetch.h"

#include <png.h>
#include <stdio.h>
#include <string.h>

#include "net/https.h"

// The composite is 6000 pixels wide.
#define MAX_SOURCE_WIDTH 8192

typedef struct {
	const unsigned char *data;
	size_t len, pos;
} PngSource;

static void read_png(png_structp png, png_bytep out, size_t len)
{
	PngSource *src = png_get_io_ptr(png);
	if (len > src->len - src->pos)
		png_error(png, "truncated");
	memcpy(out, src->data + src->pos, len);
	src->pos += len;
}

// Decodes only the rows the crop needs, so the 6000x2600 composite is never
// held whole. Errors longjmp out to decode().
static bool decode_rows(png_structp png, png_infop info, double lat, double lon, RadarImage *out)
{
	png_read_info(png, info);
	if (png_get_color_type(png, info) != PNG_COLOR_TYPE_PALETTE ||
		png_get_interlace_type(png, info) != PNG_INTERLACE_NONE)
		return false;
	png_colorp palette;
	int count;
	if (!png_get_PLTE(png, info, &palette, &count))
		return false;
	uint8_t rgb[256][3];
	for (int i = 0; i < count && i < 256; i++) {
		rgb[i][0] = palette[i].red;
		rgb[i][1] = palette[i].green;
		rgb[i][2] = palette[i].blue;
	}
	uint8_t remap[256];
	if (!radar_palette(rgb, count, out, remap))
		return false;

	png_set_packing(png); // one byte per pixel at any bit depth
	png_read_update_info(png, info);
	static png_byte row[MAX_SOURCE_WIDTH];
	if (png_get_rowbytes(png, info) > sizeof row)
		return false;
	static RadarCrop crop;
	radar_crop(lat, lon, png_get_image_width(png, info), png_get_image_height(png, info), &crop);
	size_t j = 0;
	for (int32_t y = 0; j < RADAR_HEIGHT && crop.src_y[j] >= 0; y++) {
		png_read_row(png, row, NULL);
		for (; j < RADAR_HEIGHT && crop.src_y[j] == y; j++) {
			for (size_t i = 0; i < RADAR_WIDTH; i++)
				out->pixels[j][i] = crop.src_x[i] < 0 ? 0 : remap[row[crop.src_x[i]]];
		}
	}
	// Past the bottom of ws4kp's canvas.
	memset(out->pixels[j], 0, (RADAR_HEIGHT - j) * sizeof out->pixels[0]);
	return true;
}

static bool decode(const HttpResponse *res, double lat, double lon, RadarImage *out)
{
	png_structp png = png_create_read_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
	png_infop info = png ? png_create_info_struct(png) : NULL;
	PngSource src = { (const unsigned char *)res->body, res->len, 0 };
	bool ok = false;
	if (info && !setjmp(png_jmpbuf(png))) {
		png_set_read_fn(png, &src, read_png);
		ok = decode_rows(png, info, lat, lon, out);
	}
	png_destroy_read_struct(&png, &info, NULL);
	return ok;
}

typedef enum { IMAGE_OK, IMAGE_UNAVAILABLE, IMAGE_FAILED } ImageResult;

static ImageResult get_image(double lat, double lon, time_t time, RadarImage *out, char *error, size_t error_len)
{
	char url[RADAR_URL_SIZE];
	radar_url(time, url);
	HttpResponse res;
	if (!https_get(url, "image/png", &res, error, error_len))
		return IMAGE_FAILED;
	ImageResult result = IMAGE_OK;
	if (res.status != 200) {
		snprintf(error, error_len, "HTTP %d from radar archive", res.status);
		result = res.status == 404 ? IMAGE_UNAVAILABLE : IMAGE_FAILED;
	} else if (!decode(&res, lat, lon, out)) {
		snprintf(error, error_len, "Could not decode radar PNG.");
		result = IMAGE_UNAVAILABLE;
	}
	http_response_free(&res);
	out->time = time;
	return result;
}

bool radar_fetch(double lat, double lon, time_t now, RadarImages *images, RadarRequest *request)
{
	static RadarImage image;
	time_t newest = radar_newest(images, now);
	size_t position = 1;
	for (;;) {
		RadarTimes missing = radar_missing(images, newest);
		if (!missing.count)
			return true;
		if (!request->progress(position, position - 1 + missing.count, request->context))
			return false;
		time_t t = missing.times[missing.count - 1];
		char error[sizeof request->error] = "";
		ImageResult result = get_image(lat, lon, t, &image, error, sizeof error);
		if (result == IMAGE_OK) {
			radar_store(images, &image);
			request->publish(images, request->context);
			position++;
			continue;
		}
		if (result == IMAGE_UNAVAILABLE) {
			if (t != newest)
				return true;
			if (radar_skip_newest(&newest, now))
				continue;
		}
		request->failed_image = position;
		snprintf(request->error, sizeof request->error, "%s", error);
		return result == IMAGE_UNAVAILABLE;
	}
}
