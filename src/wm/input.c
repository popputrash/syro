#include "wm/wm.h"

#include <libinput.h>
#include <linux/input-event-codes.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <xkbcommon/xkbcommon-keysyms.h>

static void
spawn_terminal(void)
{
	pid_t pid = fork();

	if (pid < 0) {
		perror("syro: fork");
		return;
	}

	if (pid == 0) {
		static const char *const fallbacks[] = {
			"kitty", "ghostty", "foot", "xterm", "alacritty",
		};
		sigset_t empty;
		const char *term = getenv("TERMINAL");

		/* Unblock signals blocked by wl_event_loop_add_signal signalfd. */
		sigemptyset(&empty);
		sigprocmask(SIG_SETMASK, &empty, NULL);
		signal(SIGINT, SIG_DFL);
		signal(SIGTERM, SIG_DFL);
		signal(SIGCHLD, SIG_DFL);
		signal(SIGPIPE, SIG_DFL);
		setsid();

		if (term != NULL && term[0] != '\0') {
			char *const argv[] = {(char *)term, NULL};
			execvp(term, argv);
		}

		for (size_t i = 0; i < sizeof(fallbacks) / sizeof(fallbacks[0]);
		     i++) {
			char *const argv[] = {(char *)fallbacks[i], NULL};
			execvp(fallbacks[i], argv);
		}

		_exit(127);
	}
}

static bool
get_cursor_px(int32_t *out_x, int32_t *out_y)
{
	int32_t fx = 0;
	int32_t fy = 0;

	if (!swc_cursor_position(&fx, &fy)) {
		return false;
	}
	*out_x = wl_fixed_to_int(fx);
	*out_y = wl_fixed_to_int(fy);
	return true;
}

static struct syro_win *
pick_window_at(struct syro_wm *wm, int32_t px, int32_t py,
               struct syro_hit_result *out_hit)
{
	struct swc_window *swc_win;
	struct syro_hit_result hit;
	struct syro_win *swc_resolved = NULL;
	int32_t ux = px;
	int32_t uy = py;

	syro_view_sync_all_sizes(wm);
	syro_canvas_cursor_to_compositor(&wm->canvas, px, py, &ux, &uy);
	swc_win = swc_window_at(ux, uy);
	hit = syro_wm_model_hit_test(&wm->model, &wm->canvas, ux, uy);

	if (swc_win != NULL) {
		swc_resolved = syro_view_find_by_swc(wm, swc_win);
	}

	/*
	 * swc_window_at() only tests content geometry, not outward swc_decor
	 * borders/titlebars. When a front window's titlebar or border overlaps
	 * a lower window's content, trust the Z-ordered model hit.
	 */
	if (hit.node != NULL &&
	    (hit.part == SYRO_HIT_TITLEBAR ||
	     (hit.part == SYRO_HIT_BORDER &&
	      hit.node->wm_handle != swc_resolved))) {
		if (out_hit != NULL) {
			*out_hit = hit;
		}
		return hit.node->wm_handle;
	}

	if (swc_resolved != NULL) {
		if (out_hit != NULL) {
			out_hit->node = swc_resolved->node;
			out_hit->part = SYRO_HIT_CONTENT;
		}
		return swc_resolved;
	}

	if (out_hit != NULL) {
		*out_hit = hit;
	}
	return (hit.node != NULL) ? hit.node->wm_handle : NULL;
}

static void
finish_any_active_drag(struct syro_wm *wm)
{
	if (wm->drag_mode == SYRO_DRAG_MOVE) {
		syro_view_end_move(wm);
	} else if (wm->drag_mode == SYRO_DRAG_RESIZE) {
		syro_view_end_resize(wm);
	}
}

static void
pan_and_sync(struct syro_wm *wm, double dx, double dy)
{
	syro_canvas_pan(&wm->canvas, dx, dy);
	syro_view_sync_all(wm);
}

static void
pan_canvas_axis(struct syro_wm *wm, uint32_t axis, int32_t value120)
{
	double delta;

	wm->client_scroll_axes = 0;
	if (value120 == 0) {
		syro_anim_on_scroll_stop(wm);
		return;
	}

	delta = syro_axis_value120_to_pan(value120, SYRO_PAN_SCROLL_SCALE);
	if (axis == WL_POINTER_AXIS_HORIZONTAL_SCROLL) {
		syro_anim_on_scroll(wm, delta, 0.0);
		pan_and_sync(wm, delta, 0.0);
	} else if (axis == WL_POINTER_AXIS_VERTICAL_SCROLL) {
		syro_anim_on_scroll(wm, 0.0, delta);
		pan_and_sync(wm, 0.0, delta);
	}
}

static void
handle_spawn_terminal(void *data, uint32_t time, uint32_t value, uint32_t state)
{
	(void)data;
	(void)time;
	(void)value;

	if (state == WL_KEYBOARD_KEY_STATE_PRESSED) {
		spawn_terminal();
	}
}

