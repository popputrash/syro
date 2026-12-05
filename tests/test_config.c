#include <math.h>
#include <stdio.h>
#include <string.h>

#include "core/config.h"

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

typedef int (*cfg_test_fn)(void);

static int
run_cfg_test(const char *name, cfg_test_fn fn, int *tests_run,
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

static void
count_warn(size_t line_num, const char *message, void *user_data)
{
	int *count = user_data;

	(void)line_num;
	(void)message;
	(*count)++;
}

static int
test_config_defaults_and_paths(void)
{
	struct syro_config cfg;
	char path[256];

	syro_config_default(&cfg);
	ASSERT(cfg.mod_key == SYRO_MOD_KEY_LOGO);
	ASSERT(cfg.cascade_step == 36);
	ASSERT(cfg.tap_to_click && cfg.natural_scroll &&
	       cfg.two_finger_scroll && cfg.disable_while_typing);
	ASSERT_NEAR(cfg.scroll_speed_x, 1.5, 1e-9);
	ASSERT_NEAR(cfg.scroll_speed_y, 1.5, 1e-9);
	ASSERT(cfg.empty_canvas_pan && cfg.scroll_latch_ms == 150);
	ASSERT(cfg.inertia);
	ASSERT_NEAR(cfg.friction, 6.5, 1e-9);
	ASSERT(cfg.jump_duration_ms == 220 && cfg.frame_interval_ms == 8);
	ASSERT(cfg.border_width == 2 && cfg.titlebar_height == 24);
	ASSERT(cfg.active_color == 0xff4a6fa5u);
	ASSERT(cfg.inactive_color == 0xff2b303bu);
	ASSERT_NEAR(cfg.snap_distance, 16.0, 1e-9);
	ASSERT_NEAR(cfg.overview_margin, 64.0, 1e-9);
	ASSERT_NEAR(cfg.min_zoom, 0.15, 1e-9);
	ASSERT(cfg.binding_count == 0);

	ASSERT(syro_config_default_path("/xdg/cfg", "/home/u", path,
	                                sizeof(path)));
	ASSERT(strcmp(path, "/xdg/cfg/syro/syro.conf") == 0);
	ASSERT(syro_config_default_path("", "/home/u", path, sizeof(path)));
	ASSERT(strcmp(path, "/home/u/.config/syro/syro.conf") == 0);
	ASSERT(!syro_config_default_path(NULL, NULL, path, sizeof(path)));
	ASSERT(!syro_config_default_path("/xdg", NULL, path, 8));
	return 0;
}

static int
test_config_parse_overrides_and_bindings(void)
{
	struct syro_config cfg;
	int warns = 0;
	const char *ini =
		"# syro user config\n"
		"[general]\n"
		"mod = alt\n"
		"terminal = \"foot\"\n"
		"launcher = wmenu-run # inline comment\n"
		"cascade_step = 48\n"
		"\n"
		"[trackpad]\n"
		"tap_to_click = false\n"
		"natural_scroll = off\n"
		"two_finger_scroll = yes\n"
		"disable_while_typing = 0\n"
		"scroll_speed_x = 2.25\n"
		"scroll_speed_y = 1.75\n"
		"empty_canvas_pan = false\n"
		"scroll_latch_ms = 200\n"
		"\n"
		"[physics]\n"
		"inertia = false\n"
		"friction = 9.0\n"
		"jump_duration_ms = 180\n"
		"frame_interval_ms = 12\n"
		"\n"
		"[decor]\n"
		"border_width = 4\n"
		"titlebar_height = 20\n"
		"active_color = #6e9eff\n"
		"inactive_color = 0xff1e222a\n"
		"title_color = #ffffff\n"
		"inactive_title_color = 0xff888888\n"
		"font = \"monospace:pixelsize=13\"\n"
		"\n"
		"[spatial]\n"
		"snap_distance = 24\n"
		"overview_margin = 96\n"
		"min_zoom = 0.2\n"
		"\n"
		"[bindings]\n"
		"Mod+d = spawn wmenu-run\n"
		"Mod+Shift+r = reload\n";

	ASSERT(syro_config_parse_str(&cfg, ini, count_warn, &warns));
	ASSERT(warns == 0);

	ASSERT(cfg.mod_key == SYRO_MOD_KEY_ALT);
	ASSERT(strcmp(cfg.terminal, "foot") == 0);
	ASSERT(strcmp(cfg.launcher, "wmenu-run") == 0);
	ASSERT(cfg.cascade_step == 48);

	ASSERT(!cfg.tap_to_click && !cfg.natural_scroll &&
	       cfg.two_finger_scroll && !cfg.disable_while_typing);
	ASSERT_NEAR(cfg.scroll_speed_x, 2.25, 1e-9);
	ASSERT_NEAR(cfg.scroll_speed_y, 1.75, 1e-9);
	ASSERT(!cfg.empty_canvas_pan && cfg.scroll_latch_ms == 200);

	ASSERT(!cfg.inertia);
	ASSERT_NEAR(cfg.friction, 9.0, 1e-9);
	ASSERT(cfg.jump_duration_ms == 180 && cfg.frame_interval_ms == 12);

	ASSERT(cfg.border_width == 4 && cfg.titlebar_height == 20);
	ASSERT(cfg.active_color == 0xff6e9effu);
	ASSERT(cfg.inactive_color == 0xff1e222au);
	ASSERT(cfg.active_title_color == 0xffffffffu);
	ASSERT(cfg.inactive_title_color == 0xff888888u);
	ASSERT(strcmp(cfg.font, "monospace:pixelsize=13") == 0);

	ASSERT_NEAR(cfg.snap_distance, 24.0, 1e-9);
	ASSERT_NEAR(cfg.overview_margin, 96.0, 1e-9);
	ASSERT_NEAR(cfg.min_zoom, 0.2, 1e-9);

	ASSERT(cfg.binding_count == 2);
	ASSERT(cfg.bindings[0].mods == SYRO_BIND_MOD_MOD);
	ASSERT(strcmp(cfg.bindings[0].key, "d") == 0);
	ASSERT(strcmp(cfg.bindings[0].action, "spawn wmenu-run") == 0);
	ASSERT(cfg.bindings[1].mods ==
	       (SYRO_BIND_MOD_MOD | SYRO_BIND_MOD_SHIFT));
	ASSERT(strcmp(cfg.bindings[1].key, "r") == 0);
	ASSERT(strcmp(cfg.bindings[1].action, "reload") == 0);

	return 0;
}

static int
test_config_invalid_values_and_reload_idempotence(void)
{
	struct syro_config cfg;
	int warns = 0;
	const char *bad_ini =
		"orphan = 1\n"
		"[general]\n"
		"mod = meta\n"
		"cascade_step = 9999\n"
		"unknown_key = foo\n"
		"[decor]\n"
		"active_color = notacolor\n"
		"border_width = 5\n"
		"[unknown_sec]\n"
		"x = 1\n"
		"[bindings]\n"
		"BadMod+x = quit\n"
		"Mod+x =\n"
		"Mod+y = overview\n";

	ASSERT(!syro_config_parse_str(&cfg, bad_ini, count_warn, &warns));
	ASSERT(warns >= 7);
	/* Invalid entries preserved defaults, valid entries still applied */
	ASSERT(cfg.mod_key == SYRO_MOD_KEY_LOGO);
	ASSERT(cfg.cascade_step == 36);
	ASSERT(cfg.active_color == 0xff4a6fa5u);
	ASSERT(cfg.border_width == 5);
	ASSERT(cfg.binding_count == 1);
	ASSERT(strcmp(cfg.bindings[0].key, "y") == 0);

	/* Reloading fresh config resets previously overridden values */
	warns = 0;
	ASSERT(syro_config_parse_str(&cfg, "[general]\ncascade_step = 20\n",
	                             count_warn, &warns));
	ASSERT(warns == 0);
	ASSERT(cfg.cascade_step == 20);
	ASSERT(cfg.border_width == 2);
	ASSERT(cfg.binding_count == 0);

	/* Missing file leaves existing cfg untouched */
	ASSERT(!syro_config_load_file(&cfg, "/nonexistent/syro.conf",
	                              count_warn, &warns));
	ASSERT(cfg.cascade_step == 20);

	return 0;
}

void
run_config_tests(int *tests_run, int *tests_failed)
{
	run_cfg_test("config_defaults_and_paths",
	             test_config_defaults_and_paths, tests_run, tests_failed);
	run_cfg_test("config_parse_overrides_and_bindings",
	             test_config_parse_overrides_and_bindings, tests_run,
	             tests_failed);
	run_cfg_test("config_invalid_values_and_reload_idempotence",
	             test_config_invalid_values_and_reload_idempotence,
	             tests_run, tests_failed);
}
