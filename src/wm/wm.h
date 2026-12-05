#ifndef SYRO_WM_H
#define SYRO_WM_H

#include <stdbool.h>
#include <stdint.h>
#include <swc.h>
#include <wayland-server.h>

#include "core/canvas.h"
#include "core/config.h"
#include "core/ipc_proto.h"
#include "core/physics.h"
#include "core/spatial.h"
#include "core/window_model.h"
#include "wm/visual.h"

struct libinput_device;
struct syro_ipc_client;

#define SYRO_MAX_REG_BINDINGS    160
#define SYRO_IPC_MAX_CLIENTS     16
#define SYRO_PATH_MAX            512

#define SYRO_PAN_KEY_STEP        120.0
#define SYRO_MOVE_KEY_STEP       60.0
#define SYRO_KEY_RESIZE_STEP     40
#define SYRO_ZOOM_FRAME_MS       16
#define SYRO_SCROLL_RELEASE_MS   90
#define SYRO_ZOOM_MAX            2.5
#define SYRO_ZOOM_STEP_FACTOR    1.25
#define SYRO_OVERVIEW_EMPTY_ZOOM 0.5

/** Active pointer-driven window manipulation mode. */
enum syro_drag_mode {
	SYRO_DRAG_NONE = 0,
	SYRO_DRAG_MOVE,
	SYRO_DRAG_RESIZE,
};

/** Tracked compositor output wrapper. */
struct syro_screen {
	struct swc_screen *swc;
	struct wl_list link;
};

/** Platform window wrapper linking an swc_window to its core model node. */
struct syro_win {
	struct syro_wm *wm;
	struct swc_window *swc;
	struct syro_win_node *node;
	bool title_text_enabled;
};

/** Tracked binding entry so reload can cleanly remove/re-add all bindings. */
struct syro_reg_binding {
	enum swc_binding_type type;
	uint32_t modifiers;
	uint32_t value;
};

/** Context passed to swc_add_binding for user-defined [bindings] entries. */
struct syro_custom_bind_ctx {
	struct syro_wm *wm;
	struct syro_ipc_cmd cmd;
};

/** Central compositor state for the Wayland/neuswc platform layer. */
struct syro_wm {
	struct wl_display *display;
	struct wl_event_loop *event_loop;
	struct wl_list screens;
	struct syro_screen *primary_screen;
	struct syro_config cfg;
	char config_path[SYRO_PATH_MAX];
	bool config_path_explicit;
	struct syro_canvas canvas;
	struct syro_physics physics;
	struct syro_window_model model;
	struct syro_bookmarks bookmarks;
	struct syro_overview_state overview;
	struct syro_scroll_latch scroll_latch;
	bool escape_binding_active;
	struct syro_reg_binding reg_bindings[SYRO_MAX_REG_BINDINGS];
	size_t reg_binding_count;
	struct syro_custom_bind_ctx custom_binds[SYRO_CONFIG_MAX_BINDINGS];
	size_t custom_bind_count;
	uint32_t registered_axis_mods;
	enum syro_drag_mode drag_mode;
	struct syro_win *drag_win;
	struct wl_event_source *drag_timer;
	double drag_grab_offset_x;
	double drag_grab_offset_y;
	int32_t drag_last_px;
	int32_t drag_last_py;
	bool left_btn_forwarded;
	uint8_t client_scroll_axes;
	bool shutting_down;
	struct wl_event_source *anim_timer;
	uint64_t anim_last_tick_ms;
	bool anim_awaiting_release;
	int ipc_fd;
	char ipc_path[SYRO_PATH_MAX];
	struct wl_event_source *ipc_src;
	struct syro_ipc_client *ipc_clients[SYRO_IPC_MAX_CLIENTS];
	bool ipc_cam_cached;
	double ipc_last_cam_x;
	double ipc_last_cam_y;
	double ipc_last_zoom;
	uint32_t ipc_last_view_w;
	uint32_t ipc_last_view_h;
	bool ipc_last_overview;
	struct syro_visual visual;
	struct wl_event_source *sigint_src;
	struct wl_event_source *sigterm_src;
	struct wl_event_source *sighup_src;
	struct wl_event_source *sigchld_src;
};

/** Reload runtime configuration from disk and apply live changes. */
bool syro_wm_reload_config(struct syro_wm *wm);

/** Spawn an arbitrary shell command in a detached child process. */
void syro_wm_spawn_command(const char *cmd);

/** Spawn configured terminal (or fallback list if unset). */
void syro_wm_spawn_terminal(const struct syro_wm *wm);

/** Initialize view subsystem timers (disarmed on-demand drag timer). */
bool syro_view_init(struct syro_wm *wm);

/** Destroy view subsystem timers prior to compositor teardown. */
void syro_view_finalize(struct syro_wm *wm);

/** Re-apply runtime config (decor, cascade step) to all managed windows. */
void syro_view_apply_config(struct syro_wm *wm);

/** Return the configured outward decoration extents used for new windows. */
struct syro_decor_extents
syro_view_default_decor_extents(const struct syro_wm *wm);

/** Wrap and show a newly created swc_window, placing and focusing it. */
void syro_view_new(struct syro_wm *wm, struct swc_window *swc_win);

/** Apply active/inactive server-side borders and titlebar to a window. */
void syro_view_apply_decor(struct syro_wm *wm, struct syro_win *win);