static void
handle_close_focused(void *data, uint32_t time, uint32_t value, uint32_t state)
{
	struct syro_wm *wm = data;

	(void)time;
	(void)value;

	if (state == WL_KEYBOARD_KEY_STATE_PRESSED &&
	    wm->model.focused != NULL) {
		struct syro_win *win = wm->model.focused->wm_handle;
		if (win != NULL && win->swc != NULL) {
			swc_window_close(win->swc);
		}
	}
}

static void
handle_quit(void *data, uint32_t time, uint32_t value, uint32_t state)
{
	struct syro_wm *wm = data;

	(void)time;
	(void)value;

	if (state == WL_KEYBOARD_KEY_STATE_PRESSED) {
		wl_display_terminate(wm->display);
	}
}

static void
handle_origin(void *data, uint32_t time, uint32_t value, uint32_t state)
{
	struct syro_wm *wm = data;
	double tx = 0.0;
	double ty = 0.0;
	double tz = 1.0;

	(void)time;
	(void)value;

	if (state == WL_KEYBOARD_KEY_STATE_PRESSED &&
	    syro_bookmarks_get(&wm->bookmarks, 0, &tx, &ty, &tz)) {
		if (wm->overview.active) {
			syro_overview_accept(&wm->overview);
			syro_input_set_overview_escape(wm, false);
		}
		syro_anim_jump_camera(wm, tx, ty, tz);
	}
}

static void
handle_bookmark_goto(void *data, uint32_t time, uint32_t value, uint32_t state)
{
	struct syro_wm *wm = data;
	double tx = 0.0;
	double ty = 0.0;
	double tz = 1.0;

	(void)time;

	if (state != WL_KEYBOARD_KEY_STATE_PRESSED || value < XKB_KEY_1 ||
	    value > XKB_KEY_9) {
		return;
	}
	if (syro_bookmarks_get(&wm->bookmarks, (unsigned int)(value - XKB_KEY_0),
	                       &tx, &ty, &tz)) {
		if (wm->overview.active) {
			syro_overview_accept(&wm->overview);
			syro_input_set_overview_escape(wm, false);
		}
		syro_anim_jump_camera(wm, tx, ty, tz);
	}
}

static void
handle_overview_toggle(void *data, uint32_t time, uint32_t value,
                       uint32_t state)
{
	(void)time;
	(void)value;

	if (state == WL_KEYBOARD_KEY_STATE_PRESSED) {
		syro_view_toggle_overview(data);
	}
}

static void
handle_overview_escape(void *data, uint32_t time, uint32_t value,
                       uint32_t state)
{
	struct syro_wm *wm = data;

	(void)time;
	(void)value;

	if (state == WL_KEYBOARD_KEY_STATE_PRESSED) {
		(void)syro_view_cancel_overview(wm);
	} else if (state == WL_KEYBOARD_KEY_STATE_RELEASED &&
	           !wm->overview.active && wm->escape_binding_active) {
		syro_input_set_overview_escape(wm, false);
	}
}

static void
handle_zoom_in(void *data, uint32_t time, uint32_t value, uint32_t state)
{
	(void)time;
	(void)value;

	if (state == WL_KEYBOARD_KEY_STATE_PRESSED) {
		syro_view_zoom_step(data, SYRO_ZOOM_STEP_FACTOR);
	}
}

static void
handle_zoom_out(void *data, uint32_t time, uint32_t value, uint32_t state)
{
	(void)time;
	(void)value;

	if (state == WL_KEYBOARD_KEY_STATE_PRESSED) {
		syro_view_zoom_step(data, 1.0 / SYRO_ZOOM_STEP_FACTOR);
	}
}

static void
handle_zoom_reset(void *data, uint32_t time, uint32_t value, uint32_t state)
{
	(void)time;
	(void)value;

	if (state == WL_KEYBOARD_KEY_STATE_PRESSED) {
		syro_view_zoom_reset(data);
	}
}

static void
handle_bookmark_save(void *data, uint32_t time, uint32_t value, uint32_t state)
{
	struct syro_wm *wm = data;

	(void)time;

	if (state != WL_KEYBOARD_KEY_STATE_PRESSED || value < XKB_KEY_1 ||
	    value > XKB_KEY_9) {
		return;
	}
	(void)syro_bookmarks_save(&wm->bookmarks,
	                          (unsigned int)(value - XKB_KEY_0),
	                          wm->canvas.cam_x, wm->canvas.cam_y,
	                          wm->canvas.zoom);
}

static void
handle_focus_left(void *data, uint32_t time, uint32_t value, uint32_t state)
{
	(void)time;
	(void)value;

	if (state == WL_KEYBOARD_KEY_STATE_PRESSED) {
		syro_view_focus_direction(data, SYRO_DIR_LEFT);
	}
}

static void
handle_focus_right(void *data, uint32_t time, uint32_t value, uint32_t state)
{
	(void)time;
	(void)value;

	if (state == WL_KEYBOARD_KEY_STATE_PRESSED) {
		syro_view_focus_direction(data, SYRO_DIR_RIGHT);
	}
}

