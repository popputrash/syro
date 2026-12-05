#include "core/physics.h"

#include <math.h>
#include <string.h>

#define SYRO_MIN_VEL_SPAN_MS 24.0
#define SYRO_MAX_STEP_DT_MS  100.0
#define SYRO_TWEEN_MIN_DIST  0.5
#define SYRO_TWEEN_MIN_ZOOM  1e-4

static void
clear_samples(struct syro_physics *phys)
{
	phys->sample_head = 0;
	phys->sample_count = 0;
	phys->has_scroll = false;
}

struct syro_physics_config
syro_physics_default_config(void)
{
	struct syro_physics_config cfg = {
		.friction = 6.5,
		.min_launch_speed = 120.0,
		.stop_speed = 15.0,
		.max_speed = 6000.0,
		.sample_window_ms = 80,
		.dwell_cutoff_ms = 65,
		.jump_duration_ms = 220,
	};
	return cfg;
}

void
syro_physics_init(struct syro_physics *phys,
                  const struct syro_physics_config *cfg)
{
	if (phys == NULL) {
		return;
	}
	memset(phys, 0, sizeof(*phys));
	phys->cfg = (cfg != NULL) ? *cfg : syro_physics_default_config();
	phys->mode = SYRO_PHYS_IDLE;
}

void
syro_physics_cancel(struct syro_physics *phys)
{
	if (phys == NULL) {
		return;
	}
	phys->mode = SYRO_PHYS_IDLE;
	phys->vx = 0.0;
	phys->vy = 0.0;
	phys->elapsed_ms = 0.0;
	phys->duration_ms = 0.0;
	clear_samples(phys);
}

bool
syro_physics_is_active(const struct syro_physics *phys)
{
	return phys != NULL && phys->mode != SYRO_PHYS_IDLE;
}

void
syro_physics_push_scroll(struct syro_physics *phys, double dx, double dy,
                         uint32_t time_ms)
{
	uint32_t stale_limit;

	if (phys == NULL || !isfinite(dx) || !isfinite(dy) ||
	    (dx == 0.0 && dy == 0.0)) {
		return;
	}

	/* Manual scroll immediately interrupts any running tween or inertia. */
	phys->mode = SYRO_PHYS_IDLE;
	phys->vx = 0.0;
	phys->vy = 0.0;
	phys->elapsed_ms = 0.0;
	phys->duration_ms = 0.0;

	stale_limit = phys->cfg.sample_window_ms + phys->cfg.dwell_cutoff_ms;
	if (phys->has_scroll &&
	    (uint32_t)(time_ms - phys->last_scroll_ms) > stale_limit) {
		clear_samples(phys);
	}

	/* Coalesce sequential X/Y axis events sharing the same timestamp. */
	if (phys->sample_count > 0) {
		size_t newest =
			(phys->sample_head + SYRO_SCROLL_HISTORY_CAP - 1) %
			SYRO_SCROLL_HISTORY_CAP;
		if (phys->samples[newest].time_ms == time_ms) {
			phys->samples[newest].dx += dx;
			phys->samples[newest].dy += dy;
			phys->last_scroll_ms = time_ms;
			phys->has_scroll = true;
			return;
		}
	}

	phys->samples[phys->sample_head] = (struct syro_scroll_sample){
		.dx = dx,
		.dy = dy,
		.time_ms = time_ms,
	};
	phys->sample_head = (phys->sample_head + 1) % SYRO_SCROLL_HISTORY_CAP;
	if (phys->sample_count < SYRO_SCROLL_HISTORY_CAP) {
		phys->sample_count++;
	}
	phys->last_scroll_ms = time_ms;
	phys->has_scroll = true;
}

bool
syro_physics_release_scroll(struct syro_physics *phys, uint32_t now_ms)
{
	size_t oldest_idx;
	uint32_t oldest_ms = 0;
	bool found = false;
	double sum_dx = 0.0;
	double sum_dy = 0.0;
	double span_ms;
	double vx;
	double vy;
	double speed;

	if (phys == NULL) {
		return false;
	}

	/* Ignore redundant sibling-axis stop once samples have been consumed. */
	if (!phys->has_scroll || phys->sample_count == 0) {
		return phys->mode != SYRO_PHYS_IDLE;
	}

	if ((uint32_t)(now_ms - phys->last_scroll_ms) >
	    phys->cfg.dwell_cutoff_ms) {
		clear_samples(phys);
		return false;
	}

	oldest_idx = (phys->sample_head + SYRO_SCROLL_HISTORY_CAP -
	              phys->sample_count) %
	             SYRO_SCROLL_HISTORY_CAP;

	for (size_t i = 0; i < phys->sample_count; i++) {
		size_t idx = (oldest_idx + i) % SYRO_SCROLL_HISTORY_CAP;
		const struct syro_scroll_sample *s = &phys->samples[idx];

		if ((uint32_t)(now_ms - s->time_ms) <=
		    phys->cfg.sample_window_ms) {
			if (!found) {
				oldest_ms = s->time_ms;
				found = true;
			}
			sum_dx += s->dx;
			sum_dy += s->dy;
		}
	}

	clear_samples(phys);
	if (!found) {
		return false;
	}

	span_ms = (double)(uint32_t)(now_ms - oldest_ms);
	if (span_ms < SYRO_MIN_VEL_SPAN_MS) {
		span_ms = SYRO_MIN_VEL_SPAN_MS;
	}

	vx = (sum_dx * 1000.0) / span_ms;
	vy = (sum_dy * 1000.0) / span_ms;
	speed = hypot(vx, vy);

	if (!isfinite(speed) || speed < phys->cfg.min_launch_speed) {
		return false;
	}

	if (phys->cfg.max_speed > 0.0 && speed > phys->cfg.max_speed) {
		double scale = phys->cfg.max_speed / speed;
		vx *= scale;
		vy *= scale;
	}

	phys->vx = vx;
	phys->vy = vy;
	phys->mode = SYRO_PHYS_INERTIA;
	return true;
}

