#ifndef SYRO_PHYSICS_H
#define SYRO_PHYSICS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SYRO_SCROLL_HISTORY_CAP 16

/** Active simulation mode for trackpad inertia and camera transitions. */
enum syro_phys_mode {
	SYRO_PHYS_IDLE = 0,
	SYRO_PHYS_INERTIA,
	SYRO_PHYS_TWEEN,
};

/** Tunable parameters controlling inertia coasting and jump easing. */
struct syro_physics_config {
	double friction;
	double min_launch_speed;
	double stop_speed;
	double max_speed;
	uint32_t sample_window_ms;
	uint32_t dwell_cutoff_ms;
	uint32_t jump_duration_ms;
};

/** Timestamped screen-space scroll impulse recorded during finger contact. */
struct syro_scroll_sample {
	double dx;
	double dy;
	uint32_t time_ms;
};

/** Headless simulation state for 2D trackpad inertia and eased jumps. */
struct syro_physics {
	struct syro_physics_config cfg;
	enum syro_phys_mode mode;

	struct syro_scroll_sample samples[SYRO_SCROLL_HISTORY_CAP];
	size_t sample_head;
	size_t sample_count;
	uint32_t last_scroll_ms;
	bool has_scroll;

	double vx;
	double vy;

	double start_x;
	double start_y;
	double start_zoom;
	double target_x;
	double target_y;
	double target_zoom;
	double elapsed_ms;
	double duration_ms;
};

/** Return default trackpad physics parameters. */
struct syro_physics_config syro_physics_default_config(void);

/** Initialize physics state with cfg (or defaults if cfg is NULL). */
void syro_physics_init(struct syro_physics *phys,
                       const struct syro_physics_config *cfg);

/** Cancel any active inertia, tween, or buffered scroll history. */
void syro_physics_cancel(struct syro_physics *phys);

/** Return true if inertia coasting or camera tweening is currently active. */
bool syro_physics_is_active(const struct syro_physics *phys);

/** Record a scroll delta at time_ms, cancelling any running animation. */
void syro_physics_push_scroll(struct syro_physics *phys, double dx, double dy,
                              uint32_t time_ms);

/** Compute release velocity on finger lift and enter inertia if above cutoff. */
bool syro_physics_release_scroll(struct syro_physics *phys, uint32_t now_ms);

/** Start an eased camera jump from (from_x, from_y) to (to_x, to_y). */
bool syro_physics_start_tween(struct syro_physics *phys, double from_x,
                              double from_y, double to_x, double to_y,
                              double duration_ms);

/** Start an eased camera + zoom tween from (from_x, from_y, from_zoom). */
bool syro_physics_start_camera_tween(struct syro_physics *phys, double from_x,
                                     double from_y, double from_zoom,
                                     double to_x, double to_y, double to_zoom,
                                     double duration_ms);

/**
 * Advance active physics simulation by dt_ms (clamped to [0, 100] ms).
 * - In SYRO_PHYS_INERTIA: sets *out_is_delta = true and writes incremental
 *   screen-space pan deltas (*out_x, *out_y) to pass into syro_canvas_pan().
 * - In SYRO_PHYS_TWEEN: sets *out_is_delta = false and writes absolute world
 *   camera coordinates (*out_x, *out_y) and optional zoom (*out_zoom).
 * Returns true if animation remains active and timer should stay armed;
 * returns false when settled to SYRO_PHYS_IDLE (caller must disarm timer).
 */
bool syro_physics_step_camera(struct syro_physics *phys, double dt_ms,
                              bool *out_is_delta, double *out_x, double *out_y,
                              double *out_zoom);

/** Convenience wrapper around syro_physics_step_camera() ignoring zoom. */
bool syro_physics_step(struct syro_physics *phys, double dt_ms,
                       bool *out_is_delta, double *out_x, double *out_y);

#endif