static void
handle_focus_up(void *data, uint32_t time, uint32_t value, uint32_t state)
{
	(void)time;
	(void)value;

	if (state == WL_KEYBOARD_KEY_STATE_PRESSED) {
		syro_view_focus_direction(data, SYRO_DIR_UP);
	}
}

static void
handle_focus_down(void *data, uint32_t time, uint32_t value, uint32_t state)
{
	(void)time;
	(void)value;

	if (state == WL_KEYBOARD_KEY_STATE_PRESSED) {
		syro_view_focus_direction(data, SYRO_DIR_DOWN);
	}
}

static void
handle_arrange_center(void *data, uint32_t time, uint32_t value, uint32_t state)
{
	(void)time;
	(void)value;

	if (state == WL_KEYBOARD_KEY_STATE_PRESSED) {
		syro_view_arrange_focused(data, SYRO_ARRANGE_CENTER);
	}
}

static void
handle_arrange_maximize(void *data, uint32_t time, uint32_t value,
                        uint32_t state)
{
	(void)time;
	(void)value;

	if (state == WL_KEYBOARD_KEY_STATE_PRESSED) {
		syro_view_arrange_focused(data, SYRO_ARRANGE_MAXIMIZE);
	}
}

static void
handle_arrange_left(void *data, uint32_t time, uint32_t value, uint32_t state)
{
	(void)time;
	(void)value;

	if (state == WL_KEYBOARD_KEY_STATE_PRESSED) {
		syro_view_arrange_focused(data, SYRO_ARRANGE_LEFT_HALF);
	}
}

static void
handle_arrange_right(void *data, uint32_t time, uint32_t value, uint32_t state)
{
	(void)time;
	(void)value;

	if (state == WL_KEYBOARD_KEY_STATE_PRESSED) {
		syro_view_arrange_focused(data, SYRO_ARRANGE_RIGHT_HALF);
	}
}

static void
handle_arrange_top(void *data, uint32_t time, uint32_t value, uint32_t state)
{
	(void)time;
	(void)value;

	if (state == WL_KEYBOARD_KEY_STATE_PRESSED) {
		syro_view_arrange_focused(data, SYRO_ARRANGE_TOP_HALF);
	}
}

static void
handle_arrange_bottom(void *data, uint32_t time, uint32_t value, uint32_t state)
{
	(void)time;
	(void)value;

	if (state == WL_KEYBOARD_KEY_STATE_PRESSED) {
		syro_view_arrange_focused(data, SYRO_ARRANGE_BOTTOM_HALF);
	}
}

static void
handle_toggle_fullscreen(void *data, uint32_t time, uint32_t value,
                         uint32_t state)
{
	(void)time;
	(void)value;

	if (state == WL_KEYBOARD_KEY_STATE_PRESSED) {
		syro_view_toggle_fullscreen(data);
	}
}

static void
handle_move_left(void *data, uint32_t time, uint32_t value, uint32_t state)
{
	(void)time;
	(void)value;

	if (state == WL_KEYBOARD_KEY_STATE_PRESSED) {
		syro_view_move_focused_by(data, -SYRO_MOVE_KEY_STEP, 0.0);
	}
}

static void
handle_move_right(void *data, uint32_t time, uint32_t value, uint32_t state)
{
	(void)time;
	(void)value;

	if (state == WL_KEYBOARD_KEY_STATE_PRESSED) {
		syro_view_move_focused_by(data, SYRO_MOVE_KEY_STEP, 0.0);
	}
}

static void
handle_move_up(void *data, uint32_t time, uint32_t value, uint32_t state)
{
	(void)time;
	(void)value;

	if (state == WL_KEYBOARD_KEY_STATE_PRESSED) {
		syro_view_move_focused_by(data, 0.0, -SYRO_MOVE_KEY_STEP);
	}
}

static void
handle_move_down(void *data, uint32_t time, uint32_t value, uint32_t state)
{
	(void)time;
	(void)value;

	if (state == WL_KEYBOARD_KEY_STATE_PRESSED) {
		syro_view_move_focused_by(data, 0.0, SYRO_MOVE_KEY_STEP);
	}
}

static void
handle_cycle_next(void *data, uint32_t time, uint32_t value, uint32_t state)
{
	(void)time;
	(void)value;

	if (state == WL_KEYBOARD_KEY_STATE_PRESSED) {
		syro_view_cycle_focus(data, true);
	}
}

static void
handle_cycle_prev(void *data, uint32_t time, uint32_t value, uint32_t state)
{
	(void)time;
	(void)value;

	if (state == WL_KEYBOARD_KEY_STATE_PRESSED) {
		syro_view_cycle_focus(data, false);
	}
}

static void
handle_pan_left(void *data, uint32_t time, uint32_t value, uint32_t state)
{
	(void)time;
	(void)value;

	if (state == WL_KEYBOARD_KEY_STATE_PRESSED) {
		syro_anim_cancel(data);
		pan_and_sync(data, -SYRO_PAN_KEY_STEP, 0.0);
	}
}

