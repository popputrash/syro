#include "wm/wm.h"

#include <math.h>
#include <stdio.h>
#include <time.h>

static double
clamp_zoom_level(double zoom)
{
	if (!isfinite(zoom) || zoom <= 0.0) {
		return 1.0;
	}
	if (zoom < SYRO_ZOOM_MIN) {
		return SYRO_ZOOM_MIN;
	}
	if (zoom > SYRO_ZOOM_MAX) {
		return SYRO_ZOOM_MAX;
	}
	if (fabs(zoom - 1.0) < 1e-4) {
		return 1.0;
	}
	return zoom;
}

static uint64_t
monotonic_now_ms(void)
{
	struct timespec ts;

	if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
		return 0;
	}
	return (uint64_t)ts.tv_sec * 1000u + (uint64_t)(ts.tv_nsec / 1000000L);
}

static void
arm_timer(struct syro_wm *wm, int delay_ms)
{
	if (wm == NULL || wm->anim_timer == NULL) {
		return;
	}
	if (wl_event_source_timer_update(wm->anim_timer, delay_ms) < 0) {
		fprintf(stderr, "syro: failed to update animation timer\n");
	}
}

static int
anim_frame_interval_ms(const struct syro_wm *wm)
{
	if (wm != NULL && fabs(wm->canvas.zoom - 1.0) > 1e-4) {
		return SYRO_ZOOM_FRAME_MS;
	}
	return SYRO_ANIM_FRAME_MS;
}

static int
handle_anim_timer(void *data)
{
	struct syro_wm *wm = data;
	uint64_t now_ms;
	double dt_ms;
	bool is_delta = false;
	double val_x = 0.0;
	double val_y = 0.0;
	double val_z = wm != NULL ? wm->canvas.zoom : 1.0;
	bool still_active;

	if (wm == NULL) {
		return 0;
	}

	now_ms = monotonic_now_ms();

	if (wm->anim_awaiting_release) {
		wm->anim_awaiting_release = false;
		if (syro_physics_release_scroll(&wm->physics,
		                                (uint32_t)now_ms)) {
			wm->anim_last_tick_ms = now_ms;
			arm_timer(wm, SYRO_ANIM_FRAME_MS);
		} else {
			arm_timer(wm, 0);
		}
		return 0;
	}

	if (!syro_physics_is_active(&wm->physics)) {
		arm_timer(wm, 0);
		return 0;
	}

	dt_ms = (now_ms >= wm->anim_last_tick_ms)
	            ? (double)(now_ms - wm->anim_last_tick_ms)
	            : 0.0;
	wm->anim_last_tick_ms = now_ms;

	still_active = syro_physics_step_camera(&wm->physics, dt_ms, &is_delta,
	                                        &val_x, &val_y, &val_z);
	if (is_delta) {
		syro_canvas_pan(&wm->canvas, val_x, val_y);
	} else {
		wm->canvas.cam_x = val_x;
		wm->canvas.cam_y = val_y;
		wm->canvas.zoom = clamp_zoom_level(val_z);
		swc_set_zoom((float)wm->canvas.zoom);
	}
	syro_view_sync_all(wm);

	arm_timer(wm, still_active ? anim_frame_interval_ms(wm) : 0);
	return 0;
}

bool
syro_anim_init(struct syro_wm *wm)
{
	if (wm == NULL || wm->event_loop == NULL) {
		return false;
	}

	syro_physics_init(&wm->physics, NULL);
	wm->anim_awaiting_release = false;
	wm->anim_last_tick_ms = monotonic_now_ms();
	wm->anim_timer =
		wl_event_loop_add_timer(wm->event_loop, handle_anim_timer, wm);
	if (wm->anim_timer == NULL) {
		fprintf(stderr, "syro: wl_event_loop_add_timer failed\n");
		return false;
	}
	return true;
}

void
syro_anim_finalize(struct syro_wm *wm)
{
	if (wm == NULL) {
		return;
	}
	syro_physics_cancel(&wm->physics);
	wm->anim_awaiting_release = false;
	if (wm->anim_timer != NULL) {
		wl_event_source_remove(wm->anim_timer);
		wm->anim_timer = NULL;
	}
}

void
syro_anim_cancel(struct syro_wm *wm)
{
	if (wm == NULL) {
		return;
	}
	syro_physics_cancel(&wm->physics);
	wm->anim_awaiting_release = false;
	arm_timer(wm, 0);
}

void
syro_anim_on_scroll(struct syro_wm *wm, double dx, double dy)
{
	uint64_t now_ms;

	if (wm == NULL) {
		return;
	}
	now_ms = monotonic_now_ms();
	syro_physics_push_scroll(&wm->physics, dx, dy, (uint32_t)now_ms);
	wm->anim_awaiting_release = true;
	arm_timer(wm, SYRO_SCROLL_RELEASE_MS);
}

void
syro_anim_on_scroll_stop(struct syro_wm *wm)
{
	uint64_t now_ms;

	if (wm == NULL || !wm->anim_awaiting_release) {
		return;
	}
	wm->anim_awaiting_release = false;
	now_ms = monotonic_now_ms();
	if (syro_physics_release_scroll(&wm->physics, (uint32_t)now_ms)) {
		wm->anim_last_tick_ms = now_ms;
		arm_timer(wm, SYRO_ANIM_FRAME_MS);
	} else if (!syro_physics_is_active(&wm->physics)) {
		arm_timer(wm, 0);
	}
}

void
syro_anim_jump_camera(struct syro_wm *wm, double target_x, double target_y,
                      double target_zoom)
{
	uint64_t now_ms;
	double tz;

	if (wm == NULL) {
		return;
	}
	tz = clamp_zoom_level(target_zoom);
	wm->anim_awaiting_release = false;
	if (syro_physics_start_camera_tween(&wm->physics, wm->canvas.cam_x,
	                                    wm->canvas.cam_y, wm->canvas.zoom,
	                                    target_x, target_y, tz, 0.0)) {
		now_ms = monotonic_now_ms();
		wm->anim_last_tick_ms = now_ms;
		arm_timer(wm, (fabs(wm->canvas.zoom - 1.0) > 1e-4 ||
		               fabs(tz - 1.0) > 1e-4)
		                  ? SYRO_ZOOM_FRAME_MS
		                  : SYRO_ANIM_FRAME_MS);
	} else {
		wm->canvas.cam_x = target_x;
		wm->canvas.cam_y = target_y;
		wm->canvas.zoom = tz;
		swc_set_zoom((float)tz);
		syro_view_sync_all(wm);
		arm_timer(wm, 0);
	}
}

void
syro_anim_jump_to(struct syro_wm *wm, double target_x, double target_y)
{
	if (wm == NULL) {
		return;
	}
	syro_anim_jump_camera(wm, target_x, target_y, wm->canvas.zoom);
}
