#ifndef SYRO_WM_H
#define SYRO_WM_H

#include <stdbool.h>
#include <stdint.h>
#include <swc.h>
#include <wayland-server.h>

#include "core/canvas.h"
#include "core/physics.h"
#include "core/spatial.h"
#include "core/window_model.h"

struct libinput_device;

#define SYRO_DECOR_BORDER       2u
#define SYRO_DECOR_TITLEBAR     24u
#define SYRO_DECOR_ACTIVE_BG    0xff4a6fa5u
#define SYRO_DECOR_INACTIVE_BG  0xff2b303bu
#define SYRO_DECOR_ACTIVE_FG    0xffffffffu
#define SYRO_DECOR_INACTIVE_FG  0xffa7b0beu
#define SYRO_DECOR_FONT         "Cozette,sans-serif:pixelsize=14:style=Bold"

#define SYRO_CASCADE_STEP       36u
#define SYRO_PAN_SCROLL_SCALE   1.5
#define SYRO_PAN_KEY_STEP       120.0
#define SYRO_MOVE_KEY_STEP      60.0
#define SYRO_KEY_RESIZE_STEP    40
#define SYRO_SNAP_THRESHOLD     16.0
#define SYRO_SCROLL_LATCH_MS    150u
#define SYRO_ANIM_FRAME_MS       8
#define SYRO_ZOOM_FRAME_MS       16
#define SYRO_SCROLL_RELEASE_MS   90
#define SYRO_ZOOM_MIN            0.15
#define SYRO_ZOOM_MAX            2.5
#define SYRO_ZOOM_STEP_FACTOR    1.25
#define SYRO_OVERVIEW_MARGIN     64.0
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

/** Central compositor state for the Wayland/neuswc platform layer. */
struct syro_wm {
	struct wl_display *display;
	struct wl_event_loop *event_loop;
	struct wl_list screens;
	struct syro_screen *primary_screen;
	struct syro_canvas canvas;
	struct syro_physics physics;
	struct syro_window_model model;
	struct syro_bookmarks bookmarks;
	struct syro_overview_state overview;
	struct syro_scroll_latch scroll_latch;
	bool escape_binding_active;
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
	struct wl_event_source *sigint_src;
	struct wl_event_source *sigterm_src;
	struct wl_event_source *sigchld_src;
};

/** Initialize view subsystem timers (disarmed on-demand drag timer). */
bool syro_view_init(struct syro_wm *wm);

/** Destroy view subsystem timers prior to compositor teardown. */
void syro_view_finalize(struct syro_wm *wm);

/** Return the default outward decoration extents used for new windows. */
struct syro_decor_extents syro_view_default_decor_extents(void);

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
void syro_input_configure_device(struct libinput_device *device);

/** Register all keyboard, pointer button, and scroll axis bindings. */
bool syro_input_register_bindings(struct syro_wm *wm);

/** Dynamically enable/disable temporary unmodified Escape binding for overview. */
void syro_input_set_overview_escape(struct syro_wm *wm, bool enable);

#endif
