#include "core/canvas.h"

#include <math.h>
#include <stddef.h>

#define SYRO_SCREEN_COORD_LIMIT 1000000.0

static double
effective_zoom(const struct syro_canvas *canvas)
{
	if (canvas != NULL && isfinite(canvas->zoom) && canvas->zoom > 0.0) {
		return canvas->zoom;
	}
	return 1.0;
}

static int32_t
clamp_screen_coord(double raw)
{
	if (isnan(raw)) {
		return 0;
	}
	if (raw < -SYRO_SCREEN_COORD_LIMIT) {
		raw = -SYRO_SCREEN_COORD_LIMIT;
	} else if (raw > SYRO_SCREEN_COORD_LIMIT) {
		raw = SYRO_SCREEN_COORD_LIMIT;
	}
	return (int32_t)llround(raw);
}

void
syro_canvas_init(struct syro_canvas *canvas, uint32_t view_w, uint32_t view_h)
{
	if (canvas == NULL) {
		return;
	}
	canvas->cam_x = 0.0;
	canvas->cam_y = 0.0;
	canvas->zoom = 1.0;
	canvas->view_w = view_w;
	canvas->view_h = view_h;
}

void
syro_canvas_set_viewport(struct syro_canvas *canvas, uint32_t view_w,
                         uint32_t view_h)
{
	if (canvas == NULL) {
		return;
	}
	canvas->view_w = view_w;
	canvas->view_h = view_h;
}

void
syro_canvas_pan(struct syro_canvas *canvas, double dx, double dy)
{
	double z;

	if (canvas == NULL) {
		return;
	}
	z = effective_zoom(canvas);
	canvas->cam_x += dx / z;
	canvas->cam_y += dy / z;
}

void
syro_canvas_set_origin(struct syro_canvas *canvas)
{
	if (canvas == NULL) {
		return;
	}
	canvas->cam_x = 0.0;
	canvas->cam_y = 0.0;
}

void
syro_canvas_world_to_screen(const struct syro_canvas *canvas, double wx,
                            double wy, int32_t *sx, int32_t *sy)
{
	double z;
	double raw_x;
	double raw_y;

	if (canvas == NULL) {
		return;
	}
	z = effective_zoom(canvas);
	raw_x = (wx - canvas->cam_x) * z;
	raw_y = (wy - canvas->cam_y) * z;
	if (sx != NULL) {
		*sx = clamp_screen_coord(raw_x);
	}
	if (sy != NULL) {
		*sy = clamp_screen_coord(raw_y);
	}
}

void
syro_canvas_screen_to_world(const struct syro_canvas *canvas, int32_t sx,
                            int32_t sy, double *wx, double *wy)
{
	double z;

	if (canvas == NULL) {
		return;
	}
	z = effective_zoom(canvas);
	if (wx != NULL) {
		*wx = canvas->cam_x + (double)sx / z;
	}
	if (wy != NULL) {
		*wy = canvas->cam_y + (double)sy / z;
	}
}

void
syro_canvas_center_on_rect(const struct syro_canvas *canvas,
                           struct syro_rect rect, double *out_cam_x,
                           double *out_cam_y)
{
	double z;
	double rect_cx;
	double rect_cy;

	if (canvas == NULL) {
		return;
	}
	z = effective_zoom(canvas);
	rect_cx = rect.x + rect.width / 2.0;
	rect_cy = rect.y + rect.height / 2.0;
	if (out_cam_x != NULL) {
		*out_cam_x = rect_cx - (double)canvas->view_w / (2.0 * z);
	}
	if (out_cam_y != NULL) {
		*out_cam_y = rect_cy - (double)canvas->view_h / (2.0 * z);
	}
}

double
syro_axis_value120_to_pan(int32_t value120, double pan_scale)
{
	return ((double)value120 / 120.0) * pan_scale;
}

void
syro_scroll_latch_init(struct syro_scroll_latch *latch, uint32_t timeout_ms)
{
	if (latch == NULL) {
		return;
	}
	latch->active = false;
	latch->last_time_ms = 0;
	latch->timeout_ms = timeout_ms;
}

bool
syro_scroll_latch_should_pan(struct syro_scroll_latch *latch, bool over_window,
                             uint32_t time_ms, int32_t value120)
{
	if (latch == NULL) {
		return !over_window;
	}

	/* Unsigned subtraction handles 32-bit monotonic millisecond wraparound. */
	if (latch->active &&
	    (uint32_t)(time_ms - latch->last_time_ms) > latch->timeout_ms) {
		latch->active = false;
	}

	if (value120 == 0) {
		if (latch->active) {
			latch->active = false;
			return true;
		}
		return !over_window;
	}

	if (!over_window) {
		latch->active = true;
		latch->last_time_ms = time_ms;
		return true;
	}

	if (latch->active) {
		latch->last_time_ms = time_ms;
		return true;
	}
	return false;
}
