#include <math.h>
#include <stdio.h>

#include "core/grid.h"

#define ASSERT(cond)                                                          \
	do {                                                                  \
		if (!(cond)) {                                                \
			fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__,         \
			        __LINE__, #cond);                             \
			return 1;                                             \
		}                                                             \
	} while (0)

#define ASSERT_NEAR(actual, expected, eps)                                    \
	ASSERT(fabs((actual) - (expected)) <= (eps))

typedef int (*grid_test_fn)(void);

static int
run_grid_test(const char *name, grid_test_fn fn, int *tests_run,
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
test_grid_origin_and_basic_pan(void)
{
	struct syro_canvas canvas;
	struct syro_grid_config cfg;
	struct syro_grid_layout layout;

	syro_canvas_init(&canvas, 1000, 600);
	syro_grid_config_default(&cfg);
	cfg.base_spacing = 50.0;
	cfg.parallax = 1.0;

	ASSERT(syro_grid_compute(&canvas, &cfg, &layout));
	ASSERT_NEAR(layout.world_step, 50.0, 1e-9);
	ASSERT_NEAR(layout.screen_step, 50.0, 1e-9);
	ASSERT(layout.first_index_x == 0);
	ASSERT(layout.first_index_y == 0);
	ASSERT_NEAR(layout.first_screen_x, 0.0, 1e-9);
	ASSERT_NEAR(layout.first_screen_y, 0.0, 1e-9);
	ASSERT(layout.count_x == 21);
	ASSERT(layout.count_y == 13);
	ASSERT_NEAR(layout.origin_screen_x, 0.0, 1e-9);
	ASSERT_NEAR(layout.origin_screen_y, 0.0, 1e-9);
	ASSERT(layout.origin_visible);

	/* Pan by (15, -25): dots shift opposite to camera motion. */
	syro_canvas_pan(&canvas, 15.0, -25.0);
	ASSERT(syro_grid_compute(&canvas, &cfg, &layout));
	ASSERT(layout.first_index_x == 1);
	ASSERT_NEAR(layout.first_screen_x, 35.0, 1e-9);
	ASSERT(layout.first_index_y == 0);
	ASSERT_NEAR(layout.first_screen_y, 25.0, 1e-9);
	ASSERT_NEAR(layout.origin_screen_x, -15.0, 1e-9);
	ASSERT_NEAR(layout.origin_screen_y, 25.0, 1e-9);
	ASSERT(layout.origin_visible);

	/* Pan far away: origin crosshair no longer visible. */
	syro_canvas_pan(&canvas, 5000.0, 5000.0);
	ASSERT(syro_grid_compute(&canvas, &cfg, &layout));
	ASSERT(!layout.origin_visible);

	return 0;
}

static int
test_grid_parallax_depth(void)
{
	struct syro_canvas canvas;
	struct syro_grid_config cfg;
	struct syro_grid_layout layout;

	syro_canvas_init(&canvas, 800, 600);
	syro_grid_config_default(&cfg);
	cfg.base_spacing = 40.0;
	cfg.parallax = 0.5;

	syro_canvas_pan(&canvas, 200.0, -100.0);
	ASSERT(syro_grid_compute(&canvas, &cfg, &layout));
	/* Effective camera offset is halved: (100, -50). */
	ASSERT_NEAR(layout.origin_screen_x, -100.0, 1e-9);
	ASSERT_NEAR(layout.origin_screen_y, 50.0, 1e-9);
	ASSERT(layout.first_index_x == 3);
	ASSERT_NEAR(layout.first_screen_x, 20.0, 1e-9);
	ASSERT(layout.first_index_y == -1);
	ASSERT_NEAR(layout.first_screen_y, 10.0, 1e-9);

	return 0;
}

static int
test_grid_zoom_step_adaptation_and_center_anchor(void)
{
	struct syro_canvas canvas;
	struct syro_grid_config cfg;
	struct syro_grid_layout layout;
	double vis_x = 0.0;
	double vis_y = 0.0;

	syro_canvas_init(&canvas, 1000, 600);
	canvas.cam_x = -200.0;
	canvas.cam_y = 100.0;
	canvas.zoom = 0.25;

	syro_grid_config_default(&cfg);
	cfg.base_spacing = 48.0;
	cfg.min_screen_spacing = 20.0;
	cfg.parallax = 1.0;

	ASSERT(syro_grid_compute(&canvas, &cfg, &layout));
	/* 48 * 0.25 = 12 < 20 -> doubles to 96 * 0.25 = 24 >= 20. */
	ASSERT_NEAR(layout.world_step, 96.0, 1e-9);
	ASSERT_NEAR(layout.screen_step, 24.0, 1e-9);

	/* Origin screen coordinate must match center-anchored zoom projection. */
	vis_x = (0.0 - canvas.cam_x - (double)canvas.view_w * 0.5) *
	            canvas.zoom +
	        (double)canvas.view_w * 0.5;
	vis_y = (0.0 - canvas.cam_y - (double)canvas.view_h * 0.5) *
	            canvas.zoom +
	        (double)canvas.view_h * 0.5;
	ASSERT_NEAR(layout.origin_screen_x, vis_x, 1e-9);
	ASSERT_NEAR(layout.origin_screen_y, vis_y, 1e-9);

	/* Round-trip origin screen pixel back through cursor_to_compositor -> world. */
	{
		int32_t ux = 0;
		int32_t uy = 0;
		double wx = 0.0;
		double wy = 0.0;

		syro_canvas_cursor_to_compositor(
			&canvas, (int32_t)lround(layout.origin_screen_x),
			(int32_t)lround(layout.origin_screen_y), &ux, &uy);
		syro_canvas_screen_to_world(&canvas, ux, uy, &wx, &wy);
		ASSERT_NEAR(wx, 0.0, 2.0);
		ASSERT_NEAR(wy, 0.0, 2.0);
	}

	/* First grid point screen position matches center-anchored zoom too. */
	vis_x = ((double)layout.first_index_x * layout.world_step -
	         canvas.cam_x - (double)canvas.view_w * 0.5) *
	            canvas.zoom +
	        (double)canvas.view_w * 0.5;
	vis_y = ((double)layout.first_index_y * layout.world_step -
	         canvas.cam_y - (double)canvas.view_h * 0.5) *
	            canvas.zoom +
	        (double)canvas.view_h * 0.5;
	ASSERT_NEAR(layout.first_screen_x, vis_x, 1e-9);
	ASSERT_NEAR(layout.first_screen_y, vis_y, 1e-9);

	return 0;
}

static int
test_grid_major_indices_and_validation(void)
{
	struct syro_canvas canvas;
	struct syro_grid_layout layout;

	ASSERT(syro_grid_is_major(0, 4));
	ASSERT(syro_grid_is_major(4, 4));
	ASSERT(syro_grid_is_major(-4, 4));
	ASSERT(syro_grid_is_major(-8, 4));
	ASSERT(!syro_grid_is_major(-3, 4));
	ASSERT(!syro_grid_is_major(1, 4));
	ASSERT(!syro_grid_is_major(0, 0));

	ASSERT(!syro_grid_compute(NULL, NULL, &layout));
	syro_canvas_init(&canvas, 100, 100);
	canvas.view_w = 0;
	ASSERT(!syro_grid_compute(&canvas, NULL, &layout));

	canvas.view_w = 100;
	ASSERT(syro_grid_compute(&canvas, NULL, &layout));
	ASSERT(layout.count_x > 0 && layout.count_y > 0);

	/* Anchoring origin at home viewport center places crosshair dead center. */
	{
		struct syro_grid_config cfg;

		syro_canvas_init(&canvas, 1920, 1080);
		syro_grid_config_default(&cfg);
		cfg.origin_x = 960.0;
		cfg.origin_y = 540.0;

		ASSERT(syro_grid_compute(&canvas, &cfg, &layout));
		ASSERT_NEAR(layout.origin_screen_x, 960.0, 1e-9);
		ASSERT_NEAR(layout.origin_screen_y, 540.0, 1e-9);
		ASSERT(layout.origin_visible);

		syro_canvas_pan(&canvas, 100.0, -50.0);
		ASSERT(syro_grid_compute(&canvas, &cfg, &layout));
		ASSERT_NEAR(layout.origin_screen_x, 860.0, 1e-9);
		ASSERT_NEAR(layout.origin_screen_y, 590.0, 1e-9);
	}

	return 0;
}

void
run_grid_tests(int *tests_run, int *tests_failed)
{
	run_grid_test("grid_origin_and_basic_pan",
	              test_grid_origin_and_basic_pan, tests_run, tests_failed);
	run_grid_test("grid_parallax_depth", test_grid_parallax_depth,
	              tests_run, tests_failed);
	run_grid_test("grid_zoom_step_adaptation_and_center_anchor",
	              test_grid_zoom_step_adaptation_and_center_anchor,
	              tests_run, tests_failed);
	run_grid_test("grid_major_indices_and_validation",
	              test_grid_major_indices_and_validation, tests_run,
	              tests_failed);
}
