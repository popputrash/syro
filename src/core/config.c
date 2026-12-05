#include "core/config.h"

#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SYRO_CONFIG_MAX_FILE_BYTES (256u * 1024u)

enum config_section {
	SEC_NONE = 0,
	SEC_GENERAL,
	SEC_TRACKPAD,
	SEC_PHYSICS,
	SEC_DECOR,
	SEC_SPATIAL,
	SEC_BINDINGS,
	SEC_UNKNOWN,
};

static void
emit_warn(syro_config_warn_fn warn_cb, void *warn_data, size_t line_num,
          const char *msg, bool *had_warning)
{
	*had_warning = true;
	if (warn_cb != NULL) {
		warn_cb(line_num, msg, warn_data);
	}
}

static bool
streq_nocase(const char *a, const char *b)
{
	while (*a != '\0' && *b != '\0') {
		if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) {
			return false;
		}
		a++;
		b++;
	}
	return *a == '\0' && *b == '\0';
}

static char *
trim_inplace(char *s)
{
	char *end;

	while (*s != '\0' && isspace((unsigned char)*s)) {
		s++;
	}
	end = s + strlen(s);
	while (end > s && isspace((unsigned char)end[-1])) {
		end--;
	}
	*end = '\0';
	return s;
}

static bool
is_hex_color_token(const char *p)
{
	size_t n = 0;

	if (p[0] != '#') {
		return false;
	}
	p++;
	while (isxdigit((unsigned char)p[n])) {
		n++;
	}
	return (n == 6 || n == 8) &&
	       (p[n] == '\0' || isspace((unsigned char)p[n]));
}

static void
strip_inline_comment(char *s)
{
	bool in_quote = false;

	for (char *p = s; *p != '\0'; p++) {
		if (*p == '"') {
			in_quote = !in_quote;
		} else if (!in_quote && *p == '#' &&
		           (p == s ||
		            (isspace((unsigned char)p[-1]) &&
		             !is_hex_color_token(p)))) {
			*p = '\0';
			return;
		}
	}
}

static bool
parse_bool_val(const char *val, bool *out)
{
	if (streq_nocase(val, "true") || streq_nocase(val, "yes") ||
	    streq_nocase(val, "on") || strcmp(val, "1") == 0) {
		*out = true;
		return true;
	}
	if (streq_nocase(val, "false") || streq_nocase(val, "no") ||
	    streq_nocase(val, "off") || strcmp(val, "0") == 0) {
		*out = false;
		return true;
	}
	return false;
}

static bool
parse_u32_range(const char *val, uint32_t min_v, uint32_t max_v, uint32_t *out)
{
	char *end = NULL;
	unsigned long parsed;

	if (val == NULL || val[0] == '\0' || val[0] == '-') {
		return false;
	}
	errno = 0;
	parsed = strtoul(val, &end, 10);
	if (errno != 0 || end == val || *end != '\0') {
		return false;
	}
	if (parsed < min_v || parsed > max_v) {
		return false;
	}
	*out = (uint32_t)parsed;
	return true;
}

static bool
parse_color_val(const char *val, uint32_t *out)
{
	const char *p = val;
	char *end = NULL;
	unsigned long parsed;
	size_t digits;

	if (p == NULL || p[0] == '\0') {
		return false;
	}
	if (p[0] == '#') {
		p++;
	} else if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
		p += 2;
	} else {
		return false;
	}

	digits = strlen(p);
	if (digits != 6 && digits != 8) {
		return false;
	}
	for (size_t i = 0; i < digits; i++) {
		if (!isxdigit((unsigned char)p[i])) {
			return false;
		}
	}

	errno = 0;
	parsed = strtoul(p, &end, 16);
	if (errno != 0 || end == p || *end != '\0' || parsed > 0xffffffffUL) {
		return false;
	}
	if (digits == 6) {
		parsed |= 0xff000000UL;
	}
	*out = (uint32_t)parsed;
	return true;
}

