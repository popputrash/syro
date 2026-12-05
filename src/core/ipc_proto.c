#include "core/ipc_proto.h"

#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void
set_err(char *err_buf, size_t err_size, const char *msg)
{
	if (err_buf != NULL && err_size > 0) {
		snprintf(err_buf, err_size, "%s", msg);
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

static bool
parse_double_tok(const char *tok, double *out)
{
	char *end = NULL;
	double v;

	if (tok == NULL || tok[0] == '\0') {
		return false;
	}
	errno = 0;
	v = strtod(tok, &end);
	if (errno != 0 || end == tok || *end != '\0' || !isfinite(v)) {
		return false;
	}
	*out = v;
	return true;
}

static bool
parse_slot_tok(const char *tok, unsigned int *out_slot)
{
	char *end = NULL;
	unsigned long v;

	if (tok == NULL || tok[0] == '\0' || tok[0] == '-') {
		return false;
	}
	errno = 0;
	v = strtoul(tok, &end, 10);
	if (errno != 0 || end == tok || *end != '\0' || v < 1 || v > 9) {
		return false;
	}
	*out_slot = (unsigned int)v;
	return true;
}

static size_t
split_tokens(char *buf, char **toks, size_t max_toks)
{
	size_t count = 0;
	char *p = buf;

	while (*p != '\0' && count < max_toks) {
		while (*p != '\0' && isspace((unsigned char)*p)) {
			p++;
		}
		if (*p == '\0') {
			break;
		}
		toks[count++] = p;
		while (*p != '\0' && !isspace((unsigned char)*p)) {
			p++;
		}
		if (*p != '\0') {
			*p++ = '\0';
		}
	}
	return count;
}

bool
syro_ipc_parse_command(const char *line, struct syro_ipc_cmd *out_cmd,
                       char *err_buf, size_t err_size)
{
	char buf[256];
	char *toks[6];
	size_t ntok;
	const char *p;
	size_t len;

	if (line == NULL || out_cmd == NULL) {
		set_err(err_buf, err_size, "invalid arguments");
		return false;
	}

	memset(out_cmd, 0, sizeof(*out_cmd));
	out_cmd->type = SYRO_IPC_CMD_INVALID;

	p = line;
	while (*p != '\0' && isspace((unsigned char)*p)) {
		p++;
	}
	len = strlen(p);
	while (len > 0 && isspace((unsigned char)p[len - 1])) {
		len--;
	}
	if (len == 0) {
		set_err(err_buf, err_size, "empty command");
		return false;
	}
	if (len >= sizeof(buf)) {
		set_err(err_buf, err_size, "command too long");
		return false;
	}

	/* Special case `spawn <cmd...>` to preserve arguments and spaces. */
	if (len > 5 && tolower((unsigned char)p[0]) == 's' &&
	    tolower((unsigned char)p[1]) == 'p' &&
	    tolower((unsigned char)p[2]) == 'a' &&
	    tolower((unsigned char)p[3]) == 'w' &&
	    tolower((unsigned char)p[4]) == 'n' &&
	    isspace((unsigned char)p[5])) {
		const char *arg = p + 5;
		size_t alen;

		while (*arg != '\0' && isspace((unsigned char)*arg)) {
			arg++;
		}
		alen = (size_t)((p + len) - arg);
		if (alen == 0 || alen >= sizeof(out_cmd->spawn_cmd)) {
			set_err(err_buf, err_size, "invalid spawn command");
			return false;
		}
		out_cmd->type = SYRO_IPC_CMD_SPAWN;
		memcpy(out_cmd->spawn_cmd, arg, alen);
		out_cmd->spawn_cmd[alen] = '\0';
		return true;
	}

	memcpy(buf, p, len);
	buf[len] = '\0';
	ntok = split_tokens(buf, toks, 6);
	if (ntok == 0) {
		set_err(err_buf, err_size, "empty command");
		return false;
	}

	if (streq_nocase(toks[0], "pan")) {
		if (ntok != 3 || !parse_double_tok(toks[1], &out_cmd->x) ||
		    !parse_double_tok(toks[2], &out_cmd->y)) {
			set_err(err_buf, err_size, "usage: pan <dx> <dy>");
			return false;
		}
		out_cmd->type = SYRO_IPC_CMD_PAN;
		return true;
	}

	if (streq_nocase(toks[0], "goto")) {
		if (ntok != 3 || !parse_double_tok(toks[1], &out_cmd->x) ||
		    !parse_double_tok(toks[2], &out_cmd->y)) {
			set_err(err_buf, err_size, "usage: goto <wx> <wy>");
			return false;
		}
		out_cmd->type = SYRO_IPC_CMD_GOTO;
		return true;
	}

	if (streq_nocase(toks[0], "origin")) {
		if (ntok != 1) {
			set_err(err_buf, err_size, "usage: origin");
			return false;
		}
		out_cmd->type = SYRO_IPC_CMD_ORIGIN;
		return true;
	}

	if (streq_nocase(toks[0], "zoom")) {
		if (ntok != 2) {
			set_err(err_buf, err_size,
			        "usage: zoom <level|in|out|reset>");
			return false;
		}
		if (streq_nocase(toks[1], "in")) {
			out_cmd->type = SYRO_IPC_CMD_ZOOM_IN;
			return true;
		}
		if (streq_nocase(toks[1], "out")) {
			out_cmd->type = SYRO_IPC_CMD_ZOOM_OUT;
			return true;
		}
		if (streq_nocase(toks[1], "reset")) {
			out_cmd->type = SYRO_IPC_CMD_ZOOM_RESET;
			return true;
		}
		if (parse_double_tok(toks[1], &out_cmd->zoom) &&
		    out_cmd->zoom >= 0.1 && out_cmd->zoom <= 10.0) {
			out_cmd->type = SYRO_IPC_CMD_ZOOM_SET;
			return true;
		}
		set_err(err_buf, err_size,
		        "invalid zoom target (expected 0.1..10.0|in|out|reset)");
		return false;
	}

	if (streq_nocase(toks[0], "overview")) {
		if (ntok == 1 || (ntok == 2 && streq_nocase(toks[1], "toggle"))) {
			out_cmd->type = SYRO_IPC_CMD_OVERVIEW;
			out_cmd->overview_op = SYRO_IPC_OVERVIEW_TOGGLE;
			return true;
		}
		if (ntok == 2 && streq_nocase(toks[1], "on")) {
			out_cmd->type = SYRO_IPC_CMD_OVERVIEW;
			out_cmd->overview_op = SYRO_IPC_OVERVIEW_ON;
			return true;
		}
		if (ntok == 2 && streq_nocase(toks[1], "off")) {
			out_cmd->type = SYRO_IPC_CMD_OVERVIEW;
			out_cmd->overview_op = SYRO_IPC_OVERVIEW_OFF;
			return true;
		}
		set_err(err_buf, err_size, "usage: overview [on|off|toggle]");
		return false;
	}

	if (streq_nocase(toks[0], "focus")) {
		if (ntok != 2) {
			set_err(err_buf, err_size,
			        "usage: focus <left|right|up|down|next|prev>");
			return false;
		}
		if (streq_nocase(toks[1], "left")) {
			out_cmd->type = SYRO_IPC_CMD_FOCUS_DIR;
			out_cmd->dir = SYRO_DIR_LEFT;
			return true;
		}
		if (streq_nocase(toks[1], "right")) {
			out_cmd->type = SYRO_IPC_CMD_FOCUS_DIR;
			out_cmd->dir = SYRO_DIR_RIGHT;
			return true;
		}
		if (streq_nocase(toks[1], "up")) {
			out_cmd->type = SYRO_IPC_CMD_FOCUS_DIR;
			out_cmd->dir = SYRO_DIR_UP;
			return true;
		}
		if (streq_nocase(toks[1], "down")) {
			out_cmd->type = SYRO_IPC_CMD_FOCUS_DIR;
			out_cmd->dir = SYRO_DIR_DOWN;
			return true;
		}
		if (streq_nocase(toks[1], "next")) {
			out_cmd->type = SYRO_IPC_CMD_FOCUS_CYCLE;
			out_cmd->cycle_forward = true;
			return true;
		}
		if (streq_nocase(toks[1], "prev")) {
			out_cmd->type = SYRO_IPC_CMD_FOCUS_CYCLE;
			out_cmd->cycle_forward = false;
			return true;
		}
		set_err(err_buf, err_size,
		        "usage: focus <left|right|up|down|next|prev>");
		return false;
	}

	if (streq_nocase(toks[0], "bookmark")) {
		if (ntok != 3 || !parse_slot_tok(toks[2], &out_cmd->bookmark_slot)) {
			set_err(err_buf, err_size,
			        "usage: bookmark <save|goto|clear> <1..9>");
			return false;
		}
		if (streq_nocase(toks[1], "save")) {
			out_cmd->type = SYRO_IPC_CMD_BOOKMARK_SAVE;
			return true;
		}
		if (streq_nocase(toks[1], "goto")) {
			out_cmd->type = SYRO_IPC_CMD_BOOKMARK_GOTO;
			return true;
		}
		if (streq_nocase(toks[1], "clear")) {
			out_cmd->type = SYRO_IPC_CMD_BOOKMARK_CLEAR;
			return true;
		}
		set_err(err_buf, err_size,
		        "usage: bookmark <save|goto|clear> <1..9>");
		return false;
	}

	if (streq_nocase(toks[0], "window")) {
		if (ntok != 2) {
			set_err(err_buf, err_size,
			        "usage: window <center|left|right|top|bottom|maximize|fullscreen|close>");
			return false;
		}
		if (streq_nocase(toks[1], "center")) {
			out_cmd->type = SYRO_IPC_CMD_WINDOW_ARRANGE;
			out_cmd->arrange_action = SYRO_ARRANGE_CENTER;
			return true;
		}
		if (streq_nocase(toks[1], "left")) {
			out_cmd->type = SYRO_IPC_CMD_WINDOW_ARRANGE;
			out_cmd->arrange_action = SYRO_ARRANGE_LEFT_HALF;
			return true;
		}
		if (streq_nocase(toks[1], "right")) {
			out_cmd->type = SYRO_IPC_CMD_WINDOW_ARRANGE;
			out_cmd->arrange_action = SYRO_ARRANGE_RIGHT_HALF;
			return true;
		}
		if (streq_nocase(toks[1], "top")) {
			out_cmd->type = SYRO_IPC_CMD_WINDOW_ARRANGE;
			out_cmd->arrange_action = SYRO_ARRANGE_TOP_HALF;
			return true;
		}
		if (streq_nocase(toks[1], "bottom")) {
			out_cmd->type = SYRO_IPC_CMD_WINDOW_ARRANGE;
			out_cmd->arrange_action = SYRO_ARRANGE_BOTTOM_HALF;
			return true;
		}
		if (streq_nocase(toks[1], "maximize")) {
			out_cmd->type = SYRO_IPC_CMD_WINDOW_ARRANGE;
			out_cmd->arrange_action = SYRO_ARRANGE_MAXIMIZE;
			return true;
		}
		if (streq_nocase(toks[1], "fullscreen")) {
			out_cmd->type = SYRO_IPC_CMD_WINDOW_FULLSCREEN;
			return true;
		}
		if (streq_nocase(toks[1], "close")) {
			out_cmd->type = SYRO_IPC_CMD_WINDOW_CLOSE;
			return true;
		}
		set_err(err_buf, err_size,
		        "usage: window <center|left|right|top|bottom|maximize|fullscreen|close>");
		return false;
	}

	if (streq_nocase(toks[0], "query")) {
		if (ntok != 2) {
			set_err(err_buf, err_size,
			        "usage: query <camera|windows|bookmarks>");
			return false;
		}
		if (streq_nocase(toks[1], "camera")) {
			out_cmd->type = SYRO_IPC_CMD_QUERY_CAMERA;
			return true;
		}
		if (streq_nocase(toks[1], "windows")) {
			out_cmd->type = SYRO_IPC_CMD_QUERY_WINDOWS;
			return true;
		}
		if (streq_nocase(toks[1], "bookmarks")) {
			out_cmd->type = SYRO_IPC_CMD_QUERY_BOOKMARKS;
			return true;
		}
		set_err(err_buf, err_size,
		        "usage: query <camera|windows|bookmarks>");
		return false;
	}

	if (streq_nocase(toks[0], "subscribe")) {
		if (ntok == 2 && streq_nocase(toks[1], "camera")) {
			out_cmd->type = SYRO_IPC_CMD_SUBSCRIBE_CAMERA;
			return true;
		}
		set_err(err_buf, err_size, "usage: subscribe camera");
		return false;
	}

	if (streq_nocase(toks[0], "reload")) {
		if (ntok != 1) {
			set_err(err_buf, err_size, "usage: reload");
			return false;
		}
		out_cmd->type = SYRO_IPC_CMD_RELOAD;
		return true;
	}

	if (streq_nocase(toks[0], "quit")) {
		if (ntok != 1) {
			set_err(err_buf, err_size, "usage: quit");
			return false;
		}
		out_cmd->type = SYRO_IPC_CMD_QUIT;
		return true;
	}

	set_err(err_buf, err_size, "unknown command");
	return false;
}

int
syro_ipc_format_ok(char *buf, size_t size, const char *payload)
{
	if (buf == NULL || size == 0) {
		return -1;
	}
	if (payload != NULL && payload[0] != '\0') {
		return snprintf(buf, size, "ok %s\n", payload);
	}
	return snprintf(buf, size, "ok\n");
}

int
syro_ipc_format_err(char *buf, size_t size, const char *reason)
{
	if (buf == NULL || size == 0) {
		return -1;
	}
	if (reason != NULL && reason[0] != '\0') {
		return snprintf(buf, size, "err %s\n", reason);
	}
	return snprintf(buf, size, "err unknown\n");
}

int
syro_ipc_format_camera_event(char *buf, size_t size, double cam_x,
                             double cam_y, double zoom, uint32_t view_w,
                             uint32_t view_h, bool overview_active)
{
	if (buf == NULL || size == 0) {
		return -1;
	}
	return snprintf(buf, size,
	                "camera x=%.2f y=%.2f zoom=%.4f view=%ux%u overview=%d\n",
	                cam_x, cam_y, zoom, view_w, view_h,
	                overview_active ? 1 : 0);
}

bool
syro_ipc_parse_camera_event(const char *line, double *out_cam_x,
                            double *out_cam_y, double *out_zoom,
                            uint32_t *out_view_w, uint32_t *out_view_h,
                            bool *out_overview)
{
	double x = 0.0;
	double y = 0.0;
	double z = 1.0;
	unsigned int vw = 0;
	unsigned int vh = 0;
	int ov = 0;
	const char *p;

	if (line == NULL) {
		return false;
	}

	p = line;
	while (*p != '\0' && isspace((unsigned char)*p)) {
		p++;
	}
	if (strncmp(p, "camera ", 7) == 0) {
		p += 7;
	} else if (strncmp(p, "ok ", 3) == 0) {
		p += 3;
	} else {
		return false;
	}

	if (sscanf(p, "x=%lf y=%lf zoom=%lf view=%ux%u overview=%d", &x, &y, &z,
	           &vw, &vh, &ov) != 6) {
		return false;
	}
	if (!isfinite(x) || !isfinite(y) || !isfinite(z) || z <= 0.0 ||
	    vw == 0 || vh == 0) {
		return false;
	}

	if (out_cam_x != NULL) {
		*out_cam_x = x;
	}
	if (out_cam_y != NULL) {
		*out_cam_y = y;
	}
	if (out_zoom != NULL) {
		*out_zoom = z;
	}
	if (out_view_w != NULL) {
		*out_view_w = (uint32_t)vw;
	}
	if (out_view_h != NULL) {
		*out_view_h = (uint32_t)vh;
	}
	if (out_overview != NULL) {
		*out_overview = (ov != 0);
	}
	return true;
}

bool
syro_ipc_socket_path(const char *xdg_runtime_dir, const char *wayland_display,
                     char *out_buf, size_t out_size)
{
	const char *dir;
	int n;

	if (out_buf == NULL || out_size == 0 || wayland_display == NULL ||
	    wayland_display[0] == '\0') {
		return false;
	}
	if (strchr(wayland_display, '/') != NULL ||
	    strstr(wayland_display, "..") != NULL) {
		return false;
	}

	dir = (xdg_runtime_dir != NULL && xdg_runtime_dir[0] != '\0')
	          ? xdg_runtime_dir
	          : "/tmp";
	n = snprintf(out_buf, out_size, "%s/syro-%s.sock", dir,
	             wayland_display);
	return n > 0 && (size_t)n < out_size;
}
