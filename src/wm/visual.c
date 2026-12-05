#include "wm/visual.h"
#include "wm/wm.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wld/pixman.h>
#include <wld/wld.h>

#define SYRO_CURSOR_SIZE      24u
#define SYRO_CURSOR_HOTSPOT   12
#define SYRO_DECOR_TILE_SPAN  16u

#define SYRO_MAC_TL_MIN_W     76u
#define SYRO_MAC_TR_MIN_W     14u
#define SYRO_MAC_BOT_CORNER_W 12u
#define SYRO_MAC_TOP_RADIUS   10.0
#define SYRO_MAC_BOT_RADIUS   8.0
#define SYRO_MAC_BTN_X_CLOSE  18.0
#define SYRO_MAC_BTN_X_CENTER 38.0
#define SYRO_MAC_BTN_X_MAX    58.0
#define SYRO_MAC_BTN_RADIUS   5.5
#define SYRO_MAC_BTN_HIT_R    8.0

struct decor_palette {
	uint32_t base;
	uint32_t top_grad;
	uint32_t bot_grad;
	uint32_t outer_rim;
	uint32_t inner_hi;
	uint32_t divider;
	bool active;
};

struct rgba_f {
	double r;
	double g;
	double b;
	double a;
};

typedef void (*wld_draw_fn)(struct wld_renderer *renderer, uint32_t w,
                            uint32_t h, const void *ctx);

static uint32_t
clamp_u8(int val)
{
	if (val < 0) {
		return 0u;
	}
	if (val > 255) {
		return 255u;
	}
	return (uint32_t)val;
}

static uint32_t
shade_opaque(uint32_t argb, int delta)
{
	uint32_t r = clamp_u8((int)((argb >> 16) & 0xffu) + delta);
	uint32_t g = clamp_u8((int)((argb >> 8) & 0xffu) + delta);
	uint32_t b = clamp_u8((int)(argb & 0xffu) + delta);

	return 0xff000000u | (r << 16) | (g << 8) | b;
}

static uint32_t
lerp_opaque(uint32_t a, uint32_t b, double t)
{
	double ar;
	double ag;
	double ab;
	double br;
	double bg;
	double bb;

	if (t <= 0.0) {
		return a | 0xff000000u;
	}
	if (t >= 1.0) {
		return b | 0xff000000u;
	}
	ar = (double)((a >> 16) & 0xffu);
	ag = (double)((a >> 8) & 0xffu);
	ab = (double)(a & 0xffu);
	br = (double)((b >> 16) & 0xffu);
	bg = (double)((b >> 8) & 0xffu);
	bb = (double)(b & 0xffu);

	return 0xff000000u |
	       (clamp_u8((int)lround(ar + (br - ar) * t)) << 16) |
	       (clamp_u8((int)lround(ag + (bg - ag) * t)) << 8) |
	       clamp_u8((int)lround(ab + (bb - ab) * t));
}

static uint32_t
pack_premul_rgba(struct rgba_f c)
{
	double a = c.a;
	uint32_t au;
	uint32_t ru;
	uint32_t gu;
	uint32_t bu;

	if (a <= 0.0) {
		return 0x00000000u;
	}
	if (a > 1.0) {
		a = 1.0;
	}
	au = clamp_u8((int)lround(a * 255.0));
	ru = clamp_u8((int)lround(c.r * a));
	gu = clamp_u8((int)lround(c.g * a));
	bu = clamp_u8((int)lround(c.b * a));
	return (au << 24) | (ru << 16) | (gu << 8) | bu;
}

static struct rgba_f
rgb_from_u32(uint32_t argb, double a)
{
	struct rgba_f c = {
		.r = (double)((argb >> 16) & 0xffu),
		.g = (double)((argb >> 8) & 0xffu),
		.b = (double)(argb & 0xffu),
		.a = a,
	};
	return c;
}

static struct decor_palette
make_palette(uint32_t base_color, bool active)
{
	struct decor_palette pal;
	uint32_t base = 0xff000000u | (base_color & 0x00ffffffu);

	pal.base = base;
	pal.active = active;
	if (active) {
		pal.top_grad = shade_opaque(base, 12);
		pal.bot_grad = shade_opaque(base, -5);
		pal.outer_rim = shade_opaque(base, 40);
		pal.inner_hi = shade_opaque(base, 22);
		pal.divider = shade_opaque(base, -18);
	} else {
		pal.top_grad = shade_opaque(base, 5);
		pal.bot_grad = shade_opaque(base, -2);
		pal.outer_rim = shade_opaque(base, 24);
		pal.inner_hi = shade_opaque(base, 10);
		pal.divider = shade_opaque(base, -12);
	}
	return pal;
}

