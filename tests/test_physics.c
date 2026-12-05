#include <math.h>
#include <stdint.h>
#include <stdio.h>

#include "core/physics.h"

#define ASSERT(cond)                                                          \
	do {                                                                  \
		if (!(cond)) {                                                \
			fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__,         \
			        __LINE__, #cond);                             \
			return 1;                                             \
		}                                                             \
	} while (0)

#define ASSERT_NEAR(a, b, eps) ASSERT(fabs((a) - (b)) <= (eps))

typedef int (*phys_test_fn)(void);

static int
run_phys_test(const char *name, phys_test_fn fn, int *tests_run,
              int *tests_failed)
{
	(*tests_run)++;
	if (fn() != 0) {
		fprintf(stderr, "  [FAIL] %s\n", name);
		(*tests_failed)++;
		return 1;
	}
	printf("  [PASS] %s\n", name);
	return 0;
}

static int
test_physics_velocity_and_coalescing(void)
{
	struct syro_physics p;

	syro_physics_init(&p, NULL);
	ASSERT(!syro_physics_is_active(&p));

	/* Sequential X and Y events with same timestamp should coalesce cleanly */
	syro_physics_push_scroll(&p, 20.0, 0.0, 1000);
	syro_physics_push_scroll(&p, 0.0, -10.0, 1000);
	ASSERT(p.sample_count == 1);

	syro_physics_push_scroll(&p, 20.0, 0.0, 1020);
	syro_physics_push_scroll(&p, 0.0, -10.0, 1020);
	syro_physics_push_scroll(&p, 20.0, 0.0, 1040);
	syro_physics_push_scroll(&p, 0.0, -10.0, 1040);
	ASSERT(p.sample_count == 3);

	/* Release at 1050: span = 50ms -> sum = (60, -30) -> v = (1200, -600) */
	ASSERT(syro_physics_release_scroll(&p, 1050));
	ASSERT(syro_physics_is_active(&p));
	ASSERT(p.mode == SYRO_PHYS_INERTIA);
	ASSERT_NEAR(p.vx, 1200.0, 1e-6);
	ASSERT_NEAR(p.vy, -600.0, 1e-6);

	/* Second sibling-axis stop event must be a no-op and preserve inertia */
	ASSERT(syro_physics_release_scroll(&p, 1050));
	ASSERT(p.mode == SYRO_PHYS_INERTIA);
	ASSERT_NEAR(p.vx, 1200.0, 1e-6);
	ASSERT_NEAR(p.vy, -600.0, 1e-6);

	return 0;
}

static int
test_physics_dwell_and_thresholds(void)
{
	struct syro_physics p;

	syro_physics_init(&p, NULL);

	/* Dwell pause > dwell_cutoff_ms (65 ms) suppresses coasting */
	syro_physics_push_scroll(&p, 40.0, 0.0, 1000);
	syro_physics_push_scroll(&p, 40.0, 0.0, 1016);
	ASSERT(!syro_physics_release_scroll(&p, 1090));
	ASSERT(!syro_physics_is_active(&p));

	/* Slow crawl below min_launch_speed (120 px/s) does not coast */
	syro_physics_push_scroll(&p, 2.0, 1.0, 2000);
	syro_physics_push_scroll(&p, 2.0, 1.0, 2050);
	ASSERT(!syro_physics_release_scroll(&p, 2060));
	ASSERT(!syro_physics_is_active(&p));

	/* Massive spike is clamped to max_speed (6000 px/s) */
	syro_physics_push_scroll(&p, 500.0, 500.0, 3000);
	ASSERT(syro_physics_release_scroll(&p, 3004));
	ASSERT_NEAR(hypot(p.vx, p.vy), p.cfg.max_speed, 1e-6);
	ASSERT_NEAR(p.vx, p.vy, 1e-6);

	return 0;
}