/** Focus a window, raise it to the front in model and swc, and update decor. */
void syro_view_focus_and_raise(struct syro_wm *wm, struct syro_win *win);

/** Re-project every window's world coordinates onto screen positions. */
void syro_view_sync_all(struct syro_wm *wm);

/** Refresh cached content sizes of all managed windows from swc geometry. */
void syro_view_sync_all_sizes(struct syro_wm *wm);

/** Begin an interactive pointer move on win, ending any prior active drag. */
void syro_view_begin_move(struct syro_wm *wm, struct syro_win *win);

/** Finish an active move drag and resync world geometry from screen space. */
void syro_view_end_move(struct syro_wm *wm);

/** Begin an interactive pointer resize on win, ending any prior active drag. */
void syro_view_begin_resize(struct syro_wm *wm, struct syro_win *win);

/** Finish an active resize drag and resync world geometry from screen space. */
void syro_view_end_resize(struct syro_wm *wm);

/** Resize the currently focused window by signed pixel deltas (clamped). */
void syro_view_resize_focused_by(struct syro_wm *wm, int32_t dw, int32_t dh);

/** Find the platform wrapper associated with an swc_window handle. */
struct syro_win *syro_view_find_by_swc(struct syro_wm *wm,
                                       const struct swc_window *swc_win);

/** Free all remaining window wrappers and destroy the core window model. */
void syro_view_cleanup_all(struct syro_wm *wm);

/** Cycle focus forward/backward through windows and center if off-screen. */
void syro_view_cycle_focus(struct syro_wm *wm, bool forward);

/** Focus the best 2D spatial neighbor in dir and center if off-screen. */
void syro_view_focus_direction(struct syro_wm *wm, enum syro_direction dir);

/** Quick-arrange the focused window relative to the current viewport. */
void syro_view_arrange_focused(struct syro_wm *wm,
                               enum syro_arrange_action action);

/** Toggle fullscreen mode on the focused window using primary screen. */
void syro_view_toggle_fullscreen(struct syro_wm *wm);

/** Move the focused window by world-space deltas with magnetic snapping. */
void syro_view_move_focused_by(struct syro_wm *wm, double dx, double dy);

/** Toggle zoom-out overview mode fitting all windows in the viewport. */
void syro_view_toggle_overview(struct syro_wm *wm);

/** Cancel overview mode and restore saved camera/zoom/focus snapshot. */
bool syro_view_cancel_overview(struct syro_wm *wm);

/** Exit overview by focusing, centering, and zooming to 1.0 on win. */
void syro_view_select_from_overview(struct syro_wm *wm, struct syro_win *win);

/** Multiply current camera zoom by factor (clamped) with eased transition. */
void syro_view_zoom_step(struct syro_wm *wm, double factor);

/** Ease camera zoom back to 1.0 while keeping current camera center. */
void syro_view_zoom_reset(struct syro_wm *wm);

/** Initialize physics simulation and disarmed on-demand animation timer. */
bool syro_anim_init(struct syro_wm *wm);

/** Apply updated physics configuration values from wm->cfg. */
void syro_anim_apply_config(struct syro_wm *wm);

/** Cancel animations and destroy the on-demand animation timer. */
void syro_anim_finalize(struct syro_wm *wm);

/** Record a scroll pan impulse and arm fallback release detection. */
void syro_anim_on_scroll(struct syro_wm *wm, double dx, double dy);

/** Transition from finger scroll into inertial coasting on axis stop. */
void syro_anim_on_scroll_stop(struct syro_wm *wm);

/** Eased camera jump from current position to (target_x, target_y). */
void syro_anim_jump_to(struct syro_wm *wm, double target_x, double target_y);

/** Eased camera + zoom jump to (target_x, target_y, target_zoom). */
void syro_anim_jump_camera(struct syro_wm *wm, double target_x, double target_y,
                           double target_zoom);

/** Immediately cancel any running inertia or eased camera jump. */
void syro_anim_cancel(struct syro_wm *wm);

/** Configure laptop-friendly libinput defaults on newly discovered devices. */
void syro_input_configure_device(const struct syro_wm *wm,
                                 struct libinput_device *device);

/** Register all keyboard, pointer button, and scroll axis bindings. */
bool syro_input_register_bindings(struct syro_wm *wm);

/** Unregister tracked keyboard and pointer button bindings prior to reload. */
void syro_input_unregister_bindings(struct syro_wm *wm);

/** Dynamically enable/disable temporary unmodified Escape binding for overview. */
void syro_input_set_overview_escape(struct syro_wm *wm, bool enable);

/** Start non-blocking AF_UNIX IPC socket server in wl_event_loop. */
bool syro_ipc_init(struct syro_wm *wm, const char *wayland_display);

/** Close all IPC clients, remove listener source, and unlink socket file. */
void syro_ipc_finalize(struct syro_wm *wm);

/** Execute a parsed IPC command and format its response into reply_buf. */
bool syro_ipc_exec_cmd(struct syro_wm *wm, const struct syro_ipc_cmd *cmd,
                       char *reply_buf, size_t reply_size);

/** Push current camera/zoom/viewport state to subscribed IPC clients. */
void syro_ipc_notify_camera(struct syro_wm *wm);

#endif