static uint32_t
titlebar_fill_at_y(const struct decor_palette *pal, double y, double h)
{
	double t = (h > 1.0) ? (y / (h - 1.0)) : 0.0;

	return lerp_opaque(pal->top_grad, pal->bot_grad, t);
}

static double
top_corner_radius(uint32_t top_h, uint32_t corner_w)
{
	double r = SYRO_MAC_TOP_RADIUS;

	if ((double)top_h * 0.45 < r) {
		r = (double)top_h * 0.45;
	}
	if ((double)corner_w - 1.0 < r) {
		r = (double)corner_w - 1.0;
	}
	return r > 1.5 ? r : 0.0;
}

static double
bottom_corner_radius(uint32_t bot_h, uint32_t corner_w)
{
	double r = SYRO_MAC_BOT_RADIUS;

	if ((double)bot_h - 0.5 < r) {
		r = (double)bot_h - 0.5;
	}
	if ((double)corner_w - 0.5 < r) {
		r = (double)corner_w - 0.5;
	}
	return r > 1.5 ? r : 0.0;
}

static uint32_t
traffic_light_sample(const struct decor_palette *pal, double sx, double sy,
                     double cy, uint32_t fallback_rgb)
{
	static const double centers[3] = {
		SYRO_MAC_BTN_X_CLOSE,
		SYRO_MAC_BTN_X_CENTER,
		SYRO_MAC_BTN_X_MAX,
	};
	static const uint32_t active_fill[3] = {
		0xffff5f57u, /* close (red) */
		0xfffebc2eu, /* center (yellow) */
		0xff28c840u, /* maximize (green) */
	};
	static const uint32_t active_stroke[3] = {
		0xffe0443eu,
		0xffd89e24u,
		0xff1aab29u,
	};
	const uint32_t inactive_fill = 0xff464a54u;
	const uint32_t inactive_stroke = 0xff363a42u;

	for (size_t i = 0; i < 3; i++) {
		double dx = sx - centers[i];
		double dy = sy - cy;
		double d = hypot(dx, dy);

		if (d <= SYRO_MAC_BTN_RADIUS) {
			uint32_t fill =
				pal->active ? active_fill[i] : inactive_fill;
			uint32_t stroke = pal->active ? active_stroke[i]
			                              : inactive_stroke;

			if (d >= SYRO_MAC_BTN_RADIUS - 0.9) {
				return stroke;
			}
			if (pal->active && dy < -1.5 && d < 3.6) {
				return shade_opaque(fill, 18);
			}
			return fill;
		}
	}
	return fallback_rgb;
}

/*
 * Supersampled (4x4) premultiplied ARGB8888 macOS corner renderer.
 * Draws smoothly anti-aliased rounded outer arcs, 1px hairline border,
 * subtle top catchlight, and (for top-left) active/inactive traffic lights.
 */
