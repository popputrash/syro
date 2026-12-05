#ifndef SYRO_VISUAL_H
#define SYRO_VISUAL_H

#include <stdbool.h>
#include <stdint.h>
#include <swc.h>

struct syro_wm;
struct syro_win;

/** Interactive macOS traffic-light button hit in a window titlebar. */
enum syro_title_button {
	SYRO_TITLE_BTN_NONE = 0,
	SYRO_TITLE_BTN_CLOSE,
	SYRO_TITLE_BTN_CENTER,
	SYRO_TITLE_BTN_MAXIMIZE,
};

#define SYRO_VISUAL_DECOR_PART_COUNT 8

/** Owned pixel buffers backing one active or inactive swc_decor_parts set. */
struct syro_decor_asset {
	struct swc_decor_parts parts;
	uint32_t *buffers[SYRO_VISUAL_DECOR_PART_COUNT];
	bool ready;
};

/** Owned tightly-packed ARGB8888 pixel buffer backing one swc cursor kind. */
struct syro_cursor_asset {
	enum swc_cursor_kind kind;
	uint32_t *pixels;
	uint32_t width;
	uint32_t height;
	int32_t hotspot_x;
	int32_t hotspot_y;
	bool registered;
};

/** Direct neuwld-generated decor parts and custom mode cursors. */
struct syro_visual {
	struct syro_decor_asset active_decor;
	struct syro_decor_asset inactive_decor;
	struct syro_cursor_asset cursor_move;
	struct syro_cursor_asset cursor_resize;
	struct syro_cursor_asset cursor_pan;
	enum swc_cursor_mode current_mode;
	enum swc_cursor_kind current_kind;
	bool initialized;
};

/** Build decor pixel parts and register custom neuwld cursors (call after swc_initialize). */
bool syro_visual_init(struct syro_wm *wm);

/** Rebuild active/inactive decor pixel parts from wm->cfg (safe on live reload). */
bool syro_visual_rebuild_decor(struct syro_wm *wm);

/** Return the active or inactive swc_decor_parts pointer, or NULL if unavailable. */
const struct swc_decor_parts *
syro_visual_decor_parts(const struct syro_wm *wm, bool active);

/** Hit-test macOS traffic-light titlebar buttons at unzoomed compositor coords. */
enum syro_title_button
syro_visual_titlebar_button_at(const struct syro_wm *wm,
                               const struct syro_win *win, int32_t ux,
                               int32_t uy);

/** Synchronize compositor cursor kind/mode with active drag, overview, or pan state. */
void syro_visual_sync_cursor(struct syro_wm *wm);

/** Clear custom cursor images and free all pixel assets (call before swc_finalize). */
void syro_visual_finalize(struct syro_wm *wm);

#endif
