#ifndef SYRO_CONFIG_H
#define SYRO_CONFIG_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define SYRO_CONFIG_MAX_BINDINGS 64
#define SYRO_CONFIG_STR_MAX      128
#define SYRO_CONFIG_KEY_MAX      48
#define SYRO_CONFIG_ACTION_MAX   160

/** Primary compositor modifier key selected in [general]. */
enum syro_mod_key {
	SYRO_MOD_KEY_LOGO = 0,
	SYRO_MOD_KEY_ALT,
	SYRO_MOD_KEY_CTRL,
};

/** Pure-core modifier bitmask for [bindings] entries (platform-agnostic). */
enum syro_bind_mod_flags {
	SYRO_BIND_MOD_NONE  = 0,
	SYRO_BIND_MOD_MOD   = 1u << 0, /* resolves to cfg.mod_key */
	SYRO_BIND_MOD_CTRL  = 1u << 1,
	SYRO_BIND_MOD_ALT   = 1u << 2,
	SYRO_BIND_MOD_LOGO  = 1u << 3,
	SYRO_BIND_MOD_SHIFT = 1u << 4,
};

/** One user-configured binding from the [bindings] section. */
struct syro_config_binding {
	uint32_t mods;
	char key[SYRO_CONFIG_KEY_MAX];
	char action[SYRO_CONFIG_ACTION_MAX];
};

/** Runtime configuration loaded from syro.conf (or compiled defaults). */
struct syro_config {
	/* [general] */
	enum syro_mod_key mod_key;
	char terminal[SYRO_CONFIG_STR_MAX];
	char launcher[SYRO_CONFIG_STR_MAX];
	uint32_t cascade_step;

	/* [trackpad] */
	bool tap_to_click;
	bool natural_scroll;
	bool two_finger_scroll;
	bool disable_while_typing;
	double scroll_speed_x;
	double scroll_speed_y;
	bool empty_canvas_pan;
	uint32_t scroll_latch_ms;

	/* [physics] */
	bool inertia;
	double friction;
	uint32_t jump_duration_ms;
	uint32_t frame_interval_ms;

	/* [decor] */
	uint32_t border_width;
	uint32_t titlebar_height;
	uint32_t active_color;
	uint32_t inactive_color;
	uint32_t active_title_color;
	uint32_t inactive_title_color;
	char font[SYRO_CONFIG_STR_MAX];

	/* [spatial] */
	double snap_distance;
	double overview_margin;
	double min_zoom;

	/* [bindings] */
	struct syro_config_binding bindings[SYRO_CONFIG_MAX_BINDINGS];
	size_t binding_count;
};

typedef void (*syro_config_warn_fn)(size_t line_num, const char *message,
                                    void *user_data);

/** Populate cfg with compiled-in defaults. */
void syro_config_default(struct syro_config *cfg);

/**
 * Parse INI text into a fresh default-initialized copy and commit it into cfg.
 * Unknown sections/keys or invalid values invoke warn_cb (if non-NULL) and keep
 * default/prior valid field values. Returns true if text was parsed cleanly
 * (with zero warnings), false if any warning occurred or arguments are NULL.
 */
bool syro_config_parse_str(struct syro_config *cfg, const char *text,
                           syro_config_warn_fn warn_cb, void *warn_data);

/**
 * Load and parse an INI config file into cfg. If the file cannot be opened or
 * read, cfg is left unmodified and false is returned. Returns true if the file
 * was read and applied (even if individual lines emitted warnings).
 */
bool syro_config_load_file(struct syro_config *cfg, const char *path,
                           syro_config_warn_fn warn_cb, void *warn_data);

/**
 * Build default config path: $XDG_CONFIG_HOME/syro/syro.conf, falling back to
 * $HOME/.config/syro/syro.conf. Returns false if neither env var is usable or
 * out_buf is too small.
 */
bool syro_config_default_path(const char *xdg_config_home, const char *home,
                              char *out_buf, size_t out_size);

#endif
