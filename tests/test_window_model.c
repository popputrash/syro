#include <math.h>
#include <stdint.h>
#include <stdio.h>

#include "core/window_model.h"

#define ASSERT(cond)                                                          \
	do {                                                                  \
		if (!(cond)) {                                                \
			fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__,         \
			        __LINE__, #cond);                             \
			return 1;                                             \
		}                                                             \
	} while (0)

#define ASSERT_NEAR(a, b, eps) ASSERT(fabs((a) - (b)) <= (eps))

typedef int (*wm_test_fn)(void);

static int
run_wm_test(const char *name, wm_test_fn fn, int *tests_run, int *tests_failed)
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
test_wm_add_remove_destroy(void)
{
	struct syro_window_model m;
	struct syro_decor_extents d = {20, 2, 2, 2};
	int h1 = 1, h2 = 2, h3 = 3;
	struct syro_win_node *n1;
	struct syro_win_node *n2;
	struct syro_win_node *n3;

	syro_wm_model_init(&m, 32);
	ASSERT(m.head == NULL);
	ASSERT(m.tail == NULL);
	ASSERT(m.focused == NULL);
	ASSERT(m.count == 0);
	ASSERT(m.cascade_step == 32);

	n1 = syro_wm_model_add(&m, &h1, 10.0, 20.0, 400, 300, d);
	n2 = syro_wm_model_add(&m, &h2, 30.0, 40.0, 500, 350, d);
	n3 = syro_wm_model_add(&m, &h3, 50.0, 60.0, 600, 400, d);
	ASSERT(n1 != NULL && n2 != NULL && n3 != NULL);
	ASSERT(n1->id == 1 && n2->id == 2 && n3->id == 3);
	ASSERT(m.count == 3);

	/* Head-insertion order: [n3, n2, n1] */
	ASSERT(m.head == n3);
	ASSERT(m.tail == n1);
	ASSERT(n3->prev == NULL && n3->next == n2);
	ASSERT(n2->prev == n3 && n2->next == n1);
	ASSERT(n1->prev == n2 && n1->next == NULL);

	/* Remove middle */
	ASSERT(syro_wm_model_remove(&m, n2) == NULL);
	ASSERT(m.count == 2);
	ASSERT(m.head == n3 && m.tail == n1);
	ASSERT(n3->next == n1 && n1->prev == n3);

	/* Remove head */
	ASSERT(syro_wm_model_remove(&m, n3) == NULL);
	ASSERT(m.count == 1);
	ASSERT(m.head == n1 && m.tail == n1);
	ASSERT(n1->prev == NULL && n1->next == NULL);

	/* Remove last */
	ASSERT(syro_wm_model_remove(&m, n1) == NULL);
	ASSERT(m.count == 0);
	ASSERT(m.head == NULL && m.tail == NULL);

	/* Add again and destroy */
	n1 = syro_wm_model_add(&m, &h1, 0.0, 0.0, 100, 100, d);
	n2 = syro_wm_model_add(&m, &h2, 0.0, 0.0, 100, 100, d);
	syro_wm_model_set_focus(&m, n1);
	ASSERT(n1 != NULL && n2 != NULL);
	syro_wm_model_destroy(&m);
	ASSERT(m.head == NULL && m.tail == NULL);
	ASSERT(m.focused == NULL);
	ASSERT(m.count == 0);

	return 0;
}