static uint32_t *
render_macos_corner(struct wld_context *ctx, struct wld_renderer *renderer,
                    uint32_t w, uint32_t h, const struct decor_palette *pal,
                    bool is_top, bool is_left)
{
	struct wld_buffer *buf;
	uint32_t *pixels;
	size_t row_bytes;
	double r = is_top ? top_corner_radius(h, w)
	                  : bottom_corner_radius(h, w);
	bool draw_buttons = is_top && is_left && h >= 18 && w >= 68;
	double btn_cy = (double)h * 0.5;

	if (ctx == NULL || renderer == NULL || w == 0 || h == 0) {
		return NULL;
	}

	buf = wld_create_buffer(ctx, w, h, WLD_FORMAT_ARGB8888, WLD_FLAG_MAP);
	if (buf == NULL) {
		return NULL;
	}
	if (!wld_set_target_buffer(renderer, buf)) {
		wld_buffer_unreference(buf);
		return NULL;
	}
	wld_fill_rectangle(renderer, 0x00000000u, 0, 0, w, h);
	wld_flush(renderer);
	(void)wld_set_target_buffer(renderer, NULL);

	row_bytes = (size_t)w * sizeof(uint32_t);
	if (buf->pitch < row_bytes || !wld_map(buf) || buf->map == NULL) {
		wld_buffer_unreference(buf);
		return NULL;
	}

	pixels = malloc(row_bytes * (size_t)h);
	if (pixels == NULL) {
		(void)wld_unmap(buf);
		wld_buffer_unreference(buf);
		return NULL;
	}

	for (uint32_t y = 0; y < h; y++) {
		uint32_t *dst_row = (uint32_t *)((uint8_t *)buf->map +
		                                 (size_t)y * buf->pitch);

		for (uint32_t x = 0; x < w; x++) {
			double sum_r = 0.0;
			double sum_g = 0.0;
			double sum_b = 0.0;
			double sum_a = 0.0;

			for (int sy = 0; sy < 4; sy++) {
				double py = (double)y + ((double)sy + 0.5) * 0.25;
				double dy_edge = is_top ? py : ((double)h - py);

				for (int sx = 0; sx < 4; sx++) {
					double px = (double)x +
					            ((double)sx + 0.5) * 0.25;
					double dx_edge =
						is_left ? px : ((double)w - px);
					double dist_out = 0.0;
					double dist_in_edge;
					uint32_t rgb;
					struct rgba_f c;

					if (r > 0.0 && dx_edge < r &&
					    dy_edge < r) {
						double cx = r - dx_edge;
						double cy = r - dy_edge;
						double d = hypot(cx, cy);

						if (d > r) {
							continue;
						}
						dist_out = r - d;
					} else {
						dist_out = dx_edge < dy_edge
						               ? dx_edge
						               : dy_edge;
					}

					if (is_top) {
						rgb = titlebar_fill_at_y(
							pal, py, (double)h);
						if (dist_out < 1.05) {
							rgb = pal->outer_rim;
						} else if (dy_edge < 2.05 &&
						           dx_edge >= 1.05) {
							rgb = pal->inner_hi;
						} else if ((double)h - py <
						               1.0 &&
						           dx_edge >= 1.05) {
							rgb = pal->divider;
						}
						if (draw_buttons &&
						    dist_out >= 1.05) {
							rgb = traffic_light_sample(
								pal, px, py,
								btn_cy, rgb);
						}
					} else {
						dist_in_edge = py;
						rgb = pal->bot_grad;
						if (dist_out < 1.05) {
							rgb = pal->outer_rim;
						} else if (dist_in_edge < 1.0 &&
						           dx_edge >= 1.05 &&
						           h >= 4) {
							rgb = pal->divider;
						}
					}

					c = rgb_from_u32(rgb, 1.0);
					sum_r += c.r;
					sum_g += c.g;
					sum_b += c.b;
					sum_a += 1.0;
				}
			}

			if (sum_a > 0.0) {
				struct rgba_f out = {
					.r = sum_r / sum_a,
					.g = sum_g / sum_a,
					.b = sum_b / sum_a,
					.a = sum_a / 16.0,
				};
				dst_row[x] = pack_premul_rgba(out);
			} else {
				dst_row[x] = 0x00000000u;
			}
		}
		memcpy(pixels + (size_t)y * w, dst_row, row_bytes);
	}

	(void)wld_unmap(buf);
	wld_buffer_unreference(buf);
	return pixels;
}

static uint32_t *
render_wld_pixels(struct wld_context *ctx, struct wld_renderer *renderer,
                  uint32_t w, uint32_t h, wld_draw_fn draw_fn, const void *data)
{
	struct wld_buffer *buf;
	uint32_t *pixels;
	size_t row_bytes;

	if (ctx == NULL || renderer == NULL || draw_fn == NULL || w == 0 ||
	    h == 0) {
		return NULL;
	}

	buf = wld_create_buffer(ctx, w, h, WLD_FORMAT_ARGB8888, WLD_FLAG_MAP);
	if (buf == NULL) {
		return NULL;
	}

	if (!wld_set_target_buffer(renderer, buf)) {
		wld_buffer_unreference(buf);
		return NULL;
	}

	draw_fn(renderer, w, h, data);
	wld_flush(renderer);
	(void)wld_set_target_buffer(renderer, NULL);

	row_bytes = (size_t)w * sizeof(uint32_t);
	if (buf->pitch < row_bytes || !wld_map(buf) || buf->map == NULL) {
		wld_buffer_unreference(buf);
		return NULL;
	}

	pixels = malloc(row_bytes * (size_t)h);
	if (pixels != NULL) {
		for (uint32_t y = 0; y < h; y++) {
			memcpy(pixels + (size_t)y * w,
			       (const uint8_t *)buf->map + (size_t)y * buf->pitch,
			       row_bytes);
		}
	}

	(void)wld_unmap(buf);
	wld_buffer_unreference(buf);
	return pixels;
}

