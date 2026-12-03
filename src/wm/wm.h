#ifndef SYRO_WM_H
#define SYRO_WM_H

#include <stdbool.h>
#include <stdint.h>
#include <swc.h>
#include <wayland-server.h>

#include "core/canvas.h"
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
#define SYRO_KEY_RESIZE_STEP    40
#define SYRO_SCROLL_LATCH_MS    150u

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
	struct syro_window_model model;
	struct syro_scroll_latch scroll_latch;
	enum syro_drag_mode drag_mode;
	struct syro_win *drag_win;
	bool left_btn_forwarded;
	bool shutting_down;
	struct wl_event_source *sigint_src;
	struct wl_event_source *sigterm_src;
	struct wl_event_source *sigchld_src;
};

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

/** Configure laptop-friendly libinput defaults on newly discovered devices. */
void syro_input_configure_device(struct libinput_device *device);

/** Register all keyboard, pointer button, and scroll axis bindings. */
bool syro_input_register_bindings(struct syro_wm *wm);

#endif