static void
handle_pan_right(void *data, uint32_t time, uint32_t value, uint32_t state)
{
	(void)time;
	(void)value;

	if (state == WL_KEYBOARD_KEY_STATE_PRESSED) {
		syro_anim_cancel(data);
		pan_and_sync(data, SYRO_PAN_KEY_STEP, 0.0);
	}
}

static void
handle_pan_up(void *data, uint32_t time, uint32_t value, uint32_t state)
{
	(void)time;
	(void)value;

	if (state == WL_KEYBOARD_KEY_STATE_PRESSED) {
		syro_anim_cancel(data);
		pan_and_sync(data, 0.0, -SYRO_PAN_KEY_STEP);
	}
}

static void
handle_pan_down(void *data, uint32_t time, uint32_t value, uint32_t state)
{
	(void)time;
	(void)value;

	if (state == WL_KEYBOARD_KEY_STATE_PRESSED) {
		syro_anim_cancel(data);
		pan_and_sync(data, 0.0, SYRO_PAN_KEY_STEP);
	}
}

static void
handle_resize_narrow(void *data, uint32_t time, uint32_t value, uint32_t state)
{
	(void)time;
	(void)value;

	if (state == WL_KEYBOARD_KEY_STATE_PRESSED) {
		syro_view_resize_focused_by(data, -SYRO_KEY_RESIZE_STEP, 0);
	}
}

static void
handle_resize_widen(void *data, uint32_t time, uint32_t value, uint32_t state)
{
	(void)time;
	(void)value;

	if (state == WL_KEYBOARD_KEY_STATE_PRESSED) {
		syro_view_resize_focused_by(data, SYRO_KEY_RESIZE_STEP, 0);
	}
}

static void
handle_resize_shorten(void *data, uint32_t time, uint32_t value, uint32_t state)
{
	(void)time;
	(void)value;

	if (state == WL_KEYBOARD_KEY_STATE_PRESSED) {
		syro_view_resize_focused_by(data, 0, -SYRO_KEY_RESIZE_STEP);
	}
}

static void
handle_resize_tall(void *data, uint32_t time, uint32_t value, uint32_t state)
{
	(void)time;
	(void)value;

	if (state == WL_KEYBOARD_KEY_STATE_PRESSED) {
		syro_view_resize_focused_by(data, 0, SYRO_KEY_RESIZE_STEP);
	}
}

static void
handle_btn_left_unmodified(void *data, uint32_t time, uint32_t button,
                           uint32_t state)
{
	struct syro_wm *wm = data;
	int32_t px = 0;
	int32_t py = 0;
	struct syro_hit_result hit = {NULL, SYRO_HIT_NONE};
	struct syro_win *win;

	if (state == WL_POINTER_BUTTON_STATE_RELEASED) {
		if (wm->drag_mode != SYRO_DRAG_NONE) {
			finish_any_active_drag(wm);
		} else if (wm->left_btn_forwarded) {
			swc_pointer_send_button(time, button, state);
			wm->left_btn_forwarded = false;
		}
		return;
	}

	if (state != WL_POINTER_BUTTON_STATE_PRESSED) {
		return;
	}

	if (wm->drag_mode != SYRO_DRAG_NONE) {
		finish_any_active_drag(wm);
	}

	if (!get_cursor_px(&px, &py)) {
		wm->left_btn_forwarded = false;
		return;
	}

	win = pick_window_at(wm, px, py, &hit);
	if (wm->overview.active) {
		wm->left_btn_forwarded = false;
		if (win != NULL) {
			syro_view_select_from_overview(wm, win);
		}
		return;
	}
	if (win != NULL) {
		syro_anim_cancel(wm);
	}
	if (win != NULL && hit.part == SYRO_HIT_TITLEBAR) {
		syro_view_focus_and_raise(wm, win);
		syro_view_begin_move(wm, win);
		wm->left_btn_forwarded = false;
	} else if (win != NULL && hit.part == SYRO_HIT_BORDER) {
		syro_view_focus_and_raise(wm, win);
		wm->left_btn_forwarded = false;
	} else if (win != NULL) {
		syro_view_focus_and_raise(wm, win);
		swc_pointer_send_button(time, button, state);
		wm->left_btn_forwarded = true;
	} else {
		wm->left_btn_forwarded = false;
	}
}

static void
handle_btn_left_move(void *data, uint32_t time, uint32_t button, uint32_t state)
{
	struct syro_wm *wm = data;
	int32_t px = 0;
	int32_t py = 0;
	struct syro_win *win;

	if (state == WL_POINTER_BUTTON_STATE_RELEASED) {
		if (wm->drag_mode != SYRO_DRAG_NONE) {
			finish_any_active_drag(wm);
		} else if (wm->left_btn_forwarded) {
			swc_pointer_send_button(time, button, state);
			wm->left_btn_forwarded = false;
		}
		return;
	}

	if (state != WL_POINTER_BUTTON_STATE_PRESSED || !get_cursor_px(&px, &py)) {
		return;
	}

	win = pick_window_at(wm, px, py, NULL);
	if (win != NULL) {
		syro_view_focus_and_raise(wm, win);
		syro_view_begin_move(wm, win);
	}
}

