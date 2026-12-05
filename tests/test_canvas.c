#include <math.h>
#include <stdint.h>
#include <stdio.h>

#include "core/canvas.h"

#define ASSERT(cond)                                                          \
	do {                                                                  \
		if (!(cond)) {                                                \
			fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__,         \
			        __LINE__, #cond);                             \
			return 1;                                             \
		}                                                             \
	} while (0)

#define ASSERT_NEAR(a, b, eps) ASSERT(fabs((a) - (b)) <= (eps))

typedef int (*canvas_test_fn)(void);

static int
run_canvas_test(const char *name, canvas_test_fn fn, int *tests_run,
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
test_canvas_init_and_viewport(void)
{
	struct syro_canvas c;

	syro_canvas_init(&c, 1920, 1080);
	ASSERT_NEAR(c.cam_x, 0.0, 1e-9);
	ASSERT_NEAR(c.cam_y, 0.0, 1e-9);
	ASSERT_NEAR(c.zoom, 1.0, 1e-9);
	ASSERT(c.view_w == 1920);
	ASSERT(c.view_h == 1080);

	syro_canvas_pan(&c, 250.0, -125.0);
	syro_canvas_set_viewport(&c, 2560, 1440);
	ASSERT(c.view_w == 2560);
	ASSERT(c.view_h == 1440);
	ASSERT_NEAR(c.cam_x, 250.0, 1e-9);
	ASSERT_NEAR(c.cam_y, -125.0, 1e-9);
	ASSERT_NEAR(c.zoom, 1.0, 1e-9);

	syro_canvas_init(NULL, 800, 600);
	syro_canvas_set_viewport(NULL, 800, 600);
	return 0;
}

static int
test_canvas_pan_and_origin(void)
{
	struct syro_canvas c;

	syro_canvas_init(&c, 1920, 1080);

	syro_canvas_pan(&c, 120.0, 0.0);
	ASSERT_NEAR(c.cam_x, 120.0, 1e-9);
	ASSERT_NEAR(c.cam_y, 0.0, 1e-9);

	syro_canvas_pan(&c, -300.0, 0.0);
	ASSERT_NEAR(c.cam_x, -180.0, 1e-9);
	ASSERT_NEAR(c.cam_y, 0.0, 1e-9);

	syro_canvas_pan(&c, 0.0, 450.5);
	ASSERT_NEAR(c.cam_x, -180.0, 1e-9);
	ASSERT_NEAR(c.cam_y, 450.5, 1e-9);

	syro_canvas_pan(&c, 0.0, -700.5);
	ASSERT_NEAR(c.cam_x, -180.0, 1e-9);
	ASSERT_NEAR(c.cam_y, -250.0, 1e-9);

	/* Zoom-scaled panning and invalid zoom fallback */
	c.zoom = 0.5;
	syro_canvas_pan(&c, 50.0, -25.0);
	ASSERT_NEAR(c.cam_x, -80.0, 1e-9);
	ASSERT_NEAR(c.cam_y, -300.0, 1e-9);

	c.zoom = 0.0;
	syro_canvas_pan(&c, 10.0, 20.0);
	ASSERT_NEAR(c.cam_x, -70.0, 1e-9);
	ASSERT_NEAR(c.cam_y, -280.0, 1e-9);

	syro_canvas_set_origin(&c);
	ASSERT_NEAR(c.cam_x, 0.0, 1e-9);
	ASSERT_NEAR(c.cam_y, 0.0, 1e-9);
	ASSERT(c.view_w == 1920);
	ASSERT(c.view_h == 1080);

	syro_canvas_pan(NULL, 10.0, 10.0);
	syro_canvas_set_origin(NULL);
	return 0;
}

static int
test_canvas_world_screen_round_trip(void)
{
	struct syro_canvas c;
	int32_t sx = 0;
	int32_t sy = 0;
	double wx = 0.0;
	double wy = 0.0;

	syro_canvas_init(&c, 1920, 1080);

	/* Positive and negative world coordinates at origin */
	syro_canvas_world_to_screen(&c, 320.0, -140.0, &sx, &sy);
	ASSERT(sx == 320);
	ASSERT(sy == -140);
	syro_canvas_screen_to_world(&c, sx, sy, &wx, &wy);
	ASSERT_NEAR(wx, 320.0, 1e-9);
	ASSERT_NEAR(wy, -140.0, 1e-9);

	/* Negative and positive camera offsets with fractional world coords */
	c.cam_x = -500.25;
	c.cam_y = 1234.75;
	syro_canvas_world_to_screen(&c, -100.0, 1000.0, &sx, &sy);
	/* (-100 - (-500.25)) = 400.25 -> 400; (1000 - 1234.75) = -234.75 -> -235 */
	ASSERT(sx == 400);
	ASSERT(sy == -235);

	syro_canvas_world_to_screen(&c, -499.65, 1235.35, &sx, &sy);
	ASSERT(sx == 1);
	ASSERT(sy == 1);

	/* Compositor-space round trip stays unzoomed even when zoom != 1.0 */
	c.cam_x = 100.0;
	c.cam_y = -200.0;
	c.zoom = 2.0;
	syro_canvas_world_to_screen(&c, 150.0, -175.0, &sx, &sy);
	ASSERT(sx == 50);
	ASSERT(sy == 25);
	syro_canvas_screen_to_world(&c, sx, sy, &wx, &wy);
	ASSERT_NEAR(wx, 150.0, 1e-9);
	ASSERT_NEAR(wy, -175.0, 1e-9);

	/* Null pointer safety for partial output queries */
	sx = -999;
	sy = -999;
	syro_canvas_world_to_screen(&c, 110.0, -190.0, &sx, NULL);
	ASSERT(sx == 10);
	syro_canvas_world_to_screen(&c, 110.0, -190.0, NULL, &sy);
	ASSERT(sy == 10);

	wx = -999.0;
	wy = -999.0;
	syro_canvas_screen_to_world(&c, 20, 40, &wx, NULL);
	ASSERT_NEAR(wx, 120.0, 1e-9);
	syro_canvas_screen_to_world(&c, 20, 40, NULL, &wy);
	ASSERT_NEAR(wy, -160.0, 1e-9);

	syro_canvas_world_to_screen(NULL, 0.0, 0.0, &sx, &sy);
	syro_canvas_screen_to_world(NULL, 0, 0, &wx, &wy);
	return 0;
}

static int
test_canvas_extreme_clamp(void)
{
	struct syro_canvas c;
	int32_t sx = 0;
	int32_t sy = 0;

	syro_canvas_init(&c, 1920, 1080);

	syro_canvas_world_to_screen(&c, 1e15, -1e15, &sx, &sy);
	ASSERT(sx == 1000000);
	ASSERT(sy == -1000000);

	syro_canvas_world_to_screen(&c, -5e9, 5e9, &sx, &sy);
	ASSERT(sx == -1000000);
	ASSERT(sy == 1000000);

	syro_canvas_world_to_screen(&c, 1000000.4, -1000000.4, &sx, &sy);
	ASSERT(sx == 1000000);
	ASSERT(sy == -1000000);

	return 0;
}

static int
test_canvas_center_on_rect(void)
{
	struct syro_canvas c;
	struct syro_rect r = {1200.0, -800.0, 600.0, 400.0};
	double cam_x = 0.0;
	double cam_y = 0.0;
	int32_t cx_screen = 0;
	int32_t cy_screen = 0;

	syro_canvas_init(&c, 1920, 1080);
	syro_canvas_center_on_rect(&c, r, &cam_x, &cam_y);
	/* Rect center: (1500, -600); viewport half: (960, 540) */
	ASSERT_NEAR(cam_x, 540.0, 1e-9);
	ASSERT_NEAR(cam_y, -1140.0, 1e-9);

	c.cam_x = cam_x;
	c.cam_y = cam_y;
	syro_canvas_world_to_screen(&c, r.x + r.width / 2.0,
	                            r.y + r.height / 2.0, &cx_screen,
	                            &cy_screen);
	ASSERT(cx_screen == 960);
	ASSERT(cy_screen == 540);

	/* Zoomed-out centering: neuswc pivots around screen center (960, 540) */
	c.zoom = 0.5;
	syro_canvas_center_on_rect(&c, r, &cam_x, &cam_y);
	ASSERT_NEAR(cam_x, 540.0, 1e-9);
	ASSERT_NEAR(cam_y, -1140.0, 1e-9);

	c.cam_x = cam_x;
	c.cam_y = cam_y;
	syro_canvas_world_to_screen(&c, r.x + r.width / 2.0,
	                            r.y + r.height / 2.0, &cx_screen,
	                            &cy_screen);
	ASSERT(cx_screen == 960);
	ASSERT(cy_screen == 540);

	syro_canvas_center_on_rect(&c, r, &cam_x, NULL);
	syro_canvas_center_on_rect(&c, r, NULL, &cam_y);
	syro_canvas_center_on_rect(NULL, r, &cam_x, &cam_y);
	return 0;
}

static int
test_axis_value120_to_pan(void)
{
	ASSERT_NEAR(syro_axis_value120_to_pan(120, 48.0), 48.0, 1e-9);
	ASSERT_NEAR(syro_axis_value120_to_pan(-60, 48.0), -24.0, 1e-9);
	ASSERT_NEAR(syro_axis_value120_to_pan(15, 32.0), 4.0, 1e-9);
	ASSERT_NEAR(syro_axis_value120_to_pan(0, 48.0), 0.0, 1e-9);
	return 0;
}

static int
test_scroll_latch(void)
{
	struct syro_scroll_latch latch;

	syro_scroll_latch_init(&latch, 150);
	ASSERT(!latch.active);
	ASSERT(latch.timeout_ms == 150);

	/* Starting over a window does not pan and does not latch */
	ASSERT(!syro_scroll_latch_should_pan(&latch, true, 1000, 30));
	ASSERT(!latch.active);

	/* Finger-lift over window when unlatched returns false */
	ASSERT(!syro_scroll_latch_should_pan(&latch, true, 1010, 0));
	ASSERT(!latch.active);

	/* Finger-lift over empty canvas when unlatched returns true without latching */
	ASSERT(syro_scroll_latch_should_pan(&latch, false, 1020, 0));
	ASSERT(!latch.active);

	/* Empty-canvas non-zero scroll starts latch */
	ASSERT(syro_scroll_latch_should_pan(&latch, false, 1100, 24));
	ASSERT(latch.active);
	ASSERT(latch.last_time_ms == 1100);

	/* Passing window stays latched within timeout and refreshes timestamp */
	ASSERT(syro_scroll_latch_should_pan(&latch, true, 1200, 24));
	ASSERT(latch.active);
	ASSERT(latch.last_time_ms == 1200);

	/* Exact timeout boundary remains active */
	ASSERT(syro_scroll_latch_should_pan(&latch, true, 1350, 12));
	ASSERT(latch.active);
	ASSERT(latch.last_time_ms == 1350);

	/* Timeout expiry (dt > 150) drops latch over window */
	ASSERT(!syro_scroll_latch_should_pan(&latch, true, 1501, 12));
	ASSERT(!latch.active);

	/* Finger-lift (value120 == 0) while latched over window clears latch and returns true */
	ASSERT(syro_scroll_latch_should_pan(&latch, false, 2000, 20));
	ASSERT(latch.active);
	ASSERT(syro_scroll_latch_should_pan(&latch, true, 2040, 0));
	ASSERT(!latch.active);
	ASSERT(!syro_scroll_latch_should_pan(&latch, true, 2050, 20));

	/* uint32_t timestamp wraparound across UINT32_MAX */
	ASSERT(syro_scroll_latch_should_pan(&latch, false, UINT32_MAX - 50U, 15));
	ASSERT(latch.active);
	/* Elapsed = 50 - (UINT32_MAX - 50) = 101 <= 150 */
	ASSERT(syro_scroll_latch_should_pan(&latch, true, 50U, 15));
	ASSERT(latch.active);
	ASSERT(latch.last_time_ms == 50U);
	/* Elapsed = 201 - 50 = 151 > 150 */
	ASSERT(!syro_scroll_latch_should_pan(&latch, true, 201U, 15));
	ASSERT(!latch.active);

	/* NULL latch safety */
	ASSERT(syro_scroll_latch_should_pan(NULL, false, 10, 20));
	ASSERT(!syro_scroll_latch_should_pan(NULL, true, 10, 20));
	return 0;
}

static int
test_canvas_zoom_and_overview(void)
{
	struct syro_canvas c;
	struct syro_overview_state ov;
	struct syro_rect bounds = {-1000.0, -500.0, 3000.0, 1500.0};
	int32_t ux = 0;
	int32_t uy = 0;
	double tx = 0.0;
	double ty = 0.0;
	double tz = 0.0;
	uint64_t fid = 0;

	syro_canvas_init(&c, 1920, 1080);

	/* Cursor unprojection at zoom = 1.0 is identity */
	syro_canvas_cursor_to_compositor(&c, 400, 300, &ux, &uy);
	ASSERT(ux == 400 && uy == 300);

	/* At zoom = 0.5 around center (960, 540): visual (460, 290) -> (-40, 40) */
	c.zoom = 0.5;
	syro_canvas_cursor_to_compositor(&c, 460, 290, &ux, &uy);
	ASSERT(ux == -40 && uy == 40);
	/* Screen center stays invariant */
	syro_canvas_cursor_to_compositor(&c, 960, 540, &ux, &uy);
	ASSERT(ux == 960 && uy == 540);

	/* Fit bounds with 64px margin: avail 1792x952 -> min(1792/3000, 952/1500) */
	ASSERT(syro_canvas_fit_bounds(&c, bounds, 64.0, 0.15, &tx, &ty, &tz));
	/* Bounds center = (500, 250) -> cam = (500 - 960, 250 - 540) = (-460, -290) */
	ASSERT_NEAR(tx, -460.0, 1e-9);
	ASSERT_NEAR(ty, -290.0, 1e-9);
	ASSERT_NEAR(tz, 1792.0 / 3000.0, 1e-9);

	/* Small bounds clamp zoom at 1.0 (never zoom in for overview) */
	bounds = (struct syro_rect){100.0, 100.0, 400.0, 300.0};
	ASSERT(syro_canvas_fit_bounds(&c, bounds, 64.0, 0.15, &tx, &ty, &tz));
	ASSERT_NEAR(tz, 1.0, 1e-9);

	/* Huge bounds clamp at min_zoom */
	bounds = (struct syro_rect){-50000.0, -50000.0, 100000.0, 100000.0};
	ASSERT(syro_canvas_fit_bounds(&c, bounds, 64.0, 0.15, &tx, &ty, &tz));
	ASSERT_NEAR(tz, 0.15, 1e-9);

	/* Invalid / empty bounds return false */
	bounds = (struct syro_rect){0.0, 0.0, 0.0, 100.0};
	ASSERT(!syro_canvas_fit_bounds(&c, bounds, 64.0, 0.15, &tx, &ty, &tz));

	/* Overview snapshot enter / cancel / accept */
	syro_overview_init(&ov);
	ASSERT(!ov.active);
	ASSERT(!syro_overview_cancel(&ov, &tx, &ty, &tz, &fid));

	syro_overview_enter(&ov, 250.0, -125.0, 1.25, 42);
	ASSERT(ov.active);
	ASSERT(syro_overview_cancel(&ov, &tx, &ty, &tz, &fid));
	ASSERT(!ov.active);
	ASSERT_NEAR(tx, 250.0, 1e-9);
	ASSERT_NEAR(ty, -125.0, 1e-9);
	ASSERT_NEAR(tz, 1.25, 1e-9);
	ASSERT(fid == 42);

	syro_overview_enter(&ov, 10.0, 20.0, 1.0, 7);
	syro_overview_accept(&ov);
	ASSERT(!ov.active);
	ASSERT(!syro_overview_cancel(&ov, &tx, &ty, &tz, &fid));

	return 0;
}

void
run_canvas_tests(int *tests_run, int *tests_failed)
{
	run_canvas_test("canvas_init_and_viewport",
	                test_canvas_init_and_viewport, tests_run, tests_failed);
	run_canvas_test("canvas_pan_and_origin", test_canvas_pan_and_origin,
	                tests_run, tests_failed);
	run_canvas_test("canvas_world_screen_round_trip",
	                test_canvas_world_screen_round_trip, tests_run,
	                tests_failed);
	run_canvas_test("canvas_extreme_clamp", test_canvas_extreme_clamp,
	                tests_run, tests_failed);
	run_canvas_test("canvas_center_on_rect", test_canvas_center_on_rect,
	                tests_run, tests_failed);
	run_canvas_test("axis_value120_to_pan", test_axis_value120_to_pan,
	                tests_run, tests_failed);
	run_canvas_test("scroll_latch", test_scroll_latch, tests_run,
	                tests_failed);
	run_canvas_test("canvas_zoom_and_overview",
	                test_canvas_zoom_and_overview, tests_run, tests_failed);
}