static int
test_wm_focus_transfer(void)
{
	struct syro_window_model m;
	struct syro_decor_extents d = {0, 0, 0, 0};
	int h1 = 1, h2 = 2, h3 = 3;
	struct syro_win_node *n1;
	struct syro_win_node *n2;
	struct syro_win_node *n3;

	syro_wm_model_init(&m, 32);
	n1 = syro_wm_model_add(&m, &h1, 0.0, 0.0, 100, 100, d);
	n2 = syro_wm_model_add(&m, &h2, 0.0, 0.0, 100, 100, d);
	n3 = syro_wm_model_add(&m, &h3, 0.0, 0.0, 100, 100, d);
	/* List is [n3, n2, n1] */

	syro_wm_model_set_focus(&m, n2);
	ASSERT(m.focused == n2);

	/* Removing unfocused node preserves current focus */
	ASSERT(syro_wm_model_remove(&m, n1) == n2);
	ASSERT(m.focused == n2);

	/* Removing focused non-head node transfers focus to head (n3) */
	ASSERT(syro_wm_model_remove(&m, n2) == n3);
	ASSERT(m.focused == n3);

	/* Add n1 back at head -> [n1, n3]; remove focused head -> focus becomes n3?
	   Wait: if focused is n1 (head) and removed, focus becomes new head n3. */
	n1 = syro_wm_model_add(&m, &h1, 0.0, 0.0, 100, 100, d);
	syro_wm_model_set_focus(&m, n1);
	ASSERT(syro_wm_model_remove(&m, n1) == n3);
	ASSERT(m.focused == n3);

	/* Removing final focused node clears focus */
	ASSERT(syro_wm_model_remove(&m, n3) == NULL);
	ASSERT(m.focused == NULL);

	syro_wm_model_destroy(&m);
	return 0;
}

static int
test_wm_raise_and_find(void)
{
	struct syro_window_model m;
	struct syro_decor_extents d = {0, 0, 0, 0};
	int h1 = 1, h2 = 2, h3 = 3, h4 = 4;
	struct syro_win_node *n1;
	struct syro_win_node *n2;
	struct syro_win_node *n3;

	syro_wm_model_init(&m, 32);
	ASSERT(syro_wm_model_raise(&m, NULL) == 0);

	/* 1 window */
	n1 = syro_wm_model_add(&m, &h1, 0.0, 0.0, 100, 100, d);
	ASSERT(syro_wm_model_raise(&m, n1) == 0);
	ASSERT(m.head == n1 && m.tail == n1);

	/* 2 windows: [n2, n1] */
	n2 = syro_wm_model_add(&m, &h2, 0.0, 0.0, 100, 100, d);
	ASSERT(syro_wm_model_raise(&m, n2) == 0);
	ASSERT(syro_wm_model_raise(&m, n1) == 1);
	ASSERT(m.head == n1 && m.tail == n2);
	ASSERT(n1->prev == NULL && n1->next == n2);
	ASSERT(n2->prev == n1 && n2->next == NULL);

	/* 3 windows: [n3, n1, n2] */
	n3 = syro_wm_model_add(&m, &h3, 0.0, 0.0, 100, 100, d);
	ASSERT(m.head == n3 && m.tail == n2);
	ASSERT(syro_wm_model_raise(&m, n2) == 2);
	/* Now [n2, n3, n1] */
	ASSERT(m.head == n2 && m.tail == n1);
	ASSERT(n2->prev == NULL && n2->next == n3);
	ASSERT(n3->prev == n2 && n3->next == n1);
	ASSERT(n1->prev == n3 && n1->next == NULL);

	/* Raise middle: n3 takes 1 step */
	ASSERT(syro_wm_model_raise(&m, n3) == 1);
	ASSERT(m.head == n3 && m.tail == n1);
	ASSERT(n3->next == n2 && n2->next == n1);

	/* find_by_handle */
	ASSERT(syro_wm_model_find_by_handle(&m, &h1) == n1);
	ASSERT(syro_wm_model_find_by_handle(&m, &h2) == n2);
	ASSERT(syro_wm_model_find_by_handle(&m, &h3) == n3);
	ASSERT(syro_wm_model_find_by_handle(&m, &h4) == NULL);
	ASSERT(syro_wm_model_find_by_handle(&m, NULL) == NULL);

	syro_wm_model_destroy(&m);
	return 0;
}