static void
draw_decor_top(struct wld_renderer *r, uint32_t w, uint32_t h, const void *ctx)
{
	const struct decor_palette *pal = ctx;

	for (uint32_t y = 0; y < h; y++) {
		uint32_t col = titlebar_fill_at_y(pal, (double)y, (double)h);
		wld_fill_rectangle(r, col, 0, (int32_t)y, w, 1);
	}
	wld_fill_rectangle(r, pal->outer_rim, 0, 0, w, 1);
	if (h >= 3) {
		wld_fill_rectangle(r, pal->inner_hi, 0, 1, w, 1);
	}
	if (h >= 2) {
		wld_fill_rectangle(r, pal->divider, 0, (int32_t)(h - 1), w, 1);
	}
}

static void
draw_decor_left(struct wld_renderer *r, uint32_t w, uint32_t h, const void *ctx)
{
	const struct decor_palette *pal = ctx;

	wld_fill_rectangle(r, pal->bot_grad, 0, 0, w, h);
	wld_fill_rectangle(r, pal->outer_rim, 0, 0, 1, h);
}

static void
draw_decor_right(struct wld_renderer *r, uint32_t w, uint32_t h,
                 const void *ctx)
{
	const struct decor_palette *pal = ctx;

	wld_fill_rectangle(r, pal->bot_grad, 0, 0, w, h);
	wld_fill_rectangle(r, pal->outer_rim, (int32_t)(w - 1), 0, 1, h);
}

static void
draw_decor_bottom(struct wld_renderer *r, uint32_t w, uint32_t h,
                  const void *ctx)
{
	const struct decor_palette *pal = ctx;

	wld_fill_rectangle(r, pal->bot_grad, 0, 0, w, h);
	if (h >= 4) {
		wld_fill_rectangle(r, pal->divider, 0, 0, w, 1);
	}
	wld_fill_rectangle(r, pal->outer_rim, 0, (int32_t)(h - 1), w, 1);
}

static void
free_decor_asset(struct syro_decor_asset *asset)
{
	if (asset == NULL) {
		return;
	}
	for (size_t i = 0; i < SYRO_VISUAL_DECOR_PART_COUNT; i++) {
		free(asset->buffers[i]);
		asset->buffers[i] = NULL;
	}
	memset(&asset->parts, 0, sizeof(asset->parts));
	asset->ready = false;
}

static bool
assign_part_pixels(struct swc_decor_part *part, uint32_t **slot, uint32_t w,
                   uint32_t h, uint32_t *px)
{
	memset(part, 0, sizeof(*part));
	*slot = NULL;
	if (w == 0 || h == 0) {
		free(px);
		return true;
	}
	if (px == NULL) {
		return false;
	}
	*slot = px;
	part->width = w;
	part->height = h;
	part->stride = w * (uint32_t)sizeof(uint32_t);
	part->data = px;
	return true;
}

static bool
build_decor_edge(struct wld_context *ctx, struct wld_renderer *renderer,
                 struct swc_decor_part *part, uint32_t **slot, uint32_t w,
                 uint32_t h, wld_draw_fn draw_fn,
                 const struct decor_palette *pal)
{
	if (w == 0 || h == 0) {
		return assign_part_pixels(part, slot, 0, 0, NULL);
	}
	return assign_part_pixels(
		part, slot, w, h,
		render_wld_pixels(ctx, renderer, w, h, draw_fn, pal));
}

static bool
build_decor_corner(struct wld_context *ctx, struct wld_renderer *renderer,
                   struct swc_decor_part *part, uint32_t **slot, uint32_t w,
                   uint32_t h, const struct decor_palette *pal, bool is_top,
                   bool is_left)
{
	if (w == 0 || h == 0) {
		return assign_part_pixels(part, slot, 0, 0, NULL);
	}
	return assign_part_pixels(
		part, slot, w, h,
		render_macos_corner(ctx, renderer, w, h, pal, is_top, is_left));
}