static bool
parse_double_range(const char *val, double min_v, double max_v, double *out)
{
	char *end = NULL;
	double parsed;

	if (val == NULL || val[0] == '\0') {
		return false;
	}
	errno = 0;
	parsed = strtod(val, &end);
	if (errno != 0 || end == val || *end != '\0' || !isfinite(parsed)) {
		return false;
	}
	if (parsed < min_v || parsed > max_v) {
		return false;
	}
	*out = parsed;
	return true;
}

static void
copy_unquoted(char *dst, size_t dst_size, const char *src)
{
	size_t len;

	if (dst == NULL || dst_size == 0 || src == NULL) {
		return;
	}
	len = strlen(src);
	if (len >= 2 && src[0] == '"' && src[len - 1] == '"') {
		src++;
		len -= 2;
	}
	if (len >= dst_size) {
		len = dst_size - 1;
	}
	memcpy(dst, src, len);
	dst[len] = '\0';
}

static bool
parse_binding_lhs(const char *lhs, uint32_t *out_mods, char *out_key,
                  size_t out_key_size)
{
	char buf[128];
	char *p;
	uint32_t mods = SYRO_BIND_MOD_NONE;
	bool have_key = false;

	if (lhs == NULL || lhs[0] == '\0' || strlen(lhs) >= sizeof(buf)) {
		return false;
	}
	strcpy(buf, lhs);

	p = buf;
	while (*p != '\0') {
		char *plus = strchr(p, '+');
		char *tok;

		if (plus != NULL) {
			*plus = '\0';
		}
		tok = trim_inplace(p);
		if (tok[0] == '\0') {
			return false;
		}

		if (plus != NULL) {
			if (streq_nocase(tok, "mod")) {
				mods |= SYRO_BIND_MOD_MOD;
			} else if (streq_nocase(tok, "ctrl") ||
			           streq_nocase(tok, "control")) {
				mods |= SYRO_BIND_MOD_CTRL;
			} else if (streq_nocase(tok, "alt")) {
				mods |= SYRO_BIND_MOD_ALT;
			} else if (streq_nocase(tok, "logo") ||
			           streq_nocase(tok, "super")) {
				mods |= SYRO_BIND_MOD_LOGO;
			} else if (streq_nocase(tok, "shift")) {
				mods |= SYRO_BIND_MOD_SHIFT;
			} else {
				return false;
			}
			p = plus + 1;
		} else {
			if (strlen(tok) >= out_key_size) {
				return false;
			}
			strcpy(out_key, tok);
			have_key = true;
			break;
		}
	}

	if (!have_key || out_key[0] == '\0') {
		return false;
	}
	*out_mods = mods;
	return true;
}

void
syro_config_default(struct syro_config *cfg)
{
	if (cfg == NULL) {
		return;
	}
	memset(cfg, 0, sizeof(*cfg));

	/* [general] */
	cfg->mod_key = SYRO_MOD_KEY_LOGO;
	cfg->terminal[0] = '\0';
	cfg->launcher[0] = '\0';
	cfg->cascade_step = 36;

	/* [trackpad] */
	cfg->tap_to_click = true;
	cfg->natural_scroll = true;
	cfg->two_finger_scroll = true;
	cfg->disable_while_typing = true;
	cfg->scroll_speed_x = 1.5;
	cfg->scroll_speed_y = 1.5;
	cfg->empty_canvas_pan = true;
	cfg->scroll_latch_ms = 150;

	/* [physics] */
	cfg->inertia = true;
	cfg->friction = 6.5;
	cfg->jump_duration_ms = 220;
	cfg->frame_interval_ms = 8;

	/* [decor] */
	cfg->border_width = 2;
	cfg->titlebar_height = 28;
	cfg->active_color = 0xff17181cu;
	cfg->inactive_color = 0xff121316u;
	cfg->active_title_color = 0xffe4e6ebu;
	cfg->inactive_title_color = 0xff6d727eu;
	snprintf(cfg->font, sizeof(cfg->font),
	         "SF Mono,monospace:pixelsize=13:style=Medium");

	/* [spatial] */
	cfg->snap_distance = 16.0;
	cfg->overview_margin = 64.0;
	cfg->min_zoom = 0.15;

	cfg->binding_count = 0;
}