static int
test_physics_friction_convergence_and_dt_invariance(void)
{
	struct syro_physics p8;
	struct syro_physics p16;
	double total_x8 = 0.0;
	double total_y8 = 0.0;
	double total_x16 = 0.0;
	double total_y16 = 0.0;
	bool active;
	bool is_delta = false;
	double dx = 0.0;
	double dy = 0.0;

	syro_physics_init(&p8, NULL);
	syro_physics_init(&p16, NULL);

	syro_physics_push_scroll(&p8, 24.0, -12.0, 100);
	syro_physics_push_scroll(&p8, 24.0, -12.0, 120);
	ASSERT(syro_physics_release_scroll(&p8, 140));

	syro_physics_push_scroll(&p16, 24.0, -12.0, 100);
	syro_physics_push_scroll(&p16, 24.0, -12.0, 120);
	ASSERT(syro_physics_release_scroll(&p16, 140));

	int guard = 0;
	do {
		active = syro_physics_step(&p8, 8.0, &is_delta, &dx, &dy);
		ASSERT(is_delta);
		total_x8 += dx;
		total_y8 += dy;
		guard++;
		ASSERT(guard < 500);
	} while (active);
	ASSERT(!syro_physics_is_active(&p8));
	ASSERT(total_x8 > 100.0);
	ASSERT(total_y8 < -50.0);

	guard = 0;
	do {
		active = syro_physics_step(&p16, 16.0, &is_delta, &dx, &dy);
		ASSERT(is_delta);
		total_x16 += dx;
		total_y16 += dy;
		guard++;
		ASSERT(guard < 500);
	} while (active);
	ASSERT(!syro_physics_is_active(&p16));

	/* Analytical integration should make 8 ms and 16 ms totals match closely */
	ASSERT_NEAR(total_x8, total_x16, 2.0);
	ASSERT_NEAR(total_y8, total_y16, 1.0);

	return 0;
}

static int
test_physics_tween_easing_and_clamp(void)
{
	struct syro_physics p;
	bool is_delta = true;
	double x = 0.0;
	double y = 0.0;
	double prev_x = 1000.0;

	syro_physics_init(&p, NULL);

	/* Zero-distance jump is a no-op */
	ASSERT(!syro_physics_start_tween(&p, 10.0, 20.0, 10.2, 20.1, 200.0));
	ASSERT(!syro_physics_is_active(&p));

	ASSERT(syro_physics_start_tween(&p, 1000.0, -500.0, 0.0, 0.0, 200.0));
	ASSERT(p.mode == SYRO_PHYS_TWEEN);

	/* Advance in 50 ms increments and check monotonic ease-out curve */
	for (int step = 1; step <= 3; step++) {
		ASSERT(syro_physics_step(&p, 50.0, &is_delta, &x, &y));
		ASSERT(!is_delta);
		ASSERT(x < prev_x && x > 0.0);
		prev_x = x;
	}
	/* At 150/200 ms (t=0.75): ease = 1 - 0.25^3 = 0.984375 */
	ASSERT_NEAR(x, 1000.0 * (1.0 - 0.984375), 1e-6);
	ASSERT_NEAR(y, -500.0 * (1.0 - 0.984375), 1e-6);

	/* Final step lands exactly on target */
	ASSERT(!syro_physics_step(&p, 50.0, &is_delta, &x, &y));
	ASSERT(!is_delta);
	ASSERT_NEAR(x, 0.0, 1e-9);
	ASSERT_NEAR(y, 0.0, 1e-9);
	ASSERT(!syro_physics_is_active(&p));

	/* Stall dt clamp: 5000 ms is clamped to 100 ms out of 200 ms */
	ASSERT(syro_physics_start_tween(&p, 0.0, 0.0, 400.0, 0.0, 200.0));
	ASSERT(syro_physics_step(&p, 5000.0, &is_delta, &x, &y));
	ASSERT_NEAR(p.elapsed_ms, 100.0, 1e-9);
	ASSERT(!syro_physics_step(&p, 5000.0, &is_delta, &x, &y));
	ASSERT_NEAR(x, 400.0, 1e-9);

	return 0;
}

