#ifndef SYRO_CANVAS_H
#define SYRO_CANVAS_H

#include <stdbool.h>
#include <stdint.h>

/** Outward server-side decoration extents around window content, in pixels. */
struct syro_decor_extents {
	uint32_t top;
	uint32_t right;
	uint32_t bottom;
	uint32_t left;
};

/** Axis-aligned rectangle in world coordinates. */
struct syro_rect {
	double x;
	double y;
	double width;
	double height;
};

/** 2D infinite canvas camera and current screen viewport dimensions. */
struct syro_canvas {
	double cam_x;
	double cam_y;
	double zoom;
	uint32_t view_w;
	uint32_t view_h;
};

/** Empty-canvas scroll latch preventing passing windows from stealing pans. */
struct syro_scroll_latch {
	bool active;
	uint32_t last_time_ms;
	uint32_t timeout_ms;
};

/** Initialize canvas at origin (0, 0) with zoom 1.0 and given viewport size. */
void syro_canvas_init(struct syro_canvas *canvas, uint32_t view_w,
                      uint32_t view_h);

/** Update the active viewport dimensions without moving the camera. */
void syro_canvas_set_viewport(struct syro_canvas *canvas, uint32_t view_w,
                              uint32_t view_h);

/** Translate the camera by screen-space deltas (dx, dy) scaled by zoom. */
void syro_canvas_pan(struct syro_canvas *canvas, double dx, double dy);

/** Reset the camera position to world origin (0, 0). */
void syro_canvas_set_origin(struct syro_canvas *canvas);

/** Project world coordinates (wx, wy) to clamped screen coordinates. */
void syro_canvas_world_to_screen(const struct syro_canvas *canvas, double wx,
                                 double wy, int32_t *sx, int32_t *sy);

/** Unproject screen coordinates (sx, sy) into world coordinates. */
void syro_canvas_screen_to_world(const struct syro_canvas *canvas, int32_t sx,
                                 int32_t sy, double *wx, double *wy);

/** Compute camera origin placing rect's center at the viewport center. */
void syro_canvas_center_on_rect(const struct syro_canvas *canvas,
                                struct syro_rect rect, double *out_cam_x,
                                double *out_cam_y);

/** Convert Wayland 120-unit discrete/fine axis delta into screen pan pixels. */
double syro_axis_value120_to_pan(int32_t value120, double pan_scale);

/** Initialize an inactive scroll latch with the given expiry timeout in ms. */
void syro_scroll_latch_init(struct syro_scroll_latch *latch,
                            uint32_t timeout_ms);

/** Decide whether an unmodified scroll axis event should pan the canvas. */
bool syro_scroll_latch_should_pan(struct syro_scroll_latch *latch,
                                  bool over_window, uint32_t time_ms,
                                  int32_t value120);

#endif