static void
apply_kv(struct syro_config *cfg, enum config_section sec, const char *key,
         const char *val, size_t line_num, syro_config_warn_fn warn_cb,
         void *warn_data, bool *had_warning)
{
	switch (sec) {
	case SEC_GENERAL:
		if (streq_nocase(key, "mod")) {
			if (streq_nocase(val, "logo") ||
			    streq_nocase(val, "super")) {
				cfg->mod_key = SYRO_MOD_KEY_LOGO;
			} else if (streq_nocase(val, "alt")) {
				cfg->mod_key = SYRO_MOD_KEY_ALT;
			} else if (streq_nocase(val, "ctrl") ||
			           streq_nocase(val, "control")) {
				cfg->mod_key = SYRO_MOD_KEY_CTRL;
			} else {
				emit_warn(warn_cb, warn_data, line_num,
				          "invalid general.mod (expected logo|alt|ctrl)",
				          had_warning);
			}
		} else if (streq_nocase(key, "terminal")) {
			copy_unquoted(cfg->terminal, sizeof(cfg->terminal), val);
		} else if (streq_nocase(key, "launcher")) {
			copy_unquoted(cfg->launcher, sizeof(cfg->launcher), val);
		} else if (streq_nocase(key, "cascade_step")) {
			if (!parse_u32_range(val, 0, 256, &cfg->cascade_step)) {
				emit_warn(warn_cb, warn_data, line_num,
				          "invalid general.cascade_step (0..256)",
				          had_warning);
			}
		} else {
			emit_warn(warn_cb, warn_data, line_num,
			          "unknown key in [general]", had_warning);
		}
		break;

	case SEC_TRACKPAD:
		if (streq_nocase(key, "tap_to_click")) {
			if (!parse_bool_val(val, &cfg->tap_to_click)) {
				emit_warn(warn_cb, warn_data, line_num,
				          "invalid boolean for trackpad.tap_to_click",
				          had_warning);
			}
		} else if (streq_nocase(key, "natural_scroll")) {
			if (!parse_bool_val(val, &cfg->natural_scroll)) {
				emit_warn(warn_cb, warn_data, line_num,
				          "invalid boolean for trackpad.natural_scroll",
				          had_warning);
			}
		} else if (streq_nocase(key, "two_finger_scroll")) {
			if (!parse_bool_val(val, &cfg->two_finger_scroll)) {
				emit_warn(warn_cb, warn_data, line_num,
				          "invalid boolean for trackpad.two_finger_scroll",
				          had_warning);
			}
		} else if (streq_nocase(key, "disable_while_typing")) {
			if (!parse_bool_val(val, &cfg->disable_while_typing)) {
				emit_warn(warn_cb, warn_data, line_num,
				          "invalid boolean for trackpad.disable_while_typing",
				          had_warning);
			}
		} else if (streq_nocase(key, "scroll_speed_x")) {
			if (!parse_double_range(val, 0.1, 20.0,
			                        &cfg->scroll_speed_x)) {
				emit_warn(warn_cb, warn_data, line_num,
				          "invalid trackpad.scroll_speed_x (0.1..20.0)",
				          had_warning);
			}
		} else if (streq_nocase(key, "scroll_speed_y")) {
			if (!parse_double_range(val, 0.1, 20.0,
			                        &cfg->scroll_speed_y)) {
				emit_warn(warn_cb, warn_data, line_num,
				          "invalid trackpad.scroll_speed_y (0.1..20.0)",
				          had_warning);
			}
		} else if (streq_nocase(key, "empty_canvas_pan")) {
			if (!parse_bool_val(val, &cfg->empty_canvas_pan)) {
				emit_warn(warn_cb, warn_data, line_num,
				          "invalid boolean for trackpad.empty_canvas_pan",
				          had_warning);
			}
		} else if (streq_nocase(key, "scroll_latch_ms")) {
			if (!parse_u32_range(val, 0, 2000,
			                     &cfg->scroll_latch_ms)) {
				emit_warn(warn_cb, warn_data, line_num,
				          "invalid trackpad.scroll_latch_ms (0..2000)",
				          had_warning);
			}
		} else {
			emit_warn(warn_cb, warn_data, line_num,
			          "unknown key in [trackpad]", had_warning);
		}
		break;

	case SEC_PHYSICS:
		if (streq_nocase(key, "inertia")) {
			if (!parse_bool_val(val, &cfg->inertia)) {
				emit_warn(warn_cb, warn_data, line_num,
				          "invalid boolean for physics.inertia",
				          had_warning);
			}
		} else if (streq_nocase(key, "friction")) {
			if (!parse_double_range(val, 0.5, 40.0,
			                        &cfg->friction)) {
				emit_warn(warn_cb, warn_data, line_num,
				          "invalid physics.friction (0.5..40.0)",
				          had_warning);
			}
		} else if (streq_nocase(key, "jump_duration_ms")) {
			if (!parse_u32_range(val, 0, 2000,
			                     &cfg->jump_duration_ms)) {
				emit_warn(warn_cb, warn_data, line_num,
				          "invalid physics.jump_duration_ms (0..2000)",
				          had_warning);
			}
		} else if (streq_nocase(key, "frame_interval_ms")) {
			if (!parse_u32_range(val, 4, 60,
			                     &cfg->frame_interval_ms)) {
				emit_warn(warn_cb, warn_data, line_num,
				          "invalid physics.frame_interval_ms (4..60)",
				          had_warning);
			}
		} else {
			emit_warn(warn_cb, warn_data, line_num,
			          "unknown key in [physics]", had_warning);
		}
		break;

	case SEC_DECOR:
		if (streq_nocase(key, "border_width")) {
			if (!parse_u32_range(val, 0, 32, &cfg->border_width)) {
				emit_warn(warn_cb, warn_data, line_num,
				          "invalid decor.border_width (0..32)",
				          had_warning);
			}
		} else if (streq_nocase(key, "titlebar_height")) {
			if (!parse_u32_range(val, 0, 64,
			                     &cfg->titlebar_height)) {
				emit_warn(warn_cb, warn_data, line_num,
				          "invalid decor.titlebar_height (0..64)",
				          had_warning);
			}
		} else if (streq_nocase(key, "active_color")) {
			if (!parse_color_val(val, &cfg->active_color)) {
				emit_warn(warn_cb, warn_data, line_num,
				          "invalid hex color for decor.active_color",
				          had_warning);
			}
		} else if (streq_nocase(key, "inactive_color")) {
			if (!parse_color_val(val, &cfg->inactive_color)) {
				emit_warn(warn_cb, warn_data, line_num,
				          "invalid hex color for decor.inactive_color",
				          had_warning);
			}
		} else if (streq_nocase(key, "title_color") ||
		           streq_nocase(key, "active_title_color")) {
			if (!parse_color_val(val, &cfg->active_title_color)) {
				emit_warn(warn_cb, warn_data, line_num,
				          "invalid hex color for decor.title_color",
				          had_warning);
			}
		} else if (streq_nocase(key, "inactive_title_color")) {
			if (!parse_color_val(val, &cfg->inactive_title_color)) {
				emit_warn(warn_cb, warn_data, line_num,
				          "invalid hex color for decor.inactive_title_color",
				          had_warning);
			}
		} else if (streq_nocase(key, "font")) {
			copy_unquoted(cfg->font, sizeof(cfg->font), val);
		} else {
			emit_warn(warn_cb, warn_data, line_num,
			          "unknown key in [decor]", had_warning);
		}
		break;

	case SEC_SPATIAL:
		if (streq_nocase(key, "snap_distance")) {
			if (!parse_double_range(val, 0.0, 128.0,
			                        &cfg->snap_distance)) {
				emit_warn(warn_cb, warn_data, line_num,
				          "invalid spatial.snap_distance (0..128)",
				          had_warning);
			}
		} else if (streq_nocase(key, "overview_margin")) {
			if (!parse_double_range(val, 0.0, 512.0,
			                        &cfg->overview_margin)) {
				emit_warn(warn_cb, warn_data, line_num,
				          "invalid spatial.overview_margin (0..512)",
				          had_warning);
			}
		} else if (streq_nocase(key, "min_zoom")) {
			if (!parse_double_range(val, 0.1, 1.0,
			                        &cfg->min_zoom)) {
				emit_warn(warn_cb, warn_data, line_num,
				          "invalid spatial.min_zoom (0.1..1.0)",
				          had_warning);
			}
		} else {
			emit_warn(warn_cb, warn_data, line_num,
			          "unknown key in [spatial]", had_warning);
		}
		break;

	case SEC_BINDINGS: {
		uint32_t mods = SYRO_BIND_MOD_NONE;
		char key_name[SYRO_CONFIG_KEY_MAX];
		char action_buf[SYRO_CONFIG_ACTION_MAX];

		if (cfg->binding_count >= SYRO_CONFIG_MAX_BINDINGS) {
			emit_warn(warn_cb, warn_data, line_num,
			          "maximum [bindings] entries exceeded",
			          had_warning);
			return;
		}
		if (!parse_binding_lhs(key, &mods, key_name, sizeof(key_name))) {
			emit_warn(warn_cb, warn_data, line_num,
			          "invalid key combo in [bindings]",
			          had_warning);
			return;
		}
		copy_unquoted(action_buf, sizeof(action_buf), val);
		if (action_buf[0] == '\0') {
			emit_warn(warn_cb, warn_data, line_num,
			          "empty action in [bindings]", had_warning);
			return;
		}

		cfg->bindings[cfg->binding_count].mods = mods;
		strcpy(cfg->bindings[cfg->binding_count].key, key_name);
		strcpy(cfg->bindings[cfg->binding_count].action, action_buf);
		cfg->binding_count++;
		break;
	}

	case SEC_NONE:
		emit_warn(warn_cb, warn_data, line_num,
		          "key-value entry outside any [section]", had_warning);
		break;

	case SEC_UNKNOWN:
		break;
	}
}

