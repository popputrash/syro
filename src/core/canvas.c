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
	double raw_x;
	double raw_y;

	if (canvas == NULL) {
		return;
	}
	/*
	 * neuswc's swc_set_zoom() scales compositor-space views around screen
	 * center during rendering, so window positions stay in unzoomed
	 * compositor coordinates (wx - cam_x, wy - cam_y).
	 */
	raw_x = wx - canvas->cam_x;
	raw_y = wy - canvas->cam_y;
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
	if (canvas == NULL) {
		return;
	}
	if (wx != NULL) {
		*wx = canvas->cam_x + (double)sx;
	}
	if (wy != NULL) {
		*wy = canvas->cam_y + (double)sy;
	}
}

void
syro_canvas_cursor_to_compositor(const struct syro_canvas *canvas, int32_t px,
                                 int32_t py, int32_t *out_ux, int32_t *out_uy)
{
	double z;
	double cx;
	double cy;

	if (canvas == NULL) {
		if (out_ux != NULL) {
			*out_ux = px;
		}
		if (out_uy != NULL) {
			*out_uy = py;
		}
		return;
	}

	z = effective_zoom(canvas);
	if (fabs(z - 1.0) <= 1e-6) {
		if (out_ux != NULL) {
			*out_ux = px;
		}
		if (out_uy != NULL) {
			*out_uy = py;
		}
		return;
	}

	cx = (double)canvas->view_w * 0.5;
	cy = (double)canvas->view_h * 0.5;
	if (out_ux != NULL) {
		*out_ux = clamp_screen_coord(((double)px - cx) / z + cx);
	}
	if (out_uy != NULL) {
		*out_uy = clamp_screen_coord(((double)py - cy) / z + cy);
	}
}

void
syro_canvas_center_on_rect(const struct syro_canvas *canvas,
                           struct syro_rect rect, double *out_cam_x,
                           double *out_cam_y)
{
	double rect_cx;
	double rect_cy;

	if (canvas == NULL) {
		return;
	}
	rect_cx = rect.x + rect.width / 2.0;
	rect_cy = rect.y + rect.height / 2.0;
	if (out_cam_x != NULL) {
		*out_cam_x = rect_cx - (double)canvas->view_w / 2.0;
	}
	if (out_cam_y != NULL) {
		*out_cam_y = rect_cy - (double)canvas->view_h / 2.0;
	}
}

bool
syro_canvas_fit_bounds(const struct syro_canvas *canvas,
                       struct syro_rect bounds, double margin, double min_zoom,
                       double *out_cam_x, double *out_cam_y, double *out_zoom)
{
	double avail_w;
	double avail_h;
	double zx;
	double zy;
	double z;
	double floor_zoom;

	if (canvas == NULL || canvas->view_w == 0 || canvas->view_h == 0 ||
	    !isfinite(bounds.x) || !isfinite(bounds.y) ||
	    !isfinite(bounds.width) || !isfinite(bounds.height) ||
	    bounds.width <= 0.0 || bounds.height <= 0.0) {
		return false;
	}

	if (!isfinite(margin) || margin < 0.0) {
		margin = 0.0;
	}
	floor_zoom = (isfinite(min_zoom) && min_zoom > 0.1) ? min_zoom : 0.1;
	if (floor_zoom > 1.0) {
		floor_zoom = 1.0;
	}

	avail_w = (double)canvas->view_w - 2.0 * margin;
	avail_h = (double)canvas->view_h - 2.0 * margin;
	if (avail_w < 1.0) {
		avail_w = (double)canvas->view_w;
	}
	if (avail_h < 1.0) {
		avail_h = (double)canvas->view_h;
	}

	zx = avail_w / bounds.width;
	zy = avail_h / bounds.height;
	z = zx < zy ? zx : zy;
	if (z > 1.0) {
		z = 1.0;
	}
	if (z < floor_zoom) {
		z = floor_zoom;
	}

	syro_canvas_center_on_rect(canvas, bounds, out_cam_x, out_cam_y);
	if (out_zoom != NULL) {
		*out_zoom = z;
	}
	return true;
}

void
syro_overview_init(struct syro_overview_state *ov)
{
	if (ov == NULL) {
		return;
	}
	ov->active = false;
	ov->saved_cam_x = 0.0;
	ov->saved_cam_y = 0.0;
	ov->saved_zoom = 1.0;
	ov->saved_focus_id = 0;
}

void
syro_overview_enter(struct syro_overview_state *ov, double cam_x, double cam_y,
                    double zoom, uint64_t focus_id)
{
	if (ov == NULL) {
		return;
	}
	ov->active = true;
	ov->saved_cam_x = isfinite(cam_x) ? cam_x : 0.0;
	ov->saved_cam_y = isfinite(cam_y) ? cam_y : 0.0;
	ov->saved_zoom = (isfinite(zoom) && zoom > 0.0) ? zoom : 1.0;
	ov->saved_focus_id = focus_id;
}

bool
syro_overview_cancel(struct syro_overview_state *ov, double *out_cam_x,
                     double *out_cam_y, double *out_zoom,
                     uint64_t *out_focus_id)
{
	if (ov == NULL || !ov->active) {
		return false;
	}
	if (out_cam_x != NULL) {
		*out_cam_x = ov->saved_cam_x;
	}
	if (out_cam_y != NULL) {
		*out_cam_y = ov->saved_cam_y;
	}
	if (out_zoom != NULL) {
		*out_zoom = ov->saved_zoom;
	}
	if (out_focus_id != NULL) {
		*out_focus_id = ov->saved_focus_id;
	}
	ov->active = false;
	return true;
}

void
syro_overview_accept(struct syro_overview_state *ov)
{
	if (ov == NULL) {
		return;
	}
	ov->active = false;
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