static int
test_wm_compute_spawn_pos(void)
{
	struct syro_window_model m;
	struct syro_canvas c;
	struct syro_decor_extents d = {20, 2, 2, 2};
	double wx = 0.0;
	double wy = 0.0;
	int h = 1;
	struct syro_win_node *parent;

	syro_wm_model_init(&m, 32);
	syro_canvas_init(&c, 1920, 1080);

	/* Centered outer box: 804x622 in 1920x1080 -> outer (558, 229) -> content (560, 249) */
	/* Slot 0: (0 % 6 - 2) * 32 = -64 -> (496, 185) */
	syro_wm_model_compute_spawn_pos(&m, &c, 0, 0, d, NULL, &wx, &wy);
	ASSERT_NEAR(wx, 496.0, 1e-9);
	ASSERT_NEAR(wy, 185.0, 1e-9);
	ASSERT(m.cascade_index == 1);

	/* Slot 1: -32 -> (528, 217) */
	syro_wm_model_compute_spawn_pos(&m, &c, 800, 600, d, NULL, &wx, &wy);
	ASSERT_NEAR(wx, 528.0, 1e-9);
	ASSERT_NEAR(wy, 217.0, 1e-9);

	/* Slots 2..5 + wrap back to slot 0 at index 6 */
	syro_wm_model_compute_spawn_pos(&m, &c, 800, 600, d, NULL, &wx, &wy);
	ASSERT_NEAR(wx, 560.0, 1e-9);
	ASSERT_NEAR(wy, 249.0, 1e-9);

	syro_wm_model_compute_spawn_pos(&m, &c, 800, 600, d, NULL, &wx, &wy);
	ASSERT_NEAR(wx, 592.0, 1e-9);
	ASSERT_NEAR(wy, 281.0, 1e-9);

	syro_wm_model_compute_spawn_pos(&m, &c, 800, 600, d, NULL, &wx, &wy);
	ASSERT_NEAR(wx, 624.0, 1e-9);
	ASSERT_NEAR(wy, 313.0, 1e-9);

	syro_wm_model_compute_spawn_pos(&m, &c, 800, 600, d, NULL, &wx, &wy);
	ASSERT_NEAR(wx, 656.0, 1e-9);
	ASSERT_NEAR(wy, 345.0, 1e-9);

	/* Slot 6 wraps to -64, with shifted camera */
	c.cam_x = -1000.0;
	c.cam_y = 500.0;
	syro_wm_model_compute_spawn_pos(&m, &c, 800, 600, d, NULL, &wx, &wy);
	ASSERT_NEAR(wx, -1000.0 + 496.0, 1e-9);
	ASSERT_NEAR(wy, 500.0 + 185.0, 1e-9);

	/* Tall window clamp at slot 0 (index 12) */
	m.cascade_index = 12;
	c.cam_x = 0.0;
	c.cam_y = 200.0;
	syro_wm_model_compute_spawn_pos(&m, &c, 800, 1000, d, NULL, &wx, &wy);
	/* Unclamped outer_y = 200 + (1080 - 1022)/2 = 229, wy = 249, -64 => 185 < 200+20+8 */
	ASSERT_NEAR(wy, 228.0, 1e-9);

	/* Parent-centered transient does not advance cascade_index */
	parent = syro_wm_model_add(&m, &h, 2000.0, -500.0, 1000, 800, d);
	ASSERT(parent != NULL);
	m.cascade_index = 4;
	syro_wm_model_compute_spawn_pos(&m, &c, 400, 200, d, parent, &wx, &wy);
	/* Parent center: (2500, -100) -> child (2300, -200) */
	ASSERT_NEAR(wx, 2300.0, 1e-9);
	ASSERT_NEAR(wy, -200.0, 1e-9);
	ASSERT(m.cascade_index == 4);

	/* Zero-size parent falls back to 800x600 */
	parent->width = 0;
	parent->height = 0;
	syro_wm_model_compute_spawn_pos(&m, &c, 0, 0, d, parent, &wx, &wy);
	ASSERT_NEAR(wx, 2000.0, 1e-9);
	ASSERT_NEAR(wy, -500.0, 1e-9);

	syro_wm_model_destroy(&m);
	return 0;
}

