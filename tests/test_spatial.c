#include <math.h>
#include <stdio.h>

#include "core/canvas.h"
#include "core/spatial.h"
#include "core/window_model.h"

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

typedef int (*spatial_test_fn)(void);

static int
run_spatial_test(const char *name, spatial_test_fn fn, int *tests_run,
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
test_spatial_directional_focus(void)
{
	struct syro_canvas c;
	struct syro_window_model m;
	struct syro_decor_extents d = {24, 2, 2, 2};
	int h1 = 1, h2 = 2, h3 = 3, h4 = 4, h5 = 5, h6 = 6;
	struct syro_win_node *center;
	struct syro_win_node *right_aligned;
	struct syro_win_node *right_far_down;
	struct syro_win_node *left_offscreen;
	struct syro_win_node *up_win;
	struct syro_win_node *down_win;

	syro_canvas_init(&c, 1920, 1080);
	syro_wm_model_init(&m, 32);

	/* Empty model */
	ASSERT(syro_spatial_find_neighbor(&m, &c, SYRO_DIR_RIGHT) == NULL);

	/* Focused center window at (500, 300), size 400x300 */
	center = syro_wm_model_add(&m, &h1, 500.0, 300.0, 400, 300, d);
	/* Directly right, aligned Y band */
	right_aligned = syro_wm_model_add(&m, &h2, 1300.0, 320.0, 400, 300, d);
	/* Slightly right in X, but way below in Y (should lose to right_aligned) */
	right_far_down =
		syro_wm_model_add(&m, &h3, 620.0, 1600.0, 400, 300, d);
	/* Far left off-screen */
	left_offscreen =
		syro_wm_model_add(&m, &h4, -1200.0, 280.0, 400, 300, d);
	/* Directly above */
	up_win = syro_wm_model_add(&m, &h5, 520.0, -400.0, 400, 300, d);
	/* Directly below (closer than right_far_down) */
	down_win = syro_wm_model_add(&m, &h6, 480.0, 900.0, 400, 300, d);

	syro_wm_model_set_focus(&m, center);
	ASSERT(syro_spatial_find_neighbor(&m, &c, SYRO_DIR_RIGHT) ==
	       right_aligned);
	ASSERT(syro_spatial_find_neighbor(&m, &c, SYRO_DIR_LEFT) ==
	       left_offscreen);
	ASSERT(syro_spatial_find_neighbor(&m, &c, SYRO_DIR_UP) == up_win);
	ASSERT(syro_spatial_find_neighbor(&m, &c, SYRO_DIR_DOWN) == down_win);

	/* No neighbor further left of left_offscreen */
	syro_wm_model_set_focus(&m, left_offscreen);
	ASSERT(syro_spatial_find_neighbor(&m, &c, SYRO_DIR_LEFT) == NULL);

	/* Diagonal cone fallback: only neighbor to the right is far below */
	syro_wm_model_remove(&m, right_aligned);
	syro_wm_model_remove(&m, down_win);
	syro_wm_model_remove(&m, up_win);
	syro_wm_model_set_focus(&m, center);
	ASSERT(syro_spatial_find_neighbor(&m, &c, SYRO_DIR_RIGHT) ==
	       right_far_down);

	/* Unfocused falls back to viewport center (960, 540) */
	syro_wm_model_set_focus(&m, NULL);
	ASSERT(syro_spatial_find_neighbor(&m, &c, SYRO_DIR_LEFT) == center);
	ASSERT(syro_spatial_find_neighbor(&m, &c, SYRO_DIR_DOWN) ==
	       right_far_down);

	syro_wm_model_destroy(&m);
	return 0;
}

static int
test_spatial_bookmarks(void)
{
	struct syro_bookmarks bm;
	double x = -1.0;
	double y = -1.0;
	double z = -1.0;

	syro_bookmarks_init(&bm);

	/* Slot 0 is always origin (0, 0, 1.0) and immutable */
	ASSERT(syro_bookmarks_get(&bm, 0, &x, &y, &z));
	ASSERT_NEAR(x, 0.0, 1e-9);
	ASSERT_NEAR(y, 0.0, 1e-9);
	ASSERT_NEAR(z, 1.0, 1e-9);
	ASSERT(!syro_bookmarks_save(&bm, 0, 500.0, 600.0, 0.5));
	ASSERT(!syro_bookmarks_clear(&bm, 0));

	/* Empty user slots return false */
	ASSERT(!syro_bookmarks_get(&bm, 1, &x, &y, &z));
	ASSERT(!syro_bookmarks_get(&bm, 9, &x, &y, &z));
	ASSERT(!syro_bookmarks_get(&bm, 10, &x, &y, &z));

	/* Save, recall, overwrite, clear */
	ASSERT(syro_bookmarks_save(&bm, 3, -1234.5, 678.25, 0.75));
	ASSERT(syro_bookmarks_get(&bm, 3, &x, &y, &z));
	ASSERT_NEAR(x, -1234.5, 1e-9);
	ASSERT_NEAR(y, 678.25, 1e-9);
	ASSERT_NEAR(z, 0.75, 1e-9);

	/* Invalid zoom defaults to 1.0 */
	ASSERT(syro_bookmarks_save(&bm, 3, 100.0, -200.0, 0.0));
	ASSERT(syro_bookmarks_get(&bm, 3, &x, &y, &z));
	ASSERT_NEAR(x, 100.0, 1e-9);
	ASSERT_NEAR(y, -200.0, 1e-9);
	ASSERT_NEAR(z, 1.0, 1e-9);

	/* Out-of-range and non-finite rejected */
	ASSERT(!syro_bookmarks_save(&bm, 10, 0.0, 0.0, 1.0));
	ASSERT(!syro_bookmarks_save(&bm, 2, NAN, 0.0, 1.0));
	ASSERT(!syro_bookmarks_save(&bm, 2, 0.0, INFINITY, 1.0));

	/* Clear user slot */
	ASSERT(syro_bookmarks_clear(&bm, 3));
	ASSERT(!syro_bookmarks_get(&bm, 3, NULL, NULL, NULL));

	return 0;
}

static int
test_spatial_quick_arrange(void)
{
	struct syro_canvas c;
	struct syro_window_model m;
	struct syro_decor_extents d = {24, 2, 2, 2};
	struct syro_win_node *n;
	struct syro_content_rect r;
	struct syro_content_rect r2;
	int h = 1;

	syro_canvas_init(&c, 1920, 1080);
	syro_canvas_pan(&c, 500.0, -300.0);
	syro_wm_model_init(&m, 32);

	n = syro_wm_model_add(&m, &h, 650.0, -120.0, 800, 600, d);
	ASSERT(n != NULL);

	/* Center in viewport [500, 2420] x [-300, 780] */
	ASSERT(syro_spatial_compute_arrange(&c, n, SYRO_ARRANGE_CENTER, 160,
	                                    100, &r));
	ASSERT(r.width == 800 && r.height == 600);
	/* Outer width = 804 -> outer x = 500 + (1920-804)/2 = 1058 -> wx = 1060 */
	ASSERT_NEAR(r.wx, 1060.0, 1e-9);
	/* Outer height = 626 -> outer y = -300 + (1080-626)/2 = -73 -> wy = -49 */
	ASSERT_NEAR(r.wy, -49.0, 1e-9);

	/* Left + Right halves align flush with zero gap/overlap */
	ASSERT(syro_spatial_compute_arrange(&c, n, SYRO_ARRANGE_LEFT_HALF, 160,
	                                    100, &r));
	ASSERT(syro_spatial_compute_arrange(&c, n, SYRO_ARRANGE_RIGHT_HALF, 160,
	                                    100, &r2));
	ASSERT_NEAR(r.wx - d.left, 500.0, 1e-9);
	ASSERT_NEAR(r.wx + r.width + d.right, r2.wx - d.left, 1e-9);
	ASSERT_NEAR(r2.wx + r2.width + d.right, 2420.0, 1e-9);
	ASSERT_NEAR(r.wy - d.top, -300.0, 1e-9);
	ASSERT_NEAR(r.wy + r.height + d.bottom, 780.0, 1e-9);

	/* Top + Bottom halves align flush with zero gap/overlap */
	ASSERT(syro_spatial_compute_arrange(&c, n, SYRO_ARRANGE_TOP_HALF, 160,
	                                    100, &r));
	ASSERT(syro_spatial_compute_arrange(&c, n, SYRO_ARRANGE_BOTTOM_HALF,
	                                    160, 100, &r2));
	ASSERT_NEAR(r.wy - d.top, -300.0, 1e-9);
	ASSERT_NEAR(r.wy + r.height + d.bottom, r2.wy - d.top, 1e-9);
	ASSERT_NEAR(r2.wy + r2.height + d.bottom, 780.0, 1e-9);

	/* Toggle maximize saves original rect and restores cleanly */
	ASSERT(!n->has_saved_pre_max);
	ASSERT(syro_spatial_toggle_maximize(&c, n, 160, 100, &r));
	ASSERT(n->has_saved_pre_max);
	ASSERT_NEAR(r.wx - d.left, 500.0, 1e-9);
	ASSERT_NEAR(r.wy - d.top, -300.0, 1e-9);
	ASSERT(r.width == 1920 - 4 && r.height == 1080 - 26);

	n->wx = r.wx;
	n->wy = r.wy;
	n->width = r.width;
	n->height = r.height;

	ASSERT(syro_spatial_toggle_maximize(&c, n, 160, 100, &r2));
	ASSERT(!n->has_saved_pre_max);
	ASSERT_NEAR(r2.wx, 650.0, 1e-9);
	ASSERT_NEAR(r2.wy, -120.0, 1e-9);
	ASSERT(r2.width == 800 && r2.height == 600);

	/* Tiny viewport clamps safely without unsigned underflow */
	syro_canvas_set_viewport(&c, 10, 10);
	ASSERT(syro_spatial_compute_arrange(&c, n, SYRO_ARRANGE_LEFT_HALF, 160,
	                                    100, &r));
	ASSERT(r.width == 160 && r.height == 100);

	syro_wm_model_destroy(&m);
	return 0;
}

static int
test_spatial_magnetic_snapping(void)
{
	struct syro_canvas c;
	struct syro_window_model m;
	struct syro_decor_extents d = {24, 2, 2, 2};
	struct syro_win_node *moving;
	struct syro_win_node *neighbor;
	struct syro_win_node *far_vertical;
	struct syro_snap_result s;
	int h1 = 1, h2 = 2, h3 = 3;

	syro_canvas_init(&c, 1920, 1080);
	syro_wm_model_init(&m, 32);

	moving = syro_wm_model_add(&m, &h1, 200.0, 200.0, 400, 300, d);
	/* Neighbor outer box: [798, 1202] x [176, 502] */
	neighbor = syro_wm_model_add(&m, &h2, 800.0, 200.0, 400, 300, d);
	/* Distant vertical window at X=1000, Y=2000 (should not snap X near Y=200) */
	far_vertical = syro_wm_model_add(&m, &h3, 1000.0, 2000.0, 400, 300, d);
	(void)neighbor;
	(void)far_vertical;

	/* Snap to viewport left + top edges within 16 px */
	s = syro_spatial_snap_move(&m, &c, moving, 12.0, 34.0, 16.0);
	ASSERT(s.snapped_x && s.snapped_y);
	ASSERT_NEAR(s.wx, 2.0, 1e-9);  /* outer left = 0 */
	ASSERT_NEAR(s.wy, 24.0, 1e-9); /* outer top = 0 */

	/* Snap to viewport right + bottom edges */
	s = syro_spatial_snap_move(&m, &c, moving, 1510.0, 770.0, 16.0);
	ASSERT(s.snapped_x && s.snapped_y);
	ASSERT_NEAR(s.wx + 400.0 + d.right, 1920.0, 1e-9);
	ASSERT_NEAR(s.wy + 300.0 + d.bottom, 1080.0, 1e-9);

	/* Snap moving right edge flush against neighbor left edge (798) */
	/* moving outer right = raw_wx + 402; target = 798 -> raw_wx = 396 */
	s = syro_spatial_snap_move(&m, &c, moving, 386.0, 210.0, 16.0);
	ASSERT(s.snapped_x);
	ASSERT_NEAR(s.wx, 396.0, 1e-9);
	/* Also snaps moving top to neighbor top (176 -> wy = 200) */
	ASSERT(s.snapped_y);
	ASSERT_NEAR(s.wy, 200.0, 1e-9);

	/* Breakaway past threshold (17 px away from neighbor) */
	s = syro_spatial_snap_move(&m, &c, moving, 378.0, 260.0, 16.0);
	ASSERT(!s.snapped_x && !s.snapped_y);
	ASSERT_NEAR(s.wx, 378.0, 1e-9);
	ASSERT_NEAR(s.wy, 260.0, 1e-9);

	/* Far vertical window at Y=2000 does not pull X at Y=200 */
	/* far_vertical outer left = 998; moving outer right at raw_wx=590 is 992 */
	s = syro_spatial_snap_move(&m, &c, moving, 590.0, 260.0, 16.0);
	ASSERT(!s.snapped_x);
	ASSERT_NEAR(s.wx, 590.0, 1e-9);

	/* Zero threshold disables snapping */
	s = syro_spatial_snap_move(&m, &c, moving, 5.0, 28.0, 0.0);
	ASSERT(!s.snapped_x && !s.snapped_y);
	ASSERT_NEAR(s.wx, 5.0, 1e-9);
	ASSERT_NEAR(s.wy, 28.0, 1e-9);

	syro_wm_model_destroy(&m);
	return 0;
}

void
run_spatial_tests(int *tests_run, int *tests_failed)
{
	run_spatial_test("spatial_directional_focus",
	                 test_spatial_directional_focus, tests_run,
	                 tests_failed);
	run_spatial_test("spatial_bookmarks", test_spatial_bookmarks, tests_run,
	                 tests_failed);
	run_spatial_test("spatial_quick_arrange", test_spatial_quick_arrange,
	                 tests_run, tests_failed);
	run_spatial_test("spatial_magnetic_snapping",
	                 test_spatial_magnetic_snapping, tests_run,
	                 tests_failed);
}
