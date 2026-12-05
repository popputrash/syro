#ifndef SYRO_IPC_PROTO_H
#define SYRO_IPC_PROTO_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "core/spatial.h"

#define SYRO_IPC_SPAWN_MAX 160

/** Command types supported by the line-based IPC protocol and [bindings]. */
enum syro_ipc_cmd_type {
	SYRO_IPC_CMD_INVALID = 0,
	SYRO_IPC_CMD_PAN,
	SYRO_IPC_CMD_GOTO,
	SYRO_IPC_CMD_ORIGIN,
	SYRO_IPC_CMD_ZOOM_SET,
	SYRO_IPC_CMD_ZOOM_IN,
	SYRO_IPC_CMD_ZOOM_OUT,
	SYRO_IPC_CMD_ZOOM_RESET,
	SYRO_IPC_CMD_OVERVIEW,
	SYRO_IPC_CMD_FOCUS_DIR,
	SYRO_IPC_CMD_FOCUS_CYCLE,
	SYRO_IPC_CMD_BOOKMARK_SAVE,
	SYRO_IPC_CMD_BOOKMARK_GOTO,
	SYRO_IPC_CMD_BOOKMARK_CLEAR,
	SYRO_IPC_CMD_WINDOW_ARRANGE,
	SYRO_IPC_CMD_WINDOW_FULLSCREEN,
	SYRO_IPC_CMD_WINDOW_CLOSE,
	SYRO_IPC_CMD_QUERY_CAMERA,
	SYRO_IPC_CMD_QUERY_WINDOWS,
	SYRO_IPC_CMD_QUERY_BOOKMARKS,
	SYRO_IPC_CMD_SUBSCRIBE_CAMERA,
	SYRO_IPC_CMD_SPAWN,
	SYRO_IPC_CMD_RELOAD,
	SYRO_IPC_CMD_QUIT,
};

/** Overview mode sub-action for `overview [on|off|toggle]`. */
enum syro_ipc_overview_op {
	SYRO_IPC_OVERVIEW_TOGGLE = 0,
	SYRO_IPC_OVERVIEW_ON,
	SYRO_IPC_OVERVIEW_OFF,
};

/** Parsed, validated IPC command structure. */
struct syro_ipc_cmd {
	enum syro_ipc_cmd_type type;
	double x;
	double y;
	double zoom;
	enum syro_ipc_overview_op overview_op;
	enum syro_direction dir;
	bool cycle_forward;
	unsigned int bookmark_slot;
	enum syro_arrange_action arrange_action;
	char spawn_cmd[SYRO_IPC_SPAWN_MAX];
};

/**
 * Parse a single UTF-8 IPC command line into out_cmd.
 * Returns true on success; on failure writes a short reason into err_buf
 * (if non-NULL) and returns false.
 */
bool syro_ipc_parse_command(const char *line, struct syro_ipc_cmd *out_cmd,
                            char *err_buf, size_t err_size);

/** Format an `ok` or `ok <payload>\n` response into buf. */
int syro_ipc_format_ok(char *buf, size_t size, const char *payload);

/** Format an `err <reason>\n` response into buf. */
int syro_ipc_format_err(char *buf, size_t size, const char *reason);

/** Format a camera state event line `camera x=... y=... zoom=... view=WxH overview=0|1\n`. */
int syro_ipc_format_camera_event(char *buf, size_t size, double cam_x,
                                 double cam_y, double zoom, uint32_t view_w,
                                 uint32_t view_h, bool overview_active);

/** Parse a `camera ...` event or `ok x=...` camera query line. */
bool syro_ipc_parse_camera_event(const char *line, double *out_cam_x,
                                 double *out_cam_y, double *out_zoom,
                                 uint32_t *out_view_w, uint32_t *out_view_h,
                                 bool *out_overview);

/**
 * Compute default Unix socket path `$XDG_RUNTIME_DIR/syro-<WAYLAND_DISPLAY>.sock`
 * (falling back to `/tmp` if xdg_runtime_dir is NULL/empty). Rejects invalid
 * wayland_display containing path separators or empty strings.
 */
bool syro_ipc_socket_path(const char *xdg_runtime_dir,
                          const char *wayland_display, char *out_buf,
                          size_t out_size);

#endif