static void
handle_btn_resize(void *data, uint32_t time, uint32_t button, uint32_t state)
{
	struct syro_wm *wm = data;
	int32_t px = 0;
	int32_t py = 0;
	struct syro_win *win;

	if (state == WL_POINTER_BUTTON_STATE_RELEASED) {
		if (wm->drag_mode != SYRO_DRAG_NONE) {
			finish_any_active_drag(wm);
		} else if (button == BTN_LEFT && wm->left_btn_forwarded) {
			swc_pointer_send_button(time, button, state);
			wm->left_btn_forwarded = false;
		}
		return;
	}

	if (state != WL_POINTER_BUTTON_STATE_PRESSED || !get_cursor_px(&px, &py)) {
		return;
	}

	win = pick_window_at(wm, px, py, NULL);
	if (win != NULL) {
		syro_view_focus_and_raise(wm, win);
		syro_view_begin_resize(wm, win);
	}
}

static void
handle_mod_axis(void *data, uint32_t time, uint32_t axis, int32_t value120)
{
	(void)time;

	pan_canvas_axis(data, axis, value120);
}

static void
handle_unmodified_axis(void *data, uint32_t time, uint32_t axis,
                       int32_t value120)
{
	struct syro_wm *wm = data;
	int32_t px = 0;
	int32_t py = 0;
	bool over_window = false;
	bool latch_pan;
	uint8_t axis_bit = (axis < 8) ? (uint8_t)(1u << axis) : 0;

	if (get_cursor_px(&px, &py)) {
		int32_t ux = px;
		int32_t uy = py;

		syro_view_sync_all_sizes(wm);
		syro_canvas_cursor_to_compositor(&wm->canvas, px, py, &ux, &uy);
		over_window = (swc_window_at(ux, uy) != NULL) ||
		              (syro_wm_model_hit_test(&wm->model, &wm->canvas,
		                                      ux, uy)
		                       .part != SYRO_HIT_NONE);
	}

	latch_pan = syro_scroll_latch_should_pan(&wm->scroll_latch, over_window,
	                                         time, value120);

	if (value120 == 0) {
		if (latch_pan || wm->anim_awaiting_release) {
			wm->client_scroll_axes &= (uint8_t)~axis_bit;
			syro_anim_on_scroll_stop(wm);
		} else if ((wm->client_scroll_axes & axis_bit) != 0) {
			wm->client_scroll_axes &= (uint8_t)~axis_bit;
			swc_pointer_send_axis(time, axis, 0);
		}
		return;
	}

	if (latch_pan) {
		pan_canvas_axis(wm, axis, value120);
	} else {
		syro_anim_cancel(wm);
		wm->client_scroll_axes |= axis_bit;
		swc_pointer_send_axis(time, axis, value120);
	}
}

void
syro_input_configure_device(struct libinput_device *device)
{
	if (!libinput_device_has_capability(device, LIBINPUT_DEVICE_CAP_POINTER)) {
		return;
	}

	if (libinput_device_config_tap_get_finger_count(device) > 0) {
		libinput_device_config_tap_set_enabled(
			device, LIBINPUT_CONFIG_TAP_ENABLED);
	}

	if ((libinput_device_config_scroll_get_methods(device) &
	     LIBINPUT_CONFIG_SCROLL_2FG) != 0) {
		libinput_device_config_scroll_set_method(
			device, LIBINPUT_CONFIG_SCROLL_2FG);
	}

	if (libinput_device_config_scroll_has_natural_scroll(device)) {
		libinput_device_config_scroll_set_natural_scroll_enabled(
			device, 1);
	}

	if (libinput_device_config_dwt_is_available(device)) {
		libinput_device_config_dwt_set_enabled(
			device, LIBINPUT_CONFIG_DWT_ENABLED);
	}
}