bool
syro_config_parse_str(struct syro_config *cfg, const char *text,
                      syro_config_warn_fn warn_cb, void *warn_data)
{
	struct syro_config tmp;
	enum config_section sec = SEC_NONE;
	const char *p;
	size_t line_num = 0;
	bool had_warning = false;

	if (cfg == NULL || text == NULL) {
		return false;
	}

	syro_config_default(&tmp);
	p = text;

	while (*p != '\0') {
		char line[512];
		const char *nl = strchr(p, '\n');
		size_t len = (nl != NULL) ? (size_t)(nl - p) : strlen(p);
		char *s;

		line_num++;
		if (len >= sizeof(line)) {
			emit_warn(warn_cb, warn_data, line_num,
			          "line exceeds maximum length", &had_warning);
			p = (nl != NULL) ? (nl + 1) : (p + len);
			continue;
		}

		memcpy(line, p, len);
		line[len] = '\0';
		p = (nl != NULL) ? (nl + 1) : (p + len);

		if (len > 0 && line[len - 1] == '\r') {
			line[len - 1] = '\0';
		}
		strip_inline_comment(line);
		s = trim_inplace(line);
		if (s[0] == '\0' || s[0] == ';') {
			continue;
		}

		if (s[0] == '[') {
			size_t slen = strlen(s);
			char *sec_name;

			if (slen < 2 || s[slen - 1] != ']') {
				emit_warn(warn_cb, warn_data, line_num,
				          "malformed section header",
				          &had_warning);
				sec = SEC_UNKNOWN;
				continue;
			}
			s[slen - 1] = '\0';
			sec_name = trim_inplace(s + 1);
			if (streq_nocase(sec_name, "general")) {
				sec = SEC_GENERAL;
			} else if (streq_nocase(sec_name, "trackpad")) {
				sec = SEC_TRACKPAD;
			} else if (streq_nocase(sec_name, "physics")) {
				sec = SEC_PHYSICS;
			} else if (streq_nocase(sec_name, "decor")) {
				sec = SEC_DECOR;
			} else if (streq_nocase(sec_name, "spatial")) {
				sec = SEC_SPATIAL;
			} else if (streq_nocase(sec_name, "bindings")) {
				sec = SEC_BINDINGS;
			} else {
				emit_warn(warn_cb, warn_data, line_num,
				          "unknown config section",
				          &had_warning);
				sec = SEC_UNKNOWN;
			}
			continue;
		}

		{
			char *eq = strchr(s, '=');
			char *k;
			char *v;

			if (eq == NULL) {
				emit_warn(warn_cb, warn_data, line_num,
				          "expected key = value", &had_warning);
				continue;
			}
			*eq = '\0';
			k = trim_inplace(s);
			v = trim_inplace(eq + 1);
			if (k[0] == '\0') {
				emit_warn(warn_cb, warn_data, line_num,
				          "empty config key", &had_warning);
				continue;
			}
			apply_kv(&tmp, sec, k, v, line_num, warn_cb, warn_data,
			         &had_warning);
		}
	}

	*cfg = tmp;
	return !had_warning;
}