static bool
build_decor_asset(struct wld_context *ctx, struct wld_renderer *renderer,
                  struct syro_decor_asset *asset,
                  struct syro_decor_extents ext, uint32_t color, bool active)
{
	struct syro_decor_asset next;
	struct decor_palette pal = make_palette(color, active);
	uint32_t tl_w = 0;
	uint32_t tr_w = 0;
	uint32_t bl_w = 0;
	uint32_t br_w = 0;
	bool ok = true;

	memset(&next, 0, sizeof(next));
	if (ext.top == 0 && ext.right == 0 && ext.bottom == 0 &&
	    ext.left == 0) {
		free_decor_asset(asset);
		return true;
	}

	if (ext.top > 0) {
		tl_w = ext.top >= 18
		           ? (ext.left > SYRO_MAC_TL_MIN_W ? ext.left
		                                           : SYRO_MAC_TL_MIN_W)
		           : (ext.left > SYRO_MAC_TR_MIN_W ? ext.left
		                                           : SYRO_MAC_TR_MIN_W);
		tr_w = ext.right > SYRO_MAC_TR_MIN_W ? ext.right
		                                     : SYRO_MAC_TR_MIN_W;
	}
	if (ext.bottom > 0) {
		bl_w = ext.bottom >= 4
		           ? (ext.left > SYRO_MAC_BOT_CORNER_W
		                  ? ext.left
		                  : SYRO_MAC_BOT_CORNER_W)
		           : ext.left;
		br_w = ext.bottom >= 4
		           ? (ext.right > SYRO_MAC_BOT_CORNER_W
		                  ? ext.right
		                  : SYRO_MAC_BOT_CORNER_W)
		           : ext.right;
	}

	ok &= build_decor_corner(ctx, renderer, &next.parts.top_left,
	                         &next.buffers[0], tl_w, ext.top, &pal, true,
	                         true);
	ok &= build_decor_edge(ctx, renderer, &next.parts.top, &next.buffers[1],
	                       ext.top > 0 ? SYRO_DECOR_TILE_SPAN : 0u, ext.top,
	                       draw_decor_top, &pal);
	ok &= build_decor_corner(ctx, renderer, &next.parts.top_right,
	                         &next.buffers[2], tr_w, ext.top, &pal, true,
	                         false);
	ok &= build_decor_edge(ctx, renderer, &next.parts.left,
	                       &next.buffers[3], ext.left,
	                       ext.left > 0 ? SYRO_DECOR_TILE_SPAN : 0u,
	                       draw_decor_left, &pal);
	ok &= build_decor_edge(ctx, renderer, &next.parts.right,
	                       &next.buffers[4], ext.right,
	                       ext.right > 0 ? SYRO_DECOR_TILE_SPAN : 0u,
	                       draw_decor_right, &pal);
	ok &= build_decor_corner(ctx, renderer, &next.parts.bottom_left,
	                         &next.buffers[5], bl_w, ext.bottom, &pal,
	                         false, true);
	ok &= build_decor_edge(ctx, renderer, &next.parts.bottom,
	                       &next.buffers[6],
	                       ext.bottom > 0 ? SYRO_DECOR_TILE_SPAN : 0u,
	                       ext.bottom, draw_decor_bottom, &pal);
	ok &= build_decor_corner(ctx, renderer, &next.parts.bottom_right,
	                         &next.buffers[7], br_w, ext.bottom, &pal,
	                         false, false);

	if (!ok) {
		free_decor_asset(&next);
		return false;
	}

	next.ready = true;
	free_decor_asset(asset);
	*asset = next;
	return true;
}