bool
syro_input_register_bindings(struct syro_wm *wm)
{
	struct syro_binding_spec {
		enum swc_binding_type type;
		uint32_t modifiers;
		uint32_t value;
		swc_binding_handler handler;
		const char *label;
	};
	struct syro_axis_spec {
		uint32_t modifiers;
		uint32_t axis;
		swc_axis_binding_handler handler;
		const char *label;
	};
	static const struct syro_binding_spec bindings[] = {
		{SWC_BINDING_KEY, SWC_MOD_LOGO, XKB_KEY_Return,
		 handle_spawn_terminal, "Logo+Return"},
		{SWC_BINDING_KEY, SWC_MOD_LOGO, XKB_KEY_q,
		 handle_close_focused, "Logo+q"},
		{SWC_BINDING_KEY, SWC_MOD_LOGO | SWC_MOD_SHIFT, XKB_KEY_e,
		 handle_quit, "Logo+Shift+e"},
		{SWC_BINDING_KEY, SWC_MOD_LOGO, XKB_KEY_0, handle_origin,
		 "Logo+0"},
		{SWC_BINDING_KEY, SWC_MOD_LOGO, XKB_KEY_1, handle_bookmark_goto,
		 "Logo+1"},
		{SWC_BINDING_KEY, SWC_MOD_LOGO, XKB_KEY_2, handle_bookmark_goto,
		 "Logo+2"},
		{SWC_BINDING_KEY, SWC_MOD_LOGO, XKB_KEY_3, handle_bookmark_goto,
		 "Logo+3"},
		{SWC_BINDING_KEY, SWC_MOD_LOGO, XKB_KEY_4, handle_bookmark_goto,
		 "Logo+4"},
		{SWC_BINDING_KEY, SWC_MOD_LOGO, XKB_KEY_5, handle_bookmark_goto,
		 "Logo+5"},
		{SWC_BINDING_KEY, SWC_MOD_LOGO, XKB_KEY_6, handle_bookmark_goto,
		 "Logo+6"},
		{SWC_BINDING_KEY, SWC_MOD_LOGO, XKB_KEY_7, handle_bookmark_goto,
		 "Logo+7"},
		{SWC_BINDING_KEY, SWC_MOD_LOGO, XKB_KEY_8, handle_bookmark_goto,
		 "Logo+8"},
		{SWC_BINDING_KEY, SWC_MOD_LOGO, XKB_KEY_9, handle_bookmark_goto,
		 "Logo+9"},
		{SWC_BINDING_KEY, SWC_MOD_LOGO | SWC_MOD_SHIFT, XKB_KEY_1,
		 handle_bookmark_save, "Logo+Shift+1"},
		{SWC_BINDING_KEY, SWC_MOD_LOGO | SWC_MOD_SHIFT, XKB_KEY_2,
		 handle_bookmark_save, "Logo+Shift+2"},
		{SWC_BINDING_KEY, SWC_MOD_LOGO | SWC_MOD_SHIFT, XKB_KEY_3,
		 handle_bookmark_save, "Logo+Shift+3"},
		{SWC_BINDING_KEY, SWC_MOD_LOGO | SWC_MOD_SHIFT, XKB_KEY_4,
		 handle_bookmark_save, "Logo+Shift+4"},
		{SWC_BINDING_KEY, SWC_MOD_LOGO | SWC_MOD_SHIFT, XKB_KEY_5,
		 handle_bookmark_save, "Logo+Shift+5"},
		{SWC_BINDING_KEY, SWC_MOD_LOGO | SWC_MOD_SHIFT, XKB_KEY_6,
		 handle_bookmark_save, "Logo+Shift+6"},
		{SWC_BINDING_KEY, SWC_MOD_LOGO | SWC_MOD_SHIFT, XKB_KEY_7,
		 handle_bookmark_save, "Logo+Shift+7"},
		{SWC_BINDING_KEY, SWC_MOD_LOGO | SWC_MOD_SHIFT, XKB_KEY_8,
		 handle_bookmark_save, "Logo+Shift+8"},
		{SWC_BINDING_KEY, SWC_MOD_LOGO | SWC_MOD_SHIFT, XKB_KEY_9,
		 handle_bookmark_save, "Logo+Shift+9"},
		{SWC_BINDING_KEY, SWC_MOD_LOGO, XKB_KEY_Tab, handle_cycle_next,
		 "Logo+Tab"},
		{SWC_BINDING_KEY, SWC_MOD_LOGO | SWC_MOD_SHIFT, XKB_KEY_Tab,
		 handle_cycle_prev, "Logo+Shift+Tab"},
		{SWC_BINDING_KEY, SWC_MOD_LOGO, XKB_KEY_Left,
		 handle_focus_left, "Logo+Left"},
		{SWC_BINDING_KEY, SWC_MOD_LOGO, XKB_KEY_h, handle_focus_left,
		 "Logo+h"},
		{SWC_BINDING_KEY, SWC_MOD_LOGO, XKB_KEY_Right,
		 handle_focus_right, "Logo+Right"},
		{SWC_BINDING_KEY, SWC_MOD_LOGO, XKB_KEY_l, handle_focus_right,
		 "Logo+l"},
		{SWC_BINDING_KEY, SWC_MOD_LOGO, XKB_KEY_Up, handle_focus_up,
		 "Logo+Up"},
		{SWC_BINDING_KEY, SWC_MOD_LOGO, XKB_KEY_k, handle_focus_up,
		 "Logo+k"},
		{SWC_BINDING_KEY, SWC_MOD_LOGO, XKB_KEY_Down,
		 handle_focus_down, "Logo+Down"},
		{SWC_BINDING_KEY, SWC_MOD_LOGO, XKB_KEY_j, handle_focus_down,
		 "Logo+j"},
		{SWC_BINDING_KEY, SWC_MOD_LOGO, XKB_KEY_c,
		 handle_arrange_center, "Logo+c"},
		{SWC_BINDING_KEY, SWC_MOD_LOGO, XKB_KEY_m,
		 handle_arrange_maximize, "Logo+m"},
		{SWC_BINDING_KEY, SWC_MOD_LOGO, XKB_KEY_f,
		 handle_toggle_fullscreen, "Logo+f"},
		{SWC_BINDING_KEY, SWC_MOD_LOGO, XKB_KEY_space,
		 handle_overview_toggle, "Logo+Space"},
		{SWC_BINDING_KEY, SWC_MOD_LOGO, XKB_KEY_o,
		 handle_overview_toggle, "Logo+o"},
		{SWC_BINDING_KEY, SWC_MOD_LOGO, XKB_KEY_equal, handle_zoom_in,
		 "Logo+="},
		{SWC_BINDING_KEY, SWC_MOD_LOGO, XKB_KEY_plus, handle_zoom_in,
		 "Logo++"},
		{SWC_BINDING_KEY, SWC_MOD_LOGO, XKB_KEY_minus, handle_zoom_out,
		 "Logo+-"},
		{SWC_BINDING_KEY, SWC_MOD_LOGO, XKB_KEY_BackSpace,
		 handle_zoom_reset, "Logo+BackSpace"},
		{SWC_BINDING_KEY, SWC_MOD_LOGO | SWC_MOD_SHIFT, XKB_KEY_Left,
		 handle_arrange_left, "Logo+Shift+Left"},
		{SWC_BINDING_KEY, SWC_MOD_LOGO | SWC_MOD_SHIFT, XKB_KEY_h,
		 handle_arrange_left, "Logo+Shift+h"},
		{SWC_BINDING_KEY, SWC_MOD_LOGO | SWC_MOD_SHIFT, XKB_KEY_Right,
		 handle_arrange_right, "Logo+Shift+Right"},
		{SWC_BINDING_KEY, SWC_MOD_LOGO | SWC_MOD_SHIFT, XKB_KEY_l,
		 handle_arrange_right, "Logo+Shift+l"},
		{SWC_BINDING_KEY, SWC_MOD_LOGO | SWC_MOD_SHIFT, XKB_KEY_Up,
		 handle_arrange_top, "Logo+Shift+Up"},
		{SWC_BINDING_KEY, SWC_MOD_LOGO | SWC_MOD_SHIFT, XKB_KEY_k,
		 handle_arrange_top, "Logo+Shift+k"},
		{SWC_BINDING_KEY, SWC_MOD_LOGO | SWC_MOD_SHIFT, XKB_KEY_Down,
		 handle_arrange_bottom, "Logo+Shift+Down"},
		{SWC_BINDING_KEY, SWC_MOD_LOGO | SWC_MOD_SHIFT, XKB_KEY_j,
		 handle_arrange_bottom, "Logo+Shift+j"},
		{SWC_BINDING_KEY, SWC_MOD_LOGO | SWC_MOD_CTRL, XKB_KEY_Left,
		 handle_pan_left, "Logo+Ctrl+Left"},
		{SWC_BINDING_KEY, SWC_MOD_LOGO | SWC_MOD_CTRL, XKB_KEY_h,
		 handle_pan_left, "Logo+Ctrl+h"},
		{SWC_BINDING_KEY, SWC_MOD_LOGO | SWC_MOD_CTRL, XKB_KEY_Right,
		 handle_pan_right, "Logo+Ctrl+Right"},
		{SWC_BINDING_KEY, SWC_MOD_LOGO | SWC_MOD_CTRL, XKB_KEY_l,
		 handle_pan_right, "Logo+Ctrl+l"},
		{SWC_BINDING_KEY, SWC_MOD_LOGO | SWC_MOD_CTRL, XKB_KEY_Up,
		 handle_pan_up, "Logo+Ctrl+Up"},
		{SWC_BINDING_KEY, SWC_MOD_LOGO | SWC_MOD_CTRL, XKB_KEY_k,
		 handle_pan_up, "Logo+Ctrl+k"},
		{SWC_BINDING_KEY, SWC_MOD_LOGO | SWC_MOD_CTRL, XKB_KEY_Down,
		 handle_pan_down, "Logo+Ctrl+Down"},
		{SWC_BINDING_KEY, SWC_MOD_LOGO | SWC_MOD_CTRL, XKB_KEY_j,
		 handle_pan_down, "Logo+Ctrl+j"},
		{SWC_BINDING_KEY, SWC_MOD_LOGO | SWC_MOD_ALT, XKB_KEY_Left,
		 handle_resize_narrow, "Logo+Alt+Left"},
		{SWC_BINDING_KEY, SWC_MOD_LOGO | SWC_MOD_ALT, XKB_KEY_h,
		 handle_resize_narrow, "Logo+Alt+h"},
		{SWC_BINDING_KEY, SWC_MOD_LOGO | SWC_MOD_ALT, XKB_KEY_Right,
		 handle_resize_widen, "Logo+Alt+Right"},
		{SWC_BINDING_KEY, SWC_MOD_LOGO | SWC_MOD_ALT, XKB_KEY_l,
		 handle_resize_widen, "Logo+Alt+l"},
		{SWC_BINDING_KEY, SWC_MOD_LOGO | SWC_MOD_ALT, XKB_KEY_Up,
		 handle_resize_shorten, "Logo+Alt+Up"},
		{SWC_BINDING_KEY, SWC_MOD_LOGO | SWC_MOD_ALT, XKB_KEY_k,
		 handle_resize_shorten, "Logo+Alt+k"},
		{SWC_BINDING_KEY, SWC_MOD_LOGO | SWC_MOD_ALT, XKB_KEY_Down,
		 handle_resize_tall, "Logo+Alt+Down"},
		{SWC_BINDING_KEY, SWC_MOD_LOGO | SWC_MOD_ALT, XKB_KEY_j,
		 handle_resize_tall, "Logo+Alt+j"},
		{SWC_BINDING_KEY,
		 SWC_MOD_LOGO | SWC_MOD_ALT | SWC_MOD_SHIFT, XKB_KEY_Left,
		 handle_move_left, "Logo+Alt+Shift+Left"},
		{SWC_BINDING_KEY,
		 SWC_MOD_LOGO | SWC_MOD_ALT | SWC_MOD_SHIFT, XKB_KEY_h,
		 handle_move_left, "Logo+Alt+Shift+h"},
		{SWC_BINDING_KEY,
		 SWC_MOD_LOGO | SWC_MOD_ALT | SWC_MOD_SHIFT, XKB_KEY_Right,
		 handle_move_right, "Logo+Alt+Shift+Right"},
		{SWC_BINDING_KEY,
		 SWC_MOD_LOGO | SWC_MOD_ALT | SWC_MOD_SHIFT, XKB_KEY_l,
		 handle_move_right, "Logo+Alt+Shift+l"},
		{SWC_BINDING_KEY,
		 SWC_MOD_LOGO | SWC_MOD_ALT | SWC_MOD_SHIFT, XKB_KEY_Up,
		 handle_move_up, "Logo+Alt+Shift+Up"},
		{SWC_BINDING_KEY,
		 SWC_MOD_LOGO | SWC_MOD_ALT | SWC_MOD_SHIFT, XKB_KEY_k,
		 handle_move_up, "Logo+Alt+Shift+k"},
		{SWC_BINDING_KEY,
		 SWC_MOD_LOGO | SWC_MOD_ALT | SWC_MOD_SHIFT, XKB_KEY_Down,
		 handle_move_down, "Logo+Alt+Shift+Down"},
		{SWC_BINDING_KEY,
		 SWC_MOD_LOGO | SWC_MOD_ALT | SWC_MOD_SHIFT, XKB_KEY_j,
		 handle_move_down, "Logo+Alt+Shift+j"},
		{SWC_BINDING_BUTTON, 0, BTN_LEFT, handle_btn_left_unmodified,
		 "Left-click"},
		{SWC_BINDING_BUTTON, SWC_MOD_LOGO, BTN_LEFT,
		 handle_btn_left_move, "Logo+Left-click"},
		{SWC_BINDING_BUTTON, SWC_MOD_LOGO | SWC_MOD_SHIFT, BTN_LEFT,
		 handle_btn_resize, "Logo+Shift+Left-click"},
		{SWC_BINDING_BUTTON, SWC_MOD_LOGO, BTN_RIGHT, handle_btn_resize,
		 "Logo+Right-click"},
	};
	static const struct syro_axis_spec axes[] = {
		{SWC_MOD_LOGO, WL_POINTER_AXIS_VERTICAL_SCROLL,
		 handle_mod_axis, "Logo+VerticalScroll"},
		{SWC_MOD_LOGO, WL_POINTER_AXIS_HORIZONTAL_SCROLL,
		 handle_mod_axis, "Logo+HorizontalScroll"},
		{0, WL_POINTER_AXIS_VERTICAL_SCROLL, handle_unmodified_axis,
		 "VerticalScroll"},
		{0, WL_POINTER_AXIS_HORIZONTAL_SCROLL, handle_unmodified_axis,
		 "HorizontalScroll"},
	};

	if (wm == NULL) {
		return false;
	}

	wm->client_scroll_axes = 0;

	for (size_t i = 0; i < sizeof(bindings) / sizeof(bindings[0]); i++) {
		if (swc_add_binding(bindings[i].type, bindings[i].modifiers,
		                    bindings[i].value, bindings[i].handler,
		                    wm) < 0) {
			fprintf(stderr, "syro: failed to bind %s\n",
			        bindings[i].label);
			return false;
		}
	}

	for (size_t i = 0; i < sizeof(axes) / sizeof(axes[0]); i++) {
		if (swc_add_axis_binding(axes[i].modifiers, axes[i].axis,
		                         axes[i].handler, wm) < 0) {
			fprintf(stderr, "syro: failed to bind %s\n",
			        axes[i].label);
			return false;
		}
	}

	return true;
}

void
syro_input_set_overview_escape(struct syro_wm *wm, bool enable)
{
	if (wm == NULL) {
		return;
	}

	if (enable && !wm->escape_binding_active) {
		if (swc_add_binding(SWC_BINDING_KEY, 0, XKB_KEY_Escape,
		                    handle_overview_escape, wm) == 0) {
			wm->escape_binding_active = true;
		}
	} else if (!enable && wm->escape_binding_active) {
		swc_remove_binding(SWC_BINDING_KEY, 0, XKB_KEY_Escape);
		wm->escape_binding_active = false;
	}
}