bool
syro_config_load_file(struct syro_config *cfg, const char *path,
                      syro_config_warn_fn warn_cb, void *warn_data)
{
	FILE *fp;
	long fsize;
	size_t nread;
	char *buf;

	if (cfg == NULL || path == NULL || path[0] == '\0') {
		return false;
	}

	fp = fopen(path, "rb");
	if (fp == NULL) {
		return false;
	}

	if (fseek(fp, 0, SEEK_END) != 0) {
		fclose(fp);
		return false;
	}
	fsize = ftell(fp);
	if (fsize < 0 || (unsigned long)fsize > SYRO_CONFIG_MAX_FILE_BYTES) {
		fclose(fp);
		return false;
	}
	if (fseek(fp, 0, SEEK_SET) != 0) {
		fclose(fp);
		return false;
	}

	buf = malloc((size_t)fsize + 1u);
	if (buf == NULL) {
		fclose(fp);
		return false;
	}

	nread = fread(buf, 1, (size_t)fsize, fp);
	fclose(fp);
	if (nread != (size_t)fsize) {
		free(buf);
		return false;
	}
	buf[nread] = '\0';

	(void)syro_config_parse_str(cfg, buf, warn_cb, warn_data);
	free(buf);
	return true;
}

bool
syro_config_default_path(const char *xdg_config_home, const char *home,
                         char *out_buf, size_t out_size)
{
	int n;

	if (out_buf == NULL || out_size == 0) {
		return false;
	}

	if (xdg_config_home != NULL && xdg_config_home[0] != '\0') {
		n = snprintf(out_buf, out_size, "%s/syro/syro.conf",
		             xdg_config_home);
	} else if (home != NULL && home[0] != '\0') {
		n = snprintf(out_buf, out_size, "%s/.config/syro/syro.conf",
		             home);
	} else {
		return false;
	}

	return n > 0 && (size_t)n < out_size;
}