static int
test_wm_sync_from_screen(void)
{
	struct syro_window_model m;
	struct syro_canvas c;
	struct syro_decor_extents d = {20, 2, 2, 2};
	struct syro_win_node *node;
	int h = 1;

	syro_wm_model_init(&m, 32);
	syro_canvas_init(&c, 1920, 1080);
	node = syro_wm_model_add(&m, &h, 0.0, 0.0, 640, 480, d);
	ASSERT(node != NULL);

	/* Positive camera offset */
	c.cam_x = 1250.5;
	c.cam_y = 300.25;
	syro_wm_model_sync_from_screen(node, &c, 100, -50, 800, 600);
	ASSERT_NEAR(node->wx, 1350.5, 1e-9);
	ASSERT_NEAR(node->wy, 250.25, 1e-9);
	ASSERT(node->width == 800);
	ASSERT(node->height == 600);

	/* Negative camera offset and zero size keeps existing width/height */
	c.cam_x = -2000.0;
	c.cam_y = -1500.0;
	syro_wm_model_sync_from_screen(node, &c, -250, 400, 0, 0);
	ASSERT_NEAR(node->wx, -2250.0, 1e-9);
	ASSERT_NEAR(node->wy, -1100.0, 1e-9);
	ASSERT(node->width == 800);
	ASSERT(node->height == 600);

	syro_wm_model_destroy(&m);
	return 0;
}

static int
test_wm_hit_test(void)
{
	struct syro_window_model m;
	struct syro_canvas c;
	struct syro_decor_extents d = {24, 4, 4, 4};
	struct syro_decor_extents no_tb = {0, 4, 4, 4};
	struct syro_win_node *zero;
	struct syro_win_node *bottom;
	struct syro_win_node *top;
	struct syro_hit_result hit;
	int h1 = 1, h2 = 2, h3 = 3;

	syro_wm_model_init(&m, 32);
	syro_canvas_init(&c, 1920, 1080);
	c.cam_x = 100.0;
	c.cam_y = -50.0;

	/* Empty model miss */
	hit = syro_wm_model_hit_test(&m, &c, 200, 200);
	ASSERT(hit.node == NULL && hit.part == SYRO_HIT_NONE);

	/* Bottom window at screen (100, 150) -> world (200, 100) */
	bottom = syro_wm_model_add(&m, &h1, 200.0, 100.0, 300, 200, d);
	/* Top overlapping window at screen (250, 200) -> world (350, 150) */
	top = syro_wm_model_add(&m, &h2, 350.0, 150.0, 200, 150, d);
	/* Zero-size node at head should be skipped */
	zero = syro_wm_model_add(&m, &h3, 200.0, 100.0, 0, 200, d);
	ASSERT(bottom != NULL && top != NULL && zero != NULL);

	/* Empty space outside both */
	hit = syro_wm_model_hit_test(&m, &c, 50, 50);
	ASSERT(hit.node == NULL && hit.part == SYRO_HIT_NONE);

	/* Bottom content region */
	hit = syro_wm_model_hit_test(&m, &c, 100, 150);
	ASSERT(hit.node == bottom && hit.part == SYRO_HIT_CONTENT);

	/* Bottom titlebar region: y in [126, 150), x in [96, 404) */
	hit = syro_wm_model_hit_test(&m, &c, 96, 126);
	ASSERT(hit.node == bottom && hit.part == SYRO_HIT_TITLEBAR);
	hit = syro_wm_model_hit_test(&m, &c, 95, 126);
	ASSERT(hit.node == NULL && hit.part == SYRO_HIT_NONE);

	/* Bottom left, right, bottom borders (clear of top's outer rect) */
	hit = syro_wm_model_hit_test(&m, &c, 96, 200);
	ASSERT(hit.node == bottom && hit.part == SYRO_HIT_BORDER);
	hit = syro_wm_model_hit_test(&m, &c, 400, 160);
	ASSERT(hit.node == bottom && hit.part == SYRO_HIT_BORDER);
	hit = syro_wm_model_hit_test(&m, &c, 150, 350);
	ASSERT(hit.node == bottom && hit.part == SYRO_HIT_BORDER);
	hit = syro_wm_model_hit_test(&m, &c, 150, 354);
	ASSERT(hit.node == NULL && hit.part == SYRO_HIT_NONE);

	/* Overlap area hits top window first */
	hit = syro_wm_model_hit_test(&m, &c, 300, 250);
	ASSERT(hit.node == top && hit.part == SYRO_HIT_CONTENT);
	hit = syro_wm_model_hit_test(&m, &c, 300, 180);
	ASSERT(hit.node == top && hit.part == SYRO_HIT_TITLEBAR);

	/* Raising bottom flips Z-order precedence */
	syro_wm_model_raise(&m, bottom);
	hit = syro_wm_model_hit_test(&m, &c, 300, 250);
	ASSERT(hit.node == bottom && hit.part == SYRO_HIT_CONTENT);

	/* Window without titlebar has no titlebar hit above content */
	top->decor = no_tb;
	syro_wm_model_raise(&m, top);
	hit = syro_wm_model_hit_test(&m, &c, 300, 199);
	ASSERT(hit.node == bottom && hit.part == SYRO_HIT_CONTENT);
	hit = syro_wm_model_hit_test(&m, &c, 449, 199);
	ASSERT(hit.node == NULL && hit.part == SYRO_HIT_NONE);
	hit = syro_wm_model_hit_test(&m, &c, 246, 200);
	ASSERT(hit.node == top && hit.part == SYRO_HIT_BORDER);

	/* Negative camera offset hit-testing */
	c.cam_x = -200.0;
	c.cam_y = -100.0;
	/* bottom at world (200, 100) -> screen (400, 200) */
	hit = syro_wm_model_hit_test(&m, &c, 400, 200);
	ASSERT(hit.node == bottom && hit.part == SYRO_HIT_CONTENT);

	syro_wm_model_destroy(&m);
	return 0;
}