static int
test_physics_interruption_and_wraparound(void)
{
	struct syro_physics p;

	syro_physics_init(&p, NULL);

	/* Manual scroll cancels active tween immediately */
	ASSERT(syro_physics_start_tween(&p, 0.0, 0.0, 800.0, 800.0, 220.0));
	ASSERT(syro_physics_is_active(&p));
	syro_physics_push_scroll(&p, 15.0, 0.0, UINT32_MAX - 15u);
	ASSERT(!syro_physics_is_active(&p));

	/* Unsigned timestamp wraparound across UINT32_MAX works cleanly */
	syro_physics_push_scroll(&p, 25.0, 0.0, UINT32_MAX - 5u);
	syro_physics_push_scroll(&p, 25.0, 0.0, 5u);
	ASSERT(syro_physics_release_scroll(&p, 15u));
	ASSERT(p.mode == SYRO_PHYS_INERTIA);
	ASSERT(p.vx > 1000.0);

	/* Explicit cancel resets to idle */
	syro_physics_cancel(&p);
	ASSERT(!syro_physics_is_active(&p));
	ASSERT(p.mode == SYRO_PHYS_IDLE);
	ASSERT_NEAR(p.vx, 0.0, 1e-9);
	ASSERT_NEAR(p.vy, 0.0, 1e-9);

	/* NULL safety */
	syro_physics_init(NULL, NULL);
	syro_physics_cancel(NULL);
	syro_physics_push_scroll(NULL, 10.0, 10.0, 100);
	ASSERT(!syro_physics_is_active(NULL));
	ASSERT(!syro_physics_release_scroll(NULL, 100));
	ASSERT(!syro_physics_start_tween(NULL, 0, 0, 10, 10, 100));
	ASSERT(!syro_physics_step(NULL, 16.0, NULL, NULL, NULL));

	return 0;
}

static int
test_physics_camera_zoom_tween(void)
{
	struct syro_physics p;
	bool is_delta = true;
	double x = 0.0;
	double y = 0.0;
	double z = 0.0;

	syro_physics_init(&p, NULL);

	/* Zoom-only tween (same camera x/y) still runs smoothly */
	ASSERT(syro_physics_start_camera_tween(&p, 100.0, 200.0, 1.0, 100.0,
	                                       200.0, 0.5, 200.0));
	ASSERT(syro_physics_step_camera(&p, 100.0, &is_delta, &x, &y, &z));
	ASSERT(!is_delta);
	ASSERT_NEAR(x, 100.0, 1e-9);
	ASSERT_NEAR(y, 200.0, 1e-9);
	/* t=0.5 -> ease = 1 - 0.125 = 0.875 -> z = 1.0 - 0.5 * 0.875 = 0.5625 */
	ASSERT_NEAR(z, 0.5625, 1e-9);

	ASSERT(!syro_physics_step_camera(&p, 100.0, &is_delta, &x, &y, &z));
	ASSERT_NEAR(z, 0.5, 1e-9);
	ASSERT(!syro_physics_is_active(&p));

	/* Invalid zoom rejected */
	ASSERT(!syro_physics_start_camera_tween(&p, 0.0, 0.0, 0.0, 10.0, 10.0,
	                                        1.0, 100.0));
	ASSERT(!syro_physics_start_camera_tween(&p, 0.0, 0.0, 1.0, 10.0, 10.0,
	                                        -0.5, 100.0));
	return 0;
}

void
run_physics_tests(int *tests_run, int *tests_failed)
{
	run_phys_test("physics_velocity_and_coalescing",
	              test_physics_velocity_and_coalescing, tests_run,
	              tests_failed);
	run_phys_test("physics_dwell_and_thresholds",
	              test_physics_dwell_and_thresholds, tests_run,
	              tests_failed);
	run_phys_test("physics_friction_convergence_and_dt_invariance",
	              test_physics_friction_convergence_and_dt_invariance,
	              tests_run, tests_failed);
	run_phys_test("physics_tween_easing_and_clamp",
	              test_physics_tween_easing_and_clamp, tests_run,
	              tests_failed);
	run_phys_test("physics_interruption_and_wraparound",
	              test_physics_interruption_and_wraparound, tests_run,
	              tests_failed);
	run_phys_test("physics_camera_zoom_tween",
	              test_physics_camera_zoom_tween, tests_run, tests_failed);
}