static void
draw_cursor_move(struct wld_renderer *r, uint32_t w, uint32_t h,
                 const void *ctx)
{
	const uint32_t outline = 0xff10141cu;
	const uint32_t fg = 0xfff4f7ffu;
	const uint32_t accent = 0xff6e9effu;

	(void)ctx;
	wld_fill_rectangle(r, 0x00000000u, 0, 0, w, h);

	/* Dark outer silhouette for visibility on light and dark surfaces. */
	wld_fill_rectangle(r, outline, 10, 4, 4, 16);
	wld_fill_rectangle(r, outline, 4, 10, 16, 4);
	/* Cardinal arrowhead outlines. */
	wld_fill_rectangle(r, outline, 9, 3, 6, 4);
	wld_fill_rectangle(r, outline, 11, 1, 2, 3);
	wld_fill_rectangle(r, outline, 9, 17, 6, 4);
	wld_fill_rectangle(r, outline, 11, 20, 2, 3);
	wld_fill_rectangle(r, outline, 3, 9, 4, 6);
	wld_fill_rectangle(r, outline, 1, 11, 3, 2);
	wld_fill_rectangle(r, outline, 17, 9, 4, 6);
	wld_fill_rectangle(r, outline, 20, 11, 3, 2);

	/* Bright crisp cross + directional tips. */
	wld_fill_rectangle(r, fg, 11, 3, 2, 18);
	wld_fill_rectangle(r, fg, 3, 11, 18, 2);
	wld_fill_rectangle(r, fg, 10, 4, 4, 2);
	wld_fill_rectangle(r, fg, 10, 18, 4, 2);
	wld_fill_rectangle(r, fg, 4, 10, 2, 4);
	wld_fill_rectangle(r, fg, 18, 10, 2, 4);
	wld_fill_rectangle(r, accent, 11, 11, 2, 2);
}

static void
draw_cursor_resize(struct wld_renderer *r, uint32_t w, uint32_t h,
                   const void *ctx)
{
	const uint32_t outline = 0xff10141cu;
	const uint32_t fg = 0xfff4f7ffu;
	const uint32_t accent = 0xff6e9effu;

	(void)ctx;
	wld_fill_rectangle(r, 0x00000000u, 0, 0, w, h);

	/* Diagonal NW <-> SE shaft outline. */
	for (int32_t d = -1; d <= 1; d++) {
		wld_draw_line(r, outline, 5 + d, 5, 18 + d, 18);
		wld_draw_line(r, outline, 5, 5 + d, 18, 18 + d);
	}
	/* Corner arrowhead outlines (top-left & bottom-right). */
	wld_fill_rectangle(r, outline, 3, 3, 9, 4);
	wld_fill_rectangle(r, outline, 3, 3, 4, 9);
	wld_fill_rectangle(r, outline, 12, 17, 9, 4);
	wld_fill_rectangle(r, outline, 17, 12, 4, 9);

	/* Crisp bright diagonal shaft + corner brackets. */
	wld_draw_line(r, fg, 5, 5, 18, 18);
	wld_draw_line(r, fg, 6, 5, 18, 17);
	wld_draw_line(r, fg, 5, 6, 17, 18);
	wld_fill_rectangle(r, fg, 4, 4, 7, 2);
	wld_fill_rectangle(r, fg, 4, 4, 2, 7);
	wld_fill_rectangle(r, fg, 13, 18, 7, 2);
	wld_fill_rectangle(r, fg, 18, 13, 2, 7);
	wld_fill_rectangle(r, accent, 11, 11, 2, 2);
}

static void
draw_cursor_pan(struct wld_renderer *r, uint32_t w, uint32_t h, const void *ctx)
{
	const uint32_t outline = 0xff10141cu;
	const uint32_t fg = 0xfff4f7ffu;
	const uint32_t accent = 0xff6e9effu;

	(void)ctx;
	wld_fill_rectangle(r, 0x00000000u, 0, 0, w, h);

	/* Outer dark ring + cardinal tick outlines. */
	wld_draw_circle(r, outline, 12, 12, 8, false);
	wld_draw_circle(r, outline, 12, 12, 6, false);
	wld_fill_rectangle(r, outline, 10, 1, 4, 6);
	wld_fill_rectangle(r, outline, 10, 17, 4, 6);
	wld_fill_rectangle(r, outline, 1, 10, 6, 4);
	wld_fill_rectangle(r, outline, 17, 10, 6, 4);
	wld_fill_rectangle(r, outline, 10, 10, 4, 4);

	/* Bright reticle ring + cardinal ticks + accent center dot. */
	wld_draw_circle(r, fg, 12, 12, 7, false);
	wld_fill_rectangle(r, fg, 11, 2, 2, 4);
	wld_fill_rectangle(r, fg, 11, 18, 2, 4);
	wld_fill_rectangle(r, fg, 2, 11, 4, 2);
	wld_fill_rectangle(r, fg, 18, 11, 4, 2);
	wld_fill_rectangle(r, accent, 11, 11, 2, 2);
}