static int
test_wm_is_on_screen(void)
{
	struct syro_window_model m;
	struct syro_canvas c;
	struct syro_decor_extents d = {20, 4, 4, 4};
	struct syro_win_node *node;
	int h = 1;

	syro_wm_model_init(&m, 32);
	syro_canvas_init(&c, 1920, 1080);

	node = syro_wm_model_add(&m, &h, 100.0, 100.0, 400, 300, d);
	ASSERT(node != NULL);
	ASSERT(syro_wm_model_is_on_screen(node, &c, 0));

	/* Content off right edge, only left decor border overlaps screen */
	node->wx = 1923.0;
	node->wy = 100.0;
	ASSERT(syro_wm_model_is_on_screen(node, &c, 0));

	/* Flush outside right edge (ox0 = 1924 - 4 = 1920) */
	node->wx = 1924.0;
	ASSERT(!syro_wm_model_is_on_screen(node, &c, 0));
	ASSERT(syro_wm_model_is_on_screen(node, &c, 10));
	node->wx = 1934.0;
	ASSERT(!syro_wm_model_is_on_screen(node, &c, 10));

	/* Left edge off-screen with positive right decor */
	node->wx = -403.0;
	node->wy = 100.0;
	ASSERT(syro_wm_model_is_on_screen(node, &c, 0));
	node->wx = -404.0;
	ASSERT(!syro_wm_model_is_on_screen(node, &c, 0));
	ASSERT(syro_wm_model_is_on_screen(node, &c, 1));

	/* Top/bottom edges */
	node->wx = 100.0;
	node->wy = 1100.0;
	ASSERT(!syro_wm_model_is_on_screen(node, &c, 0));
	node->wy = 1099.0;
	ASSERT(syro_wm_model_is_on_screen(node, &c, 0));

	/* Far off-screen in camera space */
	c.cam_x = -50000.0;
	c.cam_y = 50000.0;
	ASSERT(!syro_wm_model_is_on_screen(node, &c, 64));

	ASSERT(!syro_wm_model_is_on_screen(NULL, &c, 0));
	ASSERT(!syro_wm_model_is_on_screen(node, NULL, 0));

	syro_wm_model_destroy(&m);
	return 0;
}