bool
syro_physics_start_camera_tween(struct syro_physics *phys, double from_x,
                                double from_y, double from_zoom, double to_x,
                                double to_y, double to_zoom, double duration_ms)
{
	double dist;
	double dzoom;
	double dur;

	if (phys == NULL || !isfinite(from_x) || !isfinite(from_y) ||
	    !isfinite(from_zoom) || !isfinite(to_x) || !isfinite(to_y) ||
	    !isfinite(to_zoom) || from_zoom <= 0.0 || to_zoom <= 0.0) {
		return false;
	}

	clear_samples(phys);
	phys->vx = 0.0;
	phys->vy = 0.0;

	dist = hypot(to_x - from_x, to_y - from_y);
	dzoom = fabs(to_zoom - from_zoom);
	if (dist < SYRO_TWEEN_MIN_DIST && dzoom < SYRO_TWEEN_MIN_ZOOM) {
		phys->mode = SYRO_PHYS_IDLE;
		return false;
	}

	dur = (isfinite(duration_ms) && duration_ms > 0.0)
	          ? duration_ms
	          : (double)phys->cfg.jump_duration_ms;

	phys->start_x = from_x;
	phys->start_y = from_y;
	phys->start_zoom = from_zoom;
	phys->target_x = to_x;
	phys->target_y = to_y;
	phys->target_zoom = to_zoom;
	phys->elapsed_ms = 0.0;
	phys->duration_ms = dur;
	phys->mode = SYRO_PHYS_TWEEN;
	return true;
}

bool
syro_physics_start_tween(struct syro_physics *phys, double from_x,
                         double from_y, double to_x, double to_y,
                         double duration_ms)
{
	return syro_physics_start_camera_tween(phys, from_x, from_y, 1.0, to_x,
	                                       to_y, 1.0, duration_ms);
}

bool
syro_physics_step_camera(struct syro_physics *phys, double dt_ms,
                         bool *out_is_delta, double *out_x, double *out_y,
                         double *out_zoom)
{
	if (phys == NULL || phys->mode == SYRO_PHYS_IDLE) {
		return false;
	}

	if (!isfinite(dt_ms) || dt_ms < 0.0) {
		dt_ms = 0.0;
	} else if (dt_ms > SYRO_MAX_STEP_DT_MS) {
		dt_ms = SYRO_MAX_STEP_DT_MS;
	}

	if (phys->mode == SYRO_PHYS_INERTIA) {
		double dt_s = dt_ms / 1000.0;
		double k = phys->cfg.friction;
		double decay = (k > 0.0) ? exp(-k * dt_s) : 1.0;
		double factor = (k > 0.0) ? ((1.0 - decay) / k) : dt_s;
		double dx = phys->vx * factor;
		double dy = phys->vy * factor;

		phys->vx *= decay;
		phys->vy *= decay;

		if (out_is_delta != NULL) {
			*out_is_delta = true;
		}
		if (out_x != NULL) {
			*out_x = dx;
		}
		if (out_y != NULL) {
			*out_y = dy;
		}

		if (hypot(phys->vx, phys->vy) < phys->cfg.stop_speed) {
			phys->vx = 0.0;
			phys->vy = 0.0;
			phys->mode = SYRO_PHYS_IDLE;
			return false;
		}
		return true;
	}

	if (phys->mode == SYRO_PHYS_TWEEN) {
		double t;
		double u;
		double ease;

		phys->elapsed_ms += dt_ms;
		if (out_is_delta != NULL) {
			*out_is_delta = false;
		}

		if (phys->duration_ms <= 0.0 ||
		    phys->elapsed_ms >= phys->duration_ms) {
			if (out_x != NULL) {
				*out_x = phys->target_x;
			}
			if (out_y != NULL) {
				*out_y = phys->target_y;
			}
			if (out_zoom != NULL) {
				*out_zoom = phys->target_zoom;
			}
			phys->mode = SYRO_PHYS_IDLE;
			return false;
		}

		t = phys->elapsed_ms / phys->duration_ms;
		u = 1.0 - t;
		ease = 1.0 - u * u * u;
		if (out_x != NULL) {
			*out_x = phys->start_x +
			         (phys->target_x - phys->start_x) * ease;
		}
		if (out_y != NULL) {
			*out_y = phys->start_y +
			         (phys->target_y - phys->start_y) * ease;
		}
		if (out_zoom != NULL) {
			*out_zoom =
				phys->start_zoom +
				(phys->target_zoom - phys->start_zoom) * ease;
		}
		return true;
	}

	return false;
}

bool
syro_physics_step(struct syro_physics *phys, double dt_ms, bool *out_is_delta,
                  double *out_x, double *out_y)
{
	return syro_physics_step_camera(phys, dt_ms, out_is_delta, out_x, out_y,
	                                NULL);
}
