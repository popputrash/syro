#include "wm/visual.h"
#include "wm/wm.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wld/pixman.h>
#include <wld/wld.h>

#define SYRO_CURSOR_SIZE      24u
#define SYRO_CURSOR_HOTSPOT   12
#define SYRO_DECOR_TILE_SPAN  16u

struct decor_palette {
	uint32_t base;
	uint32_t outer_hi;
	uint32_t inner_lo;
	uint32_t accent;
	uint32_t bevel;
	bool active;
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
mix_opaque(uint32_t a, uint32_t b, int weight_b_pct)
{
	int wa = 100 - weight_b_pct;
	int r = ((int)((a >> 16) & 0xffu) * wa +
	         (int)((b >> 16) & 0xffu) * weight_b_pct) /
	        100;
	int g = ((int)((a >> 8) & 0xffu) * wa +
	         (int)((b >> 8) & 0xffu) * weight_b_pct) /
	        100;
	int bl = ((int)(a & 0xffu) * wa + (int)(b & 0xffu) * weight_b_pct) /
	         100;

	return 0xff000000u | (clamp_u8(r) << 16) | (clamp_u8(g) << 8) |
	       clamp_u8(bl);
}

static struct decor_palette
make_palette(uint32_t base_color, bool active)
{
	struct decor_palette pal;
	uint32_t base = 0xff000000u | (base_color & 0x00ffffffu);

	pal.base = base;
	pal.active = active;
	if (active) {
		pal.outer_hi = shade_opaque(base, 34);
		pal.inner_lo = shade_opaque(base, -32);
		pal.accent = mix_opaque(base, 0xffffffffu, 36);
		pal.bevel = shade_opaque(base, 12);
	} else {
		pal.outer_hi = shade_opaque(base, 16);
		pal.inner_lo = shade_opaque(base, -22);
		pal.accent = shade_opaque(base, 18);
		pal.bevel = shade_opaque(base, 5);
	}
	return pal;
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

	wld_fill_rectangle(r, pal->base, 0, 0, w, h);
	if (h >= 12) {
		wld_fill_rectangle(r, pal->bevel, 0, 0, w, h / 2);
		if (pal->active) {
			wld_fill_rectangle(r, pal->accent, 0, 0, w, 2);
		} else {
			wld_fill_rectangle(r, pal->outer_hi, 0, 0, w, 1);
		}
		wld_fill_rectangle(r, pal->inner_lo, 0, (int32_t)(h - 1), w, 1);
	} else {
		wld_fill_rectangle(r, pal->outer_hi, 0, 0, w, 1);
		if (h >= 2) {
			wld_fill_rectangle(r, pal->inner_lo, 0,
			                   (int32_t)(h - 1), w, 1);
		}
	}
}

static void
draw_decor_top_left(struct wld_renderer *r, uint32_t w, uint32_t h,
                    const void *ctx)
{
	const struct decor_palette *pal = ctx;

	draw_decor_top(r, w, h, ctx);
	wld_fill_rectangle(r, pal->outer_hi, 0, 0, 1, h);
	if (w >= 2 && h >= 2) {
		wld_fill_rectangle(r, pal->inner_lo, (int32_t)(w - 1),
		                   (int32_t)(h - 1), 1, 1);
	}
}

static void
draw_decor_top_right(struct wld_renderer *r, uint32_t w, uint32_t h,
                     const void *ctx)
{
	const struct decor_palette *pal = ctx;

	draw_decor_top(r, w, h, ctx);
	wld_fill_rectangle(r, pal->outer_hi, (int32_t)(w - 1), 0, 1, h);
	if (w >= 2 && h >= 2) {
		wld_fill_rectangle(r, pal->inner_lo, 0, (int32_t)(h - 1), 1, 1);
	}
}

static void
draw_decor_left(struct wld_renderer *r, uint32_t w, uint32_t h, const void *ctx)
{
	const struct decor_palette *pal = ctx;

	wld_fill_rectangle(r, pal->base, 0, 0, w, h);
	wld_fill_rectangle(r, pal->outer_hi, 0, 0, 1, h);
	if (w >= 2) {
		wld_fill_rectangle(r, pal->inner_lo, (int32_t)(w - 1), 0, 1, h);
	}
}

static void
draw_decor_right(struct wld_renderer *r, uint32_t w, uint32_t h,
                 const void *ctx)
{
	const struct decor_palette *pal = ctx;

	wld_fill_rectangle(r, pal->base, 0, 0, w, h);
	wld_fill_rectangle(r, pal->outer_hi, (int32_t)(w - 1), 0, 1, h);
	if (w >= 2) {
		wld_fill_rectangle(r, pal->inner_lo, 0, 0, 1, h);
	}
}

static void
draw_decor_bottom(struct wld_renderer *r, uint32_t w, uint32_t h,
                  const void *ctx)
{
	const struct decor_palette *pal = ctx;

	wld_fill_rectangle(r, pal->base, 0, 0, w, h);
	if (h >= 2) {
		wld_fill_rectangle(r, pal->inner_lo, 0, 0, w, 1);
	}
	wld_fill_rectangle(r, pal->outer_hi, 0, (int32_t)(h - 1), w, 1);
}

static void
draw_decor_bottom_left(struct wld_renderer *r, uint32_t w, uint32_t h,
                       const void *ctx)
{
	const struct decor_palette *pal = ctx;

	wld_fill_rectangle(r, pal->base, 0, 0, w, h);
	wld_fill_rectangle(r, pal->outer_hi, 0, 0, 1, h);
	wld_fill_rectangle(r, pal->outer_hi, 0, (int32_t)(h - 1), w, 1);
	if (w >= 2 && h >= 2) {
		wld_fill_rectangle(r, pal->inner_lo, (int32_t)(w - 1), 0, 1, 1);
	}
}

static void
draw_decor_bottom_right(struct wld_renderer *r, uint32_t w, uint32_t h,
                        const void *ctx)
{
	const struct decor_palette *pal = ctx;

	wld_fill_rectangle(r, pal->base, 0, 0, w, h);
	wld_fill_rectangle(r, pal->outer_hi, (int32_t)(w - 1), 0, 1, h);
	wld_fill_rectangle(r, pal->outer_hi, 0, (int32_t)(h - 1), w, 1);
	if (w >= 2 && h >= 2) {
		wld_fill_rectangle(r, pal->inner_lo, 0, 0, 1, 1);
	}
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
build_decor_part(struct wld_context *ctx, struct wld_renderer *renderer,
                 struct swc_decor_part *part, uint32_t **slot, uint32_t w,
                 uint32_t h, wld_draw_fn draw_fn,
                 const struct decor_palette *pal)
{
	uint32_t *px;

	memset(part, 0, sizeof(*part));
	*slot = NULL;
	if (w == 0 || h == 0) {
		return true;
	}

	px = render_wld_pixels(ctx, renderer, w, h, draw_fn, pal);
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
build_decor_asset(struct wld_context *ctx, struct wld_renderer *renderer,
                  struct syro_decor_asset *asset,
                  struct syro_decor_extents ext, uint32_t color, bool active)
{
	struct syro_decor_asset next;
	struct decor_palette pal = make_palette(color, active);
	bool ok = true;

	memset(&next, 0, sizeof(next));
	if (ext.top == 0 && ext.right == 0 && ext.bottom == 0 &&
	    ext.left == 0) {
		free_decor_asset(asset);
		return true;
	}

	ok &= build_decor_part(ctx, renderer, &next.parts.top_left,
	                       &next.buffers[0], ext.left, ext.top,
	                       draw_decor_top_left, &pal);
	ok &= build_decor_part(ctx, renderer, &next.parts.top, &next.buffers[1],
	                       ext.top > 0 ? SYRO_DECOR_TILE_SPAN : 0u, ext.top,
	                       draw_decor_top, &pal);
	ok &= build_decor_part(ctx, renderer, &next.parts.top_right,
	                       &next.buffers[2], ext.right, ext.top,
	                       draw_decor_top_right, &pal);
	ok &= build_decor_part(ctx, renderer, &next.parts.left,
	                       &next.buffers[3], ext.left,
	                       ext.left > 0 ? SYRO_DECOR_TILE_SPAN : 0u,
	                       draw_decor_left, &pal);
	ok &= build_decor_part(ctx, renderer, &next.parts.right,
	                       &next.buffers[4], ext.right,
	                       ext.right > 0 ? SYRO_DECOR_TILE_SPAN : 0u,
	                       draw_decor_right, &pal);
	ok &= build_decor_part(ctx, renderer, &next.parts.bottom_left,
	                       &next.buffers[5], ext.left, ext.bottom,
	                       draw_decor_bottom_left, &pal);
	ok &= build_decor_part(ctx, renderer, &next.parts.bottom,
	                       &next.buffers[6],
	                       ext.bottom > 0 ? SYRO_DECOR_TILE_SPAN : 0u,
	                       ext.bottom, draw_decor_bottom, &pal);
	ok &= build_decor_part(ctx, renderer, &next.parts.bottom_right,
	                       &next.buffers[7], ext.right, ext.bottom,
	                       draw_decor_bottom_right, &pal);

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