static int
test_wm_title_fits_viewport(void)
{
	struct syro_canvas c;
	struct syro_window_model m;
	struct syro_decor_extents d = {22, 2, 2, 2};
	struct syro_decor_extents no_title_d = {0, 2, 2, 2};
	struct syro_win_node *node;
	int h = 1;

	syro_canvas_init(&c, 1920, 1080);
	syro_wm_model_init(&m, 32);

	/* Centered inside viewport: [558, 1362] x [178, 200] */
	node = syro_wm_model_add(&m, &h, 560.0, 200.0, 800, 600, d);
	ASSERT(node != NULL);
	ASSERT(syro_wm_model_title_fits_viewport(node, &c));

	/* Straddling left edge (x0 < 4 and negative x0) */
	node->wx = 5.0; /* x0 = 3 < 4 */
	ASSERT(!syro_wm_model_title_fits_viewport(node, &c));
	node->wx = -10.0; /* x0 = -12 */
	ASSERT(!syro_wm_model_title_fits_viewport(node, &c));
	node->wx = 6.0; /* x0 = 4 */
	ASSERT(syro_wm_model_title_fits_viewport(node, &c));

	/* Straddling right edge (x1 > 1920 - 4) */
	node->wx = 1115.0; /* x1 = 1917 > 1916 */
	ASSERT(!syro_wm_model_title_fits_viewport(node, &c));
	node->wx = 1114.0; /* x1 = 1916 */
	ASSERT(syro_wm_model_title_fits_viewport(node, &c));

	/* Straddling top edge (y0 < 4 and negative y0) */
	node->wx = 560.0;
	node->wy = 25.0; /* y0 = 3 < 4 */
	ASSERT(!syro_wm_model_title_fits_viewport(node, &c));
	node->wy = 10.0; /* y0 = -12 */
	ASSERT(!syro_wm_model_title_fits_viewport(node, &c));
	node->wy = 26.0; /* y0 = 4 */
	ASSERT(syro_wm_model_title_fits_viewport(node, &c));

	/* Straddling bottom edge (y1 > 1080 - 4) */
	node->wy = 1077.0; /* y1 = 1077 > 1076 */
	ASSERT(!syro_wm_model_title_fits_viewport(node, &c));
	node->wy = 1076.0; /* y1 = 1076 */
	ASSERT(syro_wm_model_title_fits_viewport(node, &c));

	/* Far off-screen in +/- X and +/- Y, then pan back inside */
	node->wy = 200.0;
	syro_canvas_pan(&c, 50000.0, 0.0);
	ASSERT(!syro_wm_model_title_fits_viewport(node, &c));
	syro_canvas_pan(&c, -100000.0, 0.0);
	ASSERT(!syro_wm_model_title_fits_viewport(node, &c));
	syro_canvas_set_origin(&c);
	syro_canvas_pan(&c, 0.0, 50000.0);
	ASSERT(!syro_wm_model_title_fits_viewport(node, &c));
	syro_canvas_pan(&c, 0.0, -100000.0);
	ASSERT(!syro_wm_model_title_fits_viewport(node, &c));
	syro_canvas_set_origin(&c);
	ASSERT(syro_wm_model_title_fits_viewport(node, &c));

	/* decor.top == 0 */
	node->decor = no_title_d;
	ASSERT(!syro_wm_model_title_fits_viewport(node, &c));
	node->decor = d;

	/* Zero viewport and NULL guards */
	ASSERT(!syro_wm_model_title_fits_viewport(NULL, &c));
	ASSERT(!syro_wm_model_title_fits_viewport(node, NULL));
	syro_canvas_set_viewport(&c, 0, 1080);
	ASSERT(!syro_wm_model_title_fits_viewport(node, &c));
	syro_canvas_set_viewport(&c, 1920, 0);
	ASSERT(!syro_wm_model_title_fits_viewport(node, &c));

	syro_wm_model_destroy(&m);
	return 0;
}