static bool
register_cursor_asset(struct wld_context *ctx, struct wld_renderer *renderer,
                      struct syro_cursor_asset *asset,
                      enum swc_cursor_kind kind, wld_draw_fn draw_fn)
{
	uint32_t *px;

	px = render_wld_pixels(ctx, renderer, SYRO_CURSOR_SIZE,
	                       SYRO_CURSOR_SIZE, draw_fn, NULL);
	if (px == NULL) {
		return false;
	}

	asset->kind = kind;
	asset->pixels = px;
	asset->width = SYRO_CURSOR_SIZE;
	asset->height = SYRO_CURSOR_SIZE;
	asset->hotspot_x = SYRO_CURSOR_HOTSPOT;
	asset->hotspot_y = SYRO_CURSOR_HOTSPOT;
	swc_set_cursor_image(kind, asset->pixels, asset->width, asset->height,
	                     asset->hotspot_x, asset->hotspot_y);
	asset->registered = true;
	return true;
}

static void
clear_cursor_asset(struct syro_cursor_asset *asset)
{
	if (asset == NULL) {
		return;
	}
	if (asset->registered) {
		swc_clear_cursor_image(asset->kind);
		asset->registered = false;
	}
	free(asset->pixels);
	asset->pixels = NULL;
	asset->width = 0;
	asset->height = 0;
}

bool
syro_visual_rebuild_decor(struct syro_wm *wm)
{
	struct wld_context *ctx;
	struct wld_renderer *renderer;
	struct syro_decor_extents ext;
	bool ok;

	if (wm == NULL) {
		return false;
	}

	ctx = wld_pixman_create_context();
	if (ctx == NULL) {
		fprintf(stderr, "syro: wld_pixman_create_context failed\n");
		return false;
	}

	renderer = wld_create_renderer(ctx);
	if (renderer == NULL) {
		fprintf(stderr, "syro: wld_create_renderer failed\n");
		return false;
	}

	ext = syro_view_default_decor_extents(wm);
	ok = build_decor_asset(ctx, renderer, &wm->visual.active_decor, ext,
	                       wm->cfg.active_color, true);
	ok &= build_decor_asset(ctx, renderer, &wm->visual.inactive_decor, ext,
	                        wm->cfg.inactive_color, false);

	wld_destroy_renderer(renderer);
	return ok;
}

bool
syro_visual_init(struct syro_wm *wm)
{
	struct wld_context *ctx;
	struct wld_renderer *renderer;
	bool ok = true;

	if (wm == NULL) {
		return false;
	}

	memset(&wm->visual, 0, sizeof(wm->visual));
	wm->visual.current_mode = SWC_CURSOR_MODE_CLIENT;
	wm->visual.current_kind = SWC_CURSOR_DEFAULT;

	if (!syro_visual_rebuild_decor(wm)) {
		fprintf(stderr,
		        "syro: warning: neuwld decor parts failed, using solid fallback\n");
	}

	ctx = wld_pixman_create_context();
	if (ctx == NULL) {
		return false;
	}
	renderer = wld_create_renderer(ctx);
	if (renderer == NULL) {
		return false;
	}

	ok &= register_cursor_asset(ctx, renderer, &wm->visual.cursor_move,
	                            SWC_CURSOR_BOX, draw_cursor_move);
	ok &= register_cursor_asset(ctx, renderer, &wm->visual.cursor_resize,
	                            SWC_CURSOR_CROSS, draw_cursor_resize);
	ok &= register_cursor_asset(ctx, renderer, &wm->visual.cursor_pan,
	                            SWC_CURSOR_SIGHT, draw_cursor_pan);
	wld_destroy_renderer(renderer);

	wm->visual.initialized = true;
	swc_set_cursor_mode(SWC_CURSOR_MODE_CLIENT);
	swc_set_cursor(SWC_CURSOR_DEFAULT);
	return ok;
}

