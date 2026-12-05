#include "wm/wm.h"

#include <libinput.h>
#include <linux/input-event-codes.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <xkbcommon/xkbcommon-keysyms.h>
#include <xkbcommon/xkbcommon.h>

static void
reset_child_signals(void)
{
	sigset_t empty;

	/* Unblock signals blocked by wl_event_loop_add_signal signalfd. */
	sigemptyset(&empty);
	sigprocmask(SIG_SETMASK, &empty, NULL);
	signal(SIGINT, SIG_DFL);
	signal(SIGTERM, SIG_DFL);
	signal(SIGHUP, SIG_DFL);
	signal(SIGCHLD, SIG_DFL);
	signal(SIGPIPE, SIG_DFL);
	setsid();
}

void
syro_wm_spawn_command(const char *cmd)
{
	pid_t pid;

	if (cmd == NULL || cmd[0] == '\0') {
		return;
	}

	pid = fork();
	if (pid < 0) {
		perror("syro: fork");
		return;
	}
	if (pid == 0) {
		reset_child_signals();
		execl("/bin/sh", "sh", "-c", cmd, (char *)NULL);
		_exit(127);
	}
}

void
syro_wm_spawn_terminal(const struct syro_wm *wm)
{
	pid_t pid;

	if (wm != NULL && wm->cfg.terminal[0] != '\0') {
		syro_wm_spawn_command(wm->cfg.terminal);
		return;
	}

	pid = fork();
	if (pid < 0) {
		perror("syro: fork");
		return;
	}

	if (pid == 0) {
		static const char *const fallbacks[] = {
			"kitty", "ghostty", "foot", "xterm", "alacritty",
		};
		const char *term = getenv("TERMINAL");

		reset_child_signals();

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

static uint32_t
current_swc_mod(const struct syro_wm *wm)
{
	if (wm == NULL) {
		return SWC_MOD_LOGO;
	}
	switch (wm->cfg.mod_key) {
	case SYRO_MOD_KEY_ALT:
		return SWC_MOD_ALT;
	case SYRO_MOD_KEY_CTRL:
		return SWC_MOD_CTRL;
	case SYRO_MOD_KEY_LOGO:
	default:
		return SWC_MOD_LOGO;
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

	if (axis == WL_POINTER_AXIS_HORIZONTAL_SCROLL) {
		delta = syro_axis_value120_to_pan(value120,
		                                  wm->cfg.scroll_speed_x);
		syro_anim_on_scroll(wm, delta, 0.0);
		pan_and_sync(wm, delta, 0.0);
	} else if (axis == WL_POINTER_AXIS_VERTICAL_SCROLL) {
		delta = syro_axis_value120_to_pan(value120,
		                                  wm->cfg.scroll_speed_y);
		syro_anim_on_scroll(wm, 0.0, delta);
		pan_and_sync(wm, 0.0, delta);
	}
}

static void
handle_spawn_terminal(void *data, uint32_t time, uint32_t value, uint32_t state)
{
	(void)time;
	(void)value;

	if (state == WL_KEYBOARD_KEY_STATE_PRESSED) {
		syro_wm_spawn_terminal(data);
	}
}

static void
handle_reload_config(void *data, uint32_t time, uint32_t value, uint32_t state)
{
	(void)time;
	(void)value;

	if (state == WL_KEYBOARD_KEY_STATE_PRESSED) {
		(void)syro_wm_reload_config(data);
	}
}

static void
handle_custom_binding(void *data, uint32_t time, uint32_t value, uint32_t state)
{
	struct syro_custom_bind_ctx *ctx = data;
	char reply[256];

	(void)time;
	(void)value;

	if (ctx == NULL || ctx->wm == NULL ||
	    state != WL_KEYBOARD_KEY_STATE_PRESSED) {
		return;
	}

	if (syro_ipc_exec_cmd(ctx->wm, &ctx->cmd, reply, sizeof(reply)) &&
	    ctx->cmd.type == SYRO_IPC_CMD_QUIT && ctx->wm->display != NULL) {
		wl_display_terminate(ctx->wm->display);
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
		int32_t ux = px;
		int32_t uy = py;
		enum syro_title_button tbtn;

		syro_canvas_cursor_to_compositor(&wm->canvas, px, py, &ux, &uy);
		tbtn = syro_visual_titlebar_button_at(wm, win, ux, uy);
		if (tbtn == SYRO_TITLE_BTN_CLOSE) {
			if (win->swc != NULL) {
				swc_window_close(win->swc);
			}
		} else if (tbtn == SYRO_TITLE_BTN_CENTER) {
			syro_view_focus_and_raise(wm, win);
			syro_view_arrange_focused(wm, SYRO_ARRANGE_CENTER);
		} else if (tbtn == SYRO_TITLE_BTN_MAXIMIZE) {
			syro_view_focus_and_raise(wm, win);
			syro_view_arrange_focused(wm, SYRO_ARRANGE_MAXIMIZE);
		} else {
			syro_view_focus_and_raise(wm, win);
			syro_view_begin_move(wm, win);
		}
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
handle_mod_axis_for(struct syro_wm *wm, uint32_t bound_mod, uint32_t time,
                    uint32_t axis, int32_t value120)
{
	if (current_swc_mod(wm) == bound_mod) {
		pan_canvas_axis(wm, axis, value120);
	} else {
		swc_pointer_send_axis(time, axis, value120);
	}
}

static void
handle_logo_axis(void *data, uint32_t time, uint32_t axis, int32_t value120)
{
	handle_mod_axis_for(data, SWC_MOD_LOGO, time, axis, value120);
}

static void
handle_alt_axis(void *data, uint32_t time, uint32_t axis, int32_t value120)
{
	handle_mod_axis_for(data, SWC_MOD_ALT, time, axis, value120);
}

static void
handle_ctrl_axis(void *data, uint32_t time, uint32_t axis, int32_t value120)
{
	handle_mod_axis_for(data, SWC_MOD_CTRL, time, axis, value120);
}

static void
handle_unmodified_axis(void *data, uint32_t time, uint32_t axis,
                       int32_t value120)
{
	struct syro_wm *wm = data;
	int32_t px = 0;
	int32_t py = 0;
	bool over_window = false;
	bool latch_pan = false;
	uint8_t axis_bit = (axis < 8) ? (uint8_t)(1u << axis) : 0;

	if (wm->cfg.empty_canvas_pan) {
		if (get_cursor_px(&px, &py)) {
			int32_t ux = px;
			int32_t uy = py;

			syro_view_sync_all_sizes(wm);
			syro_canvas_cursor_to_compositor(&wm->canvas, px, py,
			                                 &ux, &uy);
			over_window =
				(swc_window_at(ux, uy) != NULL) ||
				(syro_wm_model_hit_test(&wm->model, &wm->canvas,
				                        ux, uy)
				         .part != SYRO_HIT_NONE);
		}

		latch_pan = syro_scroll_latch_should_pan(
			&wm->scroll_latch, over_window, time, value120);
	} else {
		wm->scroll_latch.active = false;
	}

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
syro_input_configure_device(const struct syro_wm *wm,
                            struct libinput_device *device)
{
	bool tap = wm != NULL ? wm->cfg.tap_to_click : true;
	bool two_fg = wm != NULL ? wm->cfg.two_finger_scroll : true;
	bool natural = wm != NULL ? wm->cfg.natural_scroll : true;
	bool dwt = wm != NULL ? wm->cfg.disable_while_typing : true;

	if (!libinput_device_has_capability(device, LIBINPUT_DEVICE_CAP_POINTER)) {
		return;
	}

	if (libinput_device_config_tap_get_finger_count(device) > 0) {
		libinput_device_config_tap_set_enabled(
			device, tap ? LIBINPUT_CONFIG_TAP_ENABLED
			            : LIBINPUT_CONFIG_TAP_DISABLED);
	}

	if (two_fg && (libinput_device_config_scroll_get_methods(device) &
	               LIBINPUT_CONFIG_SCROLL_2FG) != 0) {
		libinput_device_config_scroll_set_method(
			device, LIBINPUT_CONFIG_SCROLL_2FG);
	}

	if (libinput_device_config_scroll_has_natural_scroll(device)) {
		libinput_device_config_scroll_set_natural_scroll_enabled(
			device, natural ? 1 : 0);
	}

	if (libinput_device_config_dwt_is_available(device)) {
		libinput_device_config_dwt_set_enabled(
			device, dwt ? LIBINPUT_CONFIG_DWT_ENABLED
			            : LIBINPUT_CONFIG_DWT_DISABLED);
	}
}

static bool
add_tracked_binding(struct syro_wm *wm, enum swc_binding_type type,
                    uint32_t modifiers, uint32_t value,
                    swc_binding_handler handler, void *data, const char *label)
{
	/* Replace any previously registered binding with the same key/mods. */
	for (size_t i = 0; i < wm->reg_binding_count; i++) {
		if (wm->reg_bindings[i].type == type &&
		    wm->reg_bindings[i].modifiers == modifiers &&
		    wm->reg_bindings[i].value == value) {
			swc_remove_binding(type, modifiers, value);
			wm->reg_bindings[i] =
				wm->reg_bindings[wm->reg_binding_count - 1];
			wm->reg_binding_count--;
			break;
		}
	}

	if (wm->reg_binding_count >= SYRO_MAX_REG_BINDINGS) {
		fprintf(stderr, "syro: binding table full (skipping %s)\n",
		        label);
		return false;
	}
	if (swc_add_binding(type, modifiers, value, handler, data) < 0) {
		fprintf(stderr, "syro: failed to bind %s\n", label);
		return false;
	}

	wm->reg_bindings[wm->reg_binding_count++] = (struct syro_reg_binding){
		.type = type,
		.modifiers = modifiers,
		.value = value,
	};
	return true;
}

static uint32_t
resolve_config_mods(const struct syro_wm *wm, uint32_t cfg_mods)
{
	uint32_t out = 0;

	if ((cfg_mods & SYRO_BIND_MOD_MOD) != 0) {
		out |= current_swc_mod(wm);
	}
	if ((cfg_mods & SYRO_BIND_MOD_CTRL) != 0) {
		out |= SWC_MOD_CTRL;
	}
	if ((cfg_mods & SYRO_BIND_MOD_ALT) != 0) {
		out |= SWC_MOD_ALT;
	}
	if ((cfg_mods & SYRO_BIND_MOD_LOGO) != 0) {
		out |= SWC_MOD_LOGO;
	}
	if ((cfg_mods & SYRO_BIND_MOD_SHIFT) != 0) {
		out |= SWC_MOD_SHIFT;
	}
	return out;
}

void
syro_input_unregister_bindings(struct syro_wm *wm)
{
	if (wm == NULL) {
		return;
	}

	for (size_t i = 0; i < wm->reg_binding_count; i++) {
		swc_remove_binding(wm->reg_bindings[i].type,
		                   wm->reg_bindings[i].modifiers,
		                   wm->reg_bindings[i].value);
	}
	wm->reg_binding_count = 0;
	wm->custom_bind_count = 0;
}

static bool
ensure_axis_bindings(struct syro_wm *wm, uint32_t mod)
{
	swc_axis_binding_handler mod_handler = handle_logo_axis;
	const char *mod_label = "Logo";

	if (mod == SWC_MOD_ALT) {
		mod_handler = handle_alt_axis;
		mod_label = "Alt";
	} else if (mod == SWC_MOD_CTRL) {
		mod_handler = handle_ctrl_axis;
		mod_label = "Ctrl";
	}

	if ((wm->registered_axis_mods & mod) == 0) {
		if (swc_add_axis_binding(mod, WL_POINTER_AXIS_VERTICAL_SCROLL,
		                         mod_handler, wm) < 0 ||
		    swc_add_axis_binding(mod, WL_POINTER_AXIS_HORIZONTAL_SCROLL,
		                         mod_handler, wm) < 0) {
			fprintf(stderr, "syro: failed to bind %s+Scroll\n",
			        mod_label);
			return false;
		}
		wm->registered_axis_mods |= mod;
	}

	if ((wm->registered_axis_mods & (1u << 16)) == 0) {
		if (swc_add_axis_binding(0, WL_POINTER_AXIS_VERTICAL_SCROLL,
		                         handle_unmodified_axis, wm) < 0 ||
		    swc_add_axis_binding(0, WL_POINTER_AXIS_HORIZONTAL_SCROLL,
		                         handle_unmodified_axis, wm) < 0) {
			fprintf(stderr, "syro: failed to bind Scroll\n");
			return false;
		}
		wm->registered_axis_mods |= (1u << 16);
	}

	return true;
}

bool
syro_input_register_bindings(struct syro_wm *wm)
{
	uint32_t mod;
	uint32_t pan_mod;
	uint32_t resize_mod;
	uint32_t move_mod;

	struct syro_binding_spec {
		enum swc_binding_type type;
		uint32_t modifiers;
		uint32_t value;
		swc_binding_handler handler;
		const char *label;
	};

	if (wm == NULL) {
		return false;
	}

	mod = current_swc_mod(wm);
	pan_mod = (mod == SWC_MOD_CTRL) ? (mod | SWC_MOD_ALT)
	                                : (mod | SWC_MOD_CTRL);
	resize_mod = (mod == SWC_MOD_ALT) ? (mod | SWC_MOD_CTRL)
	                                  : (mod | SWC_MOD_ALT);
	move_mod = resize_mod | SWC_MOD_SHIFT;

	const struct syro_binding_spec bindings[] = {
		{SWC_BINDING_KEY, mod, XKB_KEY_Return,
		 handle_spawn_terminal, "Mod+Return"},
		{SWC_BINDING_KEY, mod, XKB_KEY_q,
		 handle_close_focused, "Mod+q"},
		{SWC_BINDING_KEY, mod | SWC_MOD_SHIFT, XKB_KEY_e,
		 handle_quit, "Mod+Shift+e"},
		{SWC_BINDING_KEY, mod | SWC_MOD_SHIFT, XKB_KEY_r,
		 handle_reload_config, "Mod+Shift+r"},
		{SWC_BINDING_KEY, mod, XKB_KEY_0, handle_origin, "Mod+0"},
		{SWC_BINDING_KEY, mod, XKB_KEY_1, handle_bookmark_goto, "Mod+1"},
		{SWC_BINDING_KEY, mod, XKB_KEY_2, handle_bookmark_goto, "Mod+2"},
		{SWC_BINDING_KEY, mod, XKB_KEY_3, handle_bookmark_goto, "Mod+3"},
		{SWC_BINDING_KEY, mod, XKB_KEY_4, handle_bookmark_goto, "Mod+4"},
		{SWC_BINDING_KEY, mod, XKB_KEY_5, handle_bookmark_goto, "Mod+5"},
		{SWC_BINDING_KEY, mod, XKB_KEY_6, handle_bookmark_goto, "Mod+6"},
		{SWC_BINDING_KEY, mod, XKB_KEY_7, handle_bookmark_goto, "Mod+7"},
		{SWC_BINDING_KEY, mod, XKB_KEY_8, handle_bookmark_goto, "Mod+8"},
		{SWC_BINDING_KEY, mod, XKB_KEY_9, handle_bookmark_goto, "Mod+9"},
		{SWC_BINDING_KEY, mod | SWC_MOD_SHIFT, XKB_KEY_1,
		 handle_bookmark_save, "Mod+Shift+1"},
		{SWC_BINDING_KEY, mod | SWC_MOD_SHIFT, XKB_KEY_2,
		 handle_bookmark_save, "Mod+Shift+2"},
		{SWC_BINDING_KEY, mod | SWC_MOD_SHIFT, XKB_KEY_3,
		 handle_bookmark_save, "Mod+Shift+3"},
		{SWC_BINDING_KEY, mod | SWC_MOD_SHIFT, XKB_KEY_4,
		 handle_bookmark_save, "Mod+Shift+4"},
		{SWC_BINDING_KEY, mod | SWC_MOD_SHIFT, XKB_KEY_5,
		 handle_bookmark_save, "Mod+Shift+5"},
		{SWC_BINDING_KEY, mod | SWC_MOD_SHIFT, XKB_KEY_6,
		 handle_bookmark_save, "Mod+Shift+6"},
		{SWC_BINDING_KEY, mod | SWC_MOD_SHIFT, XKB_KEY_7,
		 handle_bookmark_save, "Mod+Shift+7"},
		{SWC_BINDING_KEY, mod | SWC_MOD_SHIFT, XKB_KEY_8,
		 handle_bookmark_save, "Mod+Shift+8"},
		{SWC_BINDING_KEY, mod | SWC_MOD_SHIFT, XKB_KEY_9,
		 handle_bookmark_save, "Mod+Shift+9"},
		{SWC_BINDING_KEY, mod, XKB_KEY_Tab, handle_cycle_next,
		 "Mod+Tab"},
		{SWC_BINDING_KEY, mod | SWC_MOD_SHIFT, XKB_KEY_Tab,
		 handle_cycle_prev, "Mod+Shift+Tab"},
		{SWC_BINDING_KEY, mod, XKB_KEY_Left, handle_focus_left,
		 "Mod+Left"},
		{SWC_BINDING_KEY, mod, XKB_KEY_h, handle_focus_left, "Mod+h"},
		{SWC_BINDING_KEY, mod, XKB_KEY_Right, handle_focus_right,
		 "Mod+Right"},
		{SWC_BINDING_KEY, mod, XKB_KEY_l, handle_focus_right, "Mod+l"},
		{SWC_BINDING_KEY, mod, XKB_KEY_Up, handle_focus_up, "Mod+Up"},
		{SWC_BINDING_KEY, mod, XKB_KEY_k, handle_focus_up, "Mod+k"},
		{SWC_BINDING_KEY, mod, XKB_KEY_Down, handle_focus_down,
		 "Mod+Down"},
		{SWC_BINDING_KEY, mod, XKB_KEY_j, handle_focus_down, "Mod+j"},
		{SWC_BINDING_KEY, mod, XKB_KEY_c, handle_arrange_center,
		 "Mod+c"},
		{SWC_BINDING_KEY, mod, XKB_KEY_m, handle_arrange_maximize,
		 "Mod+m"},
		{SWC_BINDING_KEY, mod, XKB_KEY_f, handle_toggle_fullscreen,
		 "Mod+f"},
		{SWC_BINDING_KEY, mod, XKB_KEY_space, handle_overview_toggle,
		 "Mod+Space"},
		{SWC_BINDING_KEY, mod, XKB_KEY_o, handle_overview_toggle,
		 "Mod+o"},
		{SWC_BINDING_KEY, mod, XKB_KEY_equal, handle_zoom_in, "Mod+="},
		{SWC_BINDING_KEY, mod, XKB_KEY_plus, handle_zoom_in, "Mod++"},
		{SWC_BINDING_KEY, mod, XKB_KEY_minus, handle_zoom_out, "Mod+-"},
		{SWC_BINDING_KEY, mod, XKB_KEY_BackSpace, handle_zoom_reset,
		 "Mod+BackSpace"},
		{SWC_BINDING_KEY, mod | SWC_MOD_SHIFT, XKB_KEY_Left,
		 handle_arrange_left, "Mod+Shift+Left"},
		{SWC_BINDING_KEY, mod | SWC_MOD_SHIFT, XKB_KEY_h,
		 handle_arrange_left, "Mod+Shift+h"},
		{SWC_BINDING_KEY, mod | SWC_MOD_SHIFT, XKB_KEY_Right,
		 handle_arrange_right, "Mod+Shift+Right"},
		{SWC_BINDING_KEY, mod | SWC_MOD_SHIFT, XKB_KEY_l,
		 handle_arrange_right, "Mod+Shift+l"},
		{SWC_BINDING_KEY, mod | SWC_MOD_SHIFT, XKB_KEY_Up,
		 handle_arrange_top, "Mod+Shift+Up"},
		{SWC_BINDING_KEY, mod | SWC_MOD_SHIFT, XKB_KEY_k,
		 handle_arrange_top, "Mod+Shift+k"},
		{SWC_BINDING_KEY, mod | SWC_MOD_SHIFT, XKB_KEY_Down,
		 handle_arrange_bottom, "Mod+Shift+Down"},
		{SWC_BINDING_KEY, mod | SWC_MOD_SHIFT, XKB_KEY_j,
		 handle_arrange_bottom, "Mod+Shift+j"},
		{SWC_BINDING_KEY, pan_mod, XKB_KEY_Left, handle_pan_left,
		 "Pan+Left"},
		{SWC_BINDING_KEY, pan_mod, XKB_KEY_h, handle_pan_left, "Pan+h"},
		{SWC_BINDING_KEY, pan_mod, XKB_KEY_Right, handle_pan_right,
		 "Pan+Right"},
		{SWC_BINDING_KEY, pan_mod, XKB_KEY_l, handle_pan_right,
		 "Pan+l"},
		{SWC_BINDING_KEY, pan_mod, XKB_KEY_Up, handle_pan_up, "Pan+Up"},
		{SWC_BINDING_KEY, pan_mod, XKB_KEY_k, handle_pan_up, "Pan+k"},
		{SWC_BINDING_KEY, pan_mod, XKB_KEY_Down, handle_pan_down,
		 "Pan+Down"},
		{SWC_BINDING_KEY, pan_mod, XKB_KEY_j, handle_pan_down, "Pan+j"},
		{SWC_BINDING_KEY, resize_mod, XKB_KEY_Left,
		 handle_resize_narrow, "Resize+Left"},
		{SWC_BINDING_KEY, resize_mod, XKB_KEY_h, handle_resize_narrow,
		 "Resize+h"},
		{SWC_BINDING_KEY, resize_mod, XKB_KEY_Right,
		 handle_resize_widen, "Resize+Right"},
		{SWC_BINDING_KEY, resize_mod, XKB_KEY_l, handle_resize_widen,
		 "Resize+l"},
		{SWC_BINDING_KEY, resize_mod, XKB_KEY_Up, handle_resize_shorten,
		 "Resize+Up"},
		{SWC_BINDING_KEY, resize_mod, XKB_KEY_k, handle_resize_shorten,
		 "Resize+k"},
		{SWC_BINDING_KEY, resize_mod, XKB_KEY_Down, handle_resize_tall,
		 "Resize+Down"},
		{SWC_BINDING_KEY, resize_mod, XKB_KEY_j, handle_resize_tall,
		 "Resize+j"},
		{SWC_BINDING_KEY, move_mod, XKB_KEY_Left, handle_move_left,
		 "Move+Left"},
		{SWC_BINDING_KEY, move_mod, XKB_KEY_h, handle_move_left,
		 "Move+h"},
		{SWC_BINDING_KEY, move_mod, XKB_KEY_Right, handle_move_right,
		 "Move+Right"},
		{SWC_BINDING_KEY, move_mod, XKB_KEY_l, handle_move_right,
		 "Move+l"},
		{SWC_BINDING_KEY, move_mod, XKB_KEY_Up, handle_move_up,
		 "Move+Up"},
		{SWC_BINDING_KEY, move_mod, XKB_KEY_k, handle_move_up,
		 "Move+k"},
		{SWC_BINDING_KEY, move_mod, XKB_KEY_Down, handle_move_down,
		 "Move+Down"},
		{SWC_BINDING_KEY, move_mod, XKB_KEY_j, handle_move_down,
		 "Move+j"},
		{SWC_BINDING_BUTTON, 0, BTN_LEFT, handle_btn_left_unmodified,
		 "Left-click"},
		{SWC_BINDING_BUTTON, mod, BTN_LEFT, handle_btn_left_move,
		 "Mod+Left-click"},
		{SWC_BINDING_BUTTON, mod | SWC_MOD_SHIFT, BTN_LEFT,
		 handle_btn_resize, "Mod+Shift+Left-click"},
		{SWC_BINDING_BUTTON, mod, BTN_RIGHT, handle_btn_resize,
		 "Mod+Right-click"},
	};

	wm->client_scroll_axes = 0;

	for (size_t i = 0; i < sizeof(bindings) / sizeof(bindings[0]); i++) {
		if (!add_tracked_binding(wm, bindings[i].type,
		                         bindings[i].modifiers,
		                         bindings[i].value, bindings[i].handler,
		                         wm, bindings[i].label)) {
			return false;
		}
	}

	/* Apply user-defined [bindings] overrides from syro.conf. */
	for (size_t i = 0; i < wm->cfg.binding_count &&
	                   wm->custom_bind_count < SYRO_CONFIG_MAX_BINDINGS;
	     i++) {
		const struct syro_config_binding *cb = &wm->cfg.bindings[i];
		xkb_keysym_t sym;
		uint32_t mods;
		struct syro_ipc_cmd cmd;
		char err[128];

		sym = xkb_keysym_from_name(cb->key, XKB_KEYSYM_CASE_INSENSITIVE);
		if (sym == XKB_KEY_NoSymbol) {
			fprintf(stderr,
			        "syro: config binding unknown key '%s'\n",
			        cb->key);
			continue;
		}
		if (!syro_ipc_parse_command(cb->action, &cmd, err,
		                            sizeof(err))) {
			fprintf(stderr,
			        "syro: config binding '%s' invalid action '%s': %s\n",
			        cb->key, cb->action, err);
			continue;
		}

		mods = resolve_config_mods(wm, cb->mods);
		wm->custom_binds[wm->custom_bind_count].wm = wm;
		wm->custom_binds[wm->custom_bind_count].cmd = cmd;
		if (add_tracked_binding(
			    wm, SWC_BINDING_KEY, mods, (uint32_t)sym,
			    handle_custom_binding,
			    &wm->custom_binds[wm->custom_bind_count],
			    cb->key)) {
			wm->custom_bind_count++;
		}
	}

	if (!ensure_axis_bindings(wm, mod)) {
		return false;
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
	syro_visual_sync_cursor(wm);
}