static int
test_wm_cycle_and_visibility(void)
{
	struct syro_canvas c;
	struct syro_window_model m;
	struct syro_decor_extents d = {24, 2, 2, 2};
	int h1 = 1, h2 = 2, h3 = 3;
	struct syro_win_node *n1;
	struct syro_win_node *n2;
	struct syro_win_node *n3;
	struct syro_rect r;

	syro_canvas_init(&c, 1920, 1080);
	syro_wm_model_init(&m, 32);

	/* Empty cycle */
	ASSERT(syro_wm_model_cycle(&m, true) == NULL);

	/* Single node cycle */
	n1 = syro_wm_model_add(&m, &h1, 100.0, 100.0, 400, 300, d);
	ASSERT(syro_wm_model_cycle(&m, true) == n1);
	ASSERT(m.focused == n1 && m.head == n1 && m.tail == n1);

	/* 3-node forward & backward cycle: initially [n3, n2, n1] */
	n2 = syro_wm_model_add(&m, &h2, 2000.0, 100.0, 400, 300, d);
	n3 = syro_wm_model_add(&m, &h3, -500.0, -500.0, 400, 300, d);
	ASSERT(m.head == n3 && m.tail == n1);

	ASSERT(syro_wm_model_cycle(&m, true) == n2);
	ASSERT(m.head == n2 && m.tail == n3 && m.focused == n2);
	ASSERT(n2->prev == NULL && n2->next == n1);
	ASSERT(n1->prev == n2 && n1->next == n3);
	ASSERT(n3->prev == n1 && n3->next == NULL);

	ASSERT(syro_wm_model_cycle(&m, true) == n1);
	ASSERT(m.head == n1 && m.tail == n2 && m.focused == n1);

	ASSERT(syro_wm_model_cycle(&m, false) == n2);
	ASSERT(m.head == n2 && m.tail == n3 && m.focused == n2);

	/* Outer rect and fully-on-screen check */
	r = syro_wm_model_outer_rect(n1);
	ASSERT_NEAR(r.x, 98.0, 1e-9);
	ASSERT_NEAR(r.y, 76.0, 1e-9);
	ASSERT_NEAR(r.width, 404.0, 1e-9);
	ASSERT_NEAR(r.height, 326.0, 1e-9);

	ASSERT(syro_wm_model_is_fully_on_screen(n1, &c));
	ASSERT(!syro_wm_model_is_fully_on_screen(n2, &c));
	ASSERT(!syro_wm_model_is_fully_on_screen(n3, &c));

	/* Partially off-screen right edge */
	n1->wx = 1520.0; /* ox1 = 1922 > 1920 */
	ASSERT(!syro_wm_model_is_fully_on_screen(n1, &c));
	n1->wx = 1518.0; /* ox1 = 1920 */
	ASSERT(syro_wm_model_is_fully_on_screen(n1, &c));

	ASSERT(!syro_wm_model_is_fully_on_screen(NULL, &c));
	ASSERT(!syro_wm_model_is_fully_on_screen(n1, NULL));

	syro_wm_model_destroy(&m);
	return 0;
}