const struct swc_decor_parts *
syro_visual_decor_parts(const struct syro_wm *wm, bool active)
{
	const struct syro_decor_asset *asset;

	if (wm == NULL) {
		return NULL;
	}
	asset = active ? &wm->visual.active_decor : &wm->visual.inactive_decor;
	return asset->ready ? &asset->parts : NULL;
}

enum syro_title_button
syro_visual_titlebar_button_at(const struct syro_wm *wm,
                               const struct syro_win *win, int32_t ux,
                               int32_t uy)
{
	int32_t sx = 0;
	int32_t sy = 0;
	double rel_x;
	double rel_y;
	double cy;

	if (wm == NULL || win == NULL || win->node == NULL ||
	    win->node->is_fullscreen || win->node->decor.top < 18u) {
		return SYRO_TITLE_BTN_NONE;
	}

	syro_canvas_world_to_screen(&wm->canvas, win->node->wx, win->node->wy,
	                            &sx, &sy);
	rel_x = (double)ux - (double)(sx - (int32_t)win->node->decor.left);
	rel_y = (double)uy - (double)(sy - (int32_t)win->node->decor.top);
	cy = (double)win->node->decor.top * 0.5;

	if (rel_y < 0.0 || rel_y > (double)win->node->decor.top) {
		return SYRO_TITLE_BTN_NONE;
	}
	if (hypot(rel_x - SYRO_MAC_BTN_X_CLOSE, rel_y - cy) <=
	    SYRO_MAC_BTN_HIT_R) {
		return SYRO_TITLE_BTN_CLOSE;
	}
	if (hypot(rel_x - SYRO_MAC_BTN_X_CENTER, rel_y - cy) <=
	    SYRO_MAC_BTN_HIT_R) {
		return SYRO_TITLE_BTN_CENTER;
	}
	if (hypot(rel_x - SYRO_MAC_BTN_X_MAX, rel_y - cy) <=
	    SYRO_MAC_BTN_HIT_R) {
		return SYRO_TITLE_BTN_MAXIMIZE;
	}
	return SYRO_TITLE_BTN_NONE;
}

void
syro_visual_sync_cursor(struct syro_wm *wm)
{
	enum swc_cursor_mode want_mode = SWC_CURSOR_MODE_CLIENT;
	enum swc_cursor_kind want_kind = SWC_CURSOR_DEFAULT;

	if (wm == NULL || !wm->visual.initialized || wm->shutting_down) {
		return;
	}

	if (wm->drag_mode == SYRO_DRAG_MOVE) {
		want_mode = SWC_CURSOR_MODE_COMPOSITOR;
		want_kind = SWC_CURSOR_BOX;
	} else if (wm->drag_mode == SYRO_DRAG_RESIZE) {
		want_mode = SWC_CURSOR_MODE_COMPOSITOR;
		want_kind = SWC_CURSOR_CROSS;
	} else if (wm->overview.active || wm->anim_awaiting_release ||
	           wm->physics.mode == SYRO_PHYS_INERTIA) {
		want_mode = SWC_CURSOR_MODE_COMPOSITOR;
		want_kind = SWC_CURSOR_SIGHT;
	}

	if (want_mode == wm->visual.current_mode &&
	    want_kind == wm->visual.current_kind) {
		return;
	}

	wm->visual.current_mode = want_mode;
	wm->visual.current_kind = want_kind;

	if (want_mode == SWC_CURSOR_MODE_COMPOSITOR) {
		swc_set_cursor_mode(SWC_CURSOR_MODE_COMPOSITOR);
		swc_set_cursor(want_kind);
	} else {
		swc_set_cursor(SWC_CURSOR_DEFAULT);
		swc_set_cursor_mode(SWC_CURSOR_MODE_CLIENT);
	}
}

void
syro_visual_finalize(struct syro_wm *wm)
{
	if (wm == NULL) {
		return;
	}

	if (wm->visual.initialized) {
		swc_set_cursor(SWC_CURSOR_DEFAULT);
		swc_set_cursor_mode(SWC_CURSOR_MODE_CLIENT);
		clear_cursor_asset(&wm->visual.cursor_move);
		clear_cursor_asset(&wm->visual.cursor_resize);
		clear_cursor_asset(&wm->visual.cursor_pan);
		wm->visual.initialized = false;
	}
	free_decor_asset(&wm->visual.active_decor);
	free_decor_asset(&wm->visual.inactive_decor);
}
