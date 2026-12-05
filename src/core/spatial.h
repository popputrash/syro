#ifndef SYRO_SPATIAL_H
#define SYRO_SPATIAL_H

#include <stdbool.h>
#include <stdint.h>

#include "core/canvas.h"
#include "core/window_model.h"

#define SYRO_BOOKMARK_SLOTS 10

/** Cardinal directions for 2D spatial neighbor selection. */
enum syro_direction {
	SYRO_DIR_LEFT = 0,
	SYRO_DIR_RIGHT,
	SYRO_DIR_UP,
	SYRO_DIR_DOWN,
};

/** Viewport-relative quick-arrange actions for the focused floating window. */
enum syro_arrange_action {
	SYRO_ARRANGE_CENTER = 0,
	SYRO_ARRANGE_LEFT_HALF,
	SYRO_ARRANGE_RIGHT_HALF,
	SYRO_ARRANGE_TOP_HALF,
	SYRO_ARRANGE_BOTTOM_HALF,
	SYRO_ARRANGE_MAXIMIZE,
};

/** Stored camera anchor for a spatial bookmark slot. */
struct syro_bookmark {
	bool occupied;
	double cam_x;
	double cam_y;
	double zoom;
};

/** Bookmark table: slot 0 is permanently origin (0, 0), slots 1..9 are user. */
struct syro_bookmarks {
	struct syro_bookmark slots[SYRO_BOOKMARK_SLOTS];
};

/** Content-area world position and integer size produced by quick-arrange. */
struct syro_content_rect {
	double wx;
	double wy;
	uint32_t width;
	uint32_t height;
};

/** Output of magnetic edge snapping for a candidate window content position. */
struct syro_snap_result {
	double wx;
	double wy;
	bool snapped_x;
	bool snapped_y;
};

/** Find the best 2D spatial neighbor in dir from focused window (or viewport). */
struct syro_win_node *
syro_spatial_find_neighbor(const struct syro_window_model *model,
                           const struct syro_canvas *canvas,
                           enum syro_direction dir);

/** Initialize bookmarks with slot 0 set to origin (0, 0, 1.0) and 1..9 empty. */
void syro_bookmarks_init(struct syro_bookmarks *bm);

/** Save camera anchor into user slot 1..9; returns false on invalid input. */
bool syro_bookmarks_save(struct syro_bookmarks *bm, unsigned int slot,
                         double cam_x, double cam_y, double zoom);

/** Read slot 0 (origin) or occupied user slot 1..9 into optional out params. */
bool syro_bookmarks_get(const struct syro_bookmarks *bm, unsigned int slot,
                        double *out_cam_x, double *out_cam_y,
                        double *out_zoom);

/** Clear user slot 1..9 (slot 0 origin cannot be cleared). */
bool syro_bookmarks_clear(struct syro_bookmarks *bm, unsigned int slot);

/** Compute target content rect for a viewport-relative quick-arrange action. */
bool syro_spatial_compute_arrange(const struct syro_canvas *canvas,
                                  const struct syro_win_node *node,
                                  enum syro_arrange_action action,
                                  uint32_t min_w, uint32_t min_h,
                                  struct syro_content_rect *out_rect);

/** Toggle maximize-to-viewport, saving/restoring node's pre-max content rect. */
bool syro_spatial_toggle_maximize(const struct syro_canvas *canvas,
                                  struct syro_win_node *node, uint32_t min_w,
                                  uint32_t min_h,
                                  struct syro_content_rect *out_rect);

/** Snap candidate content position (raw_wx, raw_wy) to viewport and neighbors. */
struct syro_snap_result
syro_spatial_snap_move(const struct syro_window_model *model,
                       const struct syro_canvas *canvas,
                       const struct syro_win_node *moving, double raw_wx,
                       double raw_wy, double threshold_px);

#endif