static int
test_wm_fullscreen_effective_decor(void)
{
	struct syro_canvas c;
	struct syro_window_model m;
	struct syro_decor_extents d = {24, 2, 2, 2};
	struct syro_win_node *n;
	struct syro_rect r;
	struct syro_hit_result hit;
	int h = 1;

	syro_canvas_init(&c, 1920, 1080);
	syro_wm_model_init(&m, 32);

	n = syro_wm_model_add(&m, &h, 0.0, 0.0, 1920, 1080, d);
	ASSERT(n != NULL);
	n->is_fullscreen = true;

	r = syro_wm_model_outer_rect(n);
	ASSERT_NEAR(r.x, 0.0, 1e-9);
	ASSERT_NEAR(r.y, 0.0, 1e-9);
	ASSERT_NEAR(r.width, 1920.0, 1e-9);
	ASSERT_NEAR(r.height, 1080.0, 1e-9);

	ASSERT(syro_wm_model_is_fully_on_screen(n, &c));
	ASSERT(!syro_wm_model_title_fits_viewport(n, &c));

	hit = syro_wm_model_hit_test(&m, &c, 10, 10);
	ASSERT(hit.node == n && hit.part == SYRO_HIT_CONTENT);
	hit = syro_wm_model_hit_test(&m, &c, 10, -5);
	ASSERT(hit.node == NULL && hit.part == SYRO_HIT_NONE);

	syro_wm_model_destroy(&m);
	return 0;
}

static int
test_wm_bounds_and_find_by_id(void)
{
	struct syro_window_model m;
	struct syro_decor_extents d = {24, 2, 2, 2};
	struct syro_win_node *n1;
	struct syro_win_node *n2;
	struct syro_rect b;
	int h1 = 1, h2 = 2;

	syro_wm_model_init(&m, 32);
	ASSERT(!syro_wm_model_bounds(&m, &b));
	ASSERT(syro_wm_model_find_by_id(&m, 1) == NULL);

	/* n1 outer: [-102, 302] x [-224, 102] */
	n1 = syro_wm_model_add(&m, &h1, -100.0, -200.0, 400, 300, d);
	/* n2 outer: [1998, 2502] x [776, 1202] */
	n2 = syro_wm_model_add(&m, &h2, 2000.0, 800.0, 500, 400, d);

	ASSERT(syro_wm_model_find_by_id(&m, n1->id) == n1);
	ASSERT(syro_wm_model_find_by_id(&m, n2->id) == n2);
	ASSERT(syro_wm_model_find_by_id(&m, 0) == NULL);

	ASSERT(syro_wm_model_bounds(&m, &b));
	ASSERT_NEAR(b.x, -102.0, 1e-9);
	ASSERT_NEAR(b.y, -224.0, 1e-9);
	ASSERT_NEAR(b.width, 2604.0, 1e-9);
	ASSERT_NEAR(b.height, 1426.0, 1e-9);

	syro_wm_model_destroy(&m);
	return 0;
}

void
run_window_model_tests(int *tests_run, int *tests_failed)
{
	run_wm_test("wm_add_remove_destroy", test_wm_add_remove_destroy,
	            tests_run, tests_failed);
	run_wm_test("wm_focus_transfer", test_wm_focus_transfer, tests_run,
	            tests_failed);
	run_wm_test("wm_raise_and_find", test_wm_raise_and_find, tests_run,
	            tests_failed);
	run_wm_test("wm_compute_spawn_pos", test_wm_compute_spawn_pos,
	            tests_run, tests_failed);
	run_wm_test("wm_sync_from_screen", test_wm_sync_from_screen, tests_run,
	            tests_failed);
	run_wm_test("wm_hit_test", test_wm_hit_test, tests_run, tests_failed);
	run_wm_test("wm_is_on_screen", test_wm_is_on_screen, tests_run,
	            tests_failed);
	run_wm_test("wm_title_fits_viewport", test_wm_title_fits_viewport,
	            tests_run, tests_failed);
	run_wm_test("wm_cycle_and_visibility", test_wm_cycle_and_visibility,
	            tests_run, tests_failed);
	run_wm_test("wm_fullscreen_effective_decor",
	            test_wm_fullscreen_effective_decor, tests_run,
	            tests_failed);
	run_wm_test("wm_bounds_and_find_by_id", test_wm_bounds_and_find_by_id,
	            tests_run, tests_failed);
}
