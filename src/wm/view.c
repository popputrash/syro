#include "wm/wm.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define SYRO_MIN_WIN_W 160
#define SYRO_MIN_WIN_H 100

static int
drag_frame_ms(const struct syro_wm *wm)
{
	if (wm != NULL && wm->cfg.frame_interval_ms >= 4 &&
	    wm->cfg.frame_interval_ms <= 60) {
		return (int)wm->cfg.frame_interval_ms;
	}
	return 8;
}

static void
arm_drag_timer(struct syro_wm *wm, int delay_ms)
{
	if (wm == NULL || wm->drag_timer == NULL) {
		return;
	}
	if (wl_event_source_timer_update(wm->drag_timer, delay_ms) < 0) {
		fprintf(stderr, "syro: failed to update drag timer\n");
	}
}

static bool
should_enable_title_text(const struct syro_wm *wm, const struct syro_win *win)
{
	if (wm == NULL || win == NULL || win->node == NULL) {
		return false;
	}
	if (win->node->is_fullscreen) {
		return false;
	}
	if (fabs(wm->canvas.zoom - 1.0) > 1e-4) {
		return false;
	}
	if (wm->drag_mode != SYRO_DRAG_NONE && wm->drag_win == win) {
		return false;
	}
	return syro_wm_model_title_fits_viewport(win->node, &wm->canvas);
}

static void
sync_decor_title_visibility(struct syro_wm *wm, struct syro_win *win)
{
	bool show_title = should_enable_title_text(wm, win);

	if (show_title != win->title_text_enabled) {
		syro_view_apply_decor(wm, win);
	}
}

static void
exit_fullscreen_window(struct syro_wm *wm, struct syro_win *win)
{
	struct syro_win_node *node;
	uint32_t w;
	uint32_t h;
	int32_t sx = 0;
	int32_t sy = 0;

	if (wm == NULL || win == NULL || win->swc == NULL ||
	    win->node == NULL || !win->node->is_fullscreen) {
		return;
	}

	node = win->node;
	node->is_fullscreen = false;

	/*
	 * Call swc_window_set_stacked() directly instead of toggling
	 * swc_window_set_fullscreen() a second time: neuswc's toggle-off path
	 * omits set_mode(), leaving XDG_TOPLEVEL_STATE_FULLSCREEN stuck.
	 */
	swc_window_set_stacked(win->swc);

	w = node->saved_pre_fs_rect.width >= (double)SYRO_MIN_WIN_W
	        ? (uint32_t)lround(node->saved_pre_fs_rect.width)
	        : SYRO_MIN_WIN_W;
	h = node->saved_pre_fs_rect.height >= (double)SYRO_MIN_WIN_H
	        ? (uint32_t)lround(node->saved_pre_fs_rect.height)
	        : SYRO_MIN_WIN_H;

	node->wx = node->saved_pre_fs_rect.x;
	node->wy = node->saved_pre_fs_rect.y;
	node->width = w;
	node->height = h;

	swc_window_set_size(win->swc, w, h);
	syro_canvas_world_to_screen(&wm->canvas, node->wx, node->wy, &sx, &sy);
	swc_window_set_position(win->swc, sx, sy);
	syro_view_apply_decor(wm, win);
}

static int
handle_drag_timer(void *data)
{
	struct syro_wm *wm = data;
	struct syro_win *win;
	int32_t fx = 0;
	int32_t fy = 0;
	int32_t px;
	int32_t py;

	if (wm == NULL || wm->drag_mode != SYRO_DRAG_MOVE ||
	    wm->drag_win == NULL || wm->drag_win->swc == NULL ||
	    wm->drag_win->node == NULL) {
		arm_drag_timer(wm, 0);
		return 0;
	}

	win = wm->drag_win;
	if (swc_cursor_position(&fx, &fy)) {
		int32_t ux = 0;
		int32_t uy = 0;

		px = wl_fixed_to_int(fx);
		py = wl_fixed_to_int(fy);
		syro_canvas_cursor_to_compositor(&wm->canvas, px, py, &ux, &uy);
		if (ux != wm->drag_last_px || uy != wm->drag_last_py) {
			double raw_wx;
			double raw_wy;
			struct syro_snap_result snap;
			int32_t sx = 0;
			int32_t sy = 0;

			wm->drag_last_px = ux;
			wm->drag_last_py = uy;
			raw_wx = wm->canvas.cam_x + (double)ux +
			         wm->drag_grab_offset_x;
			raw_wy = wm->canvas.cam_y + (double)uy +
			         wm->drag_grab_offset_y;
			snap = syro_spatial_snap_move(&wm->model, &wm->canvas,
			                              win->node, raw_wx,
			                              raw_wy,
			                              wm->cfg.snap_distance);
			win->node->wx = snap.wx;
			win->node->wy = snap.wy;
			syro_canvas_world_to_screen(&wm->canvas, win->node->wx,
			                            win->node->wy, &sx, &sy);
			swc_window_set_position(win->swc, sx, sy);
		}
	}

	arm_drag_timer(wm, drag_frame_ms(wm));
	return 0;
}

static void
end_active_drag(struct syro_wm *wm)
{
	struct syro_win *win;
	struct swc_rectangle geom = {0, 0, 0, 0};

	if (wm == NULL || wm->drag_mode == SYRO_DRAG_NONE) {
		return;
	}

	win = wm->drag_win;
	if (wm->drag_mode == SYRO_DRAG_MOVE) {
		arm_drag_timer(wm, 0);
		if (win != NULL && win->swc != NULL && win->node != NULL &&
		    swc_window_get_geometry(win->swc, &geom) &&
		    geom.width > 0 && geom.height > 0) {
			win->node->width = geom.width;
			win->node->height = geom.height;
		}
	} else if (wm->drag_mode == SYRO_DRAG_RESIZE) {
		if (win != NULL && win->swc != NULL) {
			swc_window_end_resize(win->swc);
			if (win->node != NULL &&
			    swc_window_get_geometry(win->swc, &geom)) {
				syro_wm_model_sync_from_screen(
					win->node, &wm->canvas, geom.x, geom.y,
					geom.width, geom.height);
				win->node->has_saved_pre_max = false;
			}
		}
	}

	wm->drag_mode = SYRO_DRAG_NONE;
	wm->drag_win = NULL;
	syro_visual_sync_cursor(wm);
	if (win != NULL) {
		sync_decor_title_visibility(wm, win);
	}
}

static void
window_destroy(void *data)
{
	struct syro_win *win = data;
	struct syro_wm *wm;
	struct syro_win_node *next;

	if (win == NULL) {
		return;
	}

	wm = win->wm;
	if (wm == NULL) {
		free(win);
		return;
	}

	if (wm->drag_win == win) {
		arm_drag_timer(wm, 0);
		wm->drag_mode = SYRO_DRAG_NONE;
		wm->drag_win = NULL;
		syro_visual_sync_cursor(wm);
	}

	next = syro_wm_model_remove(&wm->model, win->node);
	win->node = NULL;

	if (!wm->shutting_down) {
		if (next != NULL && next->wm_handle != NULL) {
			struct syro_win *next_win = next->wm_handle;
			swc_window_focus(next_win->swc);
			syro_view_apply_decor(wm, next_win);
		} else {
			swc_window_focus(NULL);
		}
	}

	free(win);
}

static void
window_meta_changed(void *data)
{
	struct syro_win *win = data;

	if (win == NULL || win->wm == NULL) {
		return;
	}
	syro_view_sync_all_sizes(win->wm);
	syro_view_apply_decor(win->wm, win);
}

static void
window_parent_changed(void *data)
{
	struct syro_win *win = data;
	struct syro_wm *wm;
	struct syro_win *parent;
	double wx = 0.0;
	double wy = 0.0;
	int32_t sx = 0;
	int32_t sy = 0;

	if (win == NULL || win->wm == NULL || win->swc == NULL ||
	    win->node == NULL || win->swc->parent == NULL) {
		return;
	}

	wm = win->wm;
	parent = syro_view_find_by_swc(wm, win->swc->parent);
	if (parent == NULL || parent->node == NULL) {
		return;
	}

	syro_view_sync_all_sizes(wm);
	syro_wm_model_compute_spawn_pos(&wm->model, &wm->canvas,
	                                win->node->width, win->node->height,
	                                win->node->decor, parent->node,
	                                &wx, &wy);
	win->node->wx = wx;
	win->node->wy = wy;
	syro_canvas_world_to_screen(&wm->canvas, wx, wy, &sx, &sy);
	swc_window_set_position(win->swc, sx, sy);
	sync_decor_title_visibility(wm, win);
}

static void
window_noop(void *data)
{
	(void)data;
}

static const struct swc_window_handler window_handler = {
	.destroy = window_destroy,
	.title_changed = window_meta_changed,
	.app_id_changed = window_meta_changed,
	.parent_changed = window_parent_changed,
	/* Click-to-focus model; hover does not alter focus. */
	.entered = window_noop,
	.move = window_noop,
	.resize = window_noop,
};

bool
syro_view_init(struct syro_wm *wm)
{
	if (wm == NULL || wm->event_loop == NULL) {
		return false;
	}

	wm->drag_timer =
		wl_event_loop_add_timer(wm->event_loop, handle_drag_timer, wm);
	if (wm->drag_timer == NULL) {
		fprintf(stderr, "syro: wl_event_loop_add_timer failed (drag)\n");
		return false;
	}
	return true;
}

void
syro_view_finalize(struct syro_wm *wm)
{
	if (wm == NULL) {
		return;
	}

	syro_input_set_overview_escape(wm, false);
	arm_drag_timer(wm, 0);
	if (wm->drag_timer != NULL) {
		wl_event_source_remove(wm->drag_timer);
		wm->drag_timer = NULL;
	}
}

struct syro_decor_extents
syro_view_default_decor_extents(const struct syro_wm *wm)
{
	uint32_t border = wm != NULL ? wm->cfg.border_width : 2u;
	uint32_t titlebar = wm != NULL ? wm->cfg.titlebar_height : 28u;
	uint32_t bottom =
		(titlebar > 0 && border > 0 && border < 8u) ? 8u : border;
	struct syro_decor_extents decor = {
		.top = titlebar > 0 ? titlebar : border,
		.right = border,
		.bottom = bottom,
		.left = border,
	};
	return decor;
}

void
syro_view_apply_config(struct syro_wm *wm)
{
	struct syro_decor_extents decor;

	if (wm == NULL) {
		return;
	}

	wm->model.cascade_step = wm->cfg.cascade_step;
	(void)syro_visual_rebuild_decor(wm);
	decor = syro_view_default_decor_extents(wm);

	for (struct syro_win_node *node = wm->model.head; node != NULL;
	     node = node->next) {
		struct syro_win *win = node->wm_handle;

		node->decor = decor;
		if (win != NULL) {
			syro_view_apply_decor(wm, win);
		}
	}
	syro_view_sync_all(wm);
}

void
syro_view_new(struct syro_wm *wm, struct swc_window *swc_win)
{
	struct syro_win *win;
	struct swc_rectangle geom = {0, 0, 0, 0};
	struct syro_win_node *parent_node = NULL;
	struct syro_decor_extents decor;
	struct syro_win_node *node;
	double wx = 0.0;
	double wy = 0.0;
	int32_t sx = 0;
	int32_t sy = 0;

	if (wm == NULL || swc_win == NULL) {
		return;
	}

	win = calloc(1, sizeof(*win));
	if (win == NULL) {
		fprintf(stderr, "syro: failed to allocate window wrapper\n");
		return;
	}

	if (!swc_window_get_geometry(swc_win, &geom)) {
		geom.width = 0;
		geom.height = 0;
	}

	if (swc_win->parent != NULL) {
		struct syro_win *parent_win =
			syro_view_find_by_swc(wm, swc_win->parent);
		if (parent_win != NULL) {
			syro_view_sync_all_sizes(wm);
			parent_node = parent_win->node;
		}
	}

	decor = syro_view_default_decor_extents(wm);
	syro_wm_model_compute_spawn_pos(&wm->model, &wm->canvas, geom.width,
	                                geom.height, decor, parent_node,
	                                &wx, &wy);

	node = syro_wm_model_add(&wm->model, win, wx, wy, geom.width,
	                         geom.height, decor);
	if (node == NULL) {
		fprintf(stderr, "syro: failed to allocate window model node\n");
		free(win);
		return;
	}

	win->wm = wm;
	win->swc = swc_win;
	win->node = node;

	swc_window_set_handler(swc_win, &window_handler, win);
	swc_window_set_stacked(swc_win);

	syro_canvas_world_to_screen(&wm->canvas, wx, wy, &sx, &sy);
	swc_window_set_position(swc_win, sx, sy);
	swc_window_show(swc_win);
	syro_view_focus_and_raise(wm, win);
}

void
syro_view_apply_decor(struct syro_wm *wm, struct syro_win *win)
{
	bool active;
	bool show_title;
	const char *title = "syro";
	struct swc_decor decor;

	if (wm == NULL || win == NULL || win->swc == NULL ||
	    win->node == NULL) {
		return;
	}

	if (win->node->is_fullscreen) {
		win->title_text_enabled = false;
		swc_window_set_decor(win->swc, NULL);
		return;
	}

	active = (wm->model.focused == win->node);
	show_title = should_enable_title_text(wm, win);
	win->title_text_enabled = show_title;

	if (win->swc->title != NULL && win->swc->title[0] != '\0') {
		title = win->swc->title;
	} else if (win->swc->app_id != NULL && win->swc->app_id[0] != '\0') {
		title = win->swc->app_id;
	}

	decor = (struct swc_decor){
		.color = active ? wm->cfg.active_color : wm->cfg.inactive_color,
		.top = win->node->decor.top,
		.right = win->node->decor.right,
		.bottom = win->node->decor.bottom,
		.left = win->node->decor.left,
		.parts = syro_visual_decor_parts(wm, active),
		.title = {
			.enabled = show_title && wm->cfg.titlebar_height > 0,
			.edge = SWC_DECOR_EDGE_TOP,
			.align = SWC_DECOR_ALIGN_CENTER,
			.string = (show_title && wm->cfg.titlebar_height > 0)
			              ? title
			              : NULL,
			.color = active ? wm->cfg.active_title_color
			                : wm->cfg.inactive_title_color,
			.padding = 76,
			.offset_x = 0,
			.offset_y = 0,
			.font = wm->cfg.font[0] != '\0' ? wm->cfg.font : NULL,
		},
	};

	swc_window_set_decor(win->swc, &decor);
}

void
syro_view_focus_and_raise(struct syro_wm *wm, struct syro_win *win)
{
	struct syro_win_node *old_node;

	if (wm == NULL) {
		return;
	}

	old_node = wm->model.focused;
	if (win == NULL || win->node == NULL) {
		syro_wm_model_set_focus(&wm->model, NULL);
		swc_window_focus(NULL);
		if (old_node != NULL && old_node->wm_handle != NULL) {
			syro_view_apply_decor(wm, old_node->wm_handle);
		}
		return;
	}

	syro_wm_model_set_focus(&wm->model, win->node);
	(void)syro_wm_model_raise(&wm->model, win->node);

	/* swc_window_stack moves 1 step per call and is a safe no-op at top. */
	for (size_t i = 0; i < wm->model.count; i++) {
		swc_window_stack(win->swc, -1);
	}
	swc_window_focus(win->swc);

	if (old_node != NULL && old_node->wm_handle != NULL &&
	    old_node->wm_handle != win) {
		syro_view_apply_decor(wm, old_node->wm_handle);
	}
	syro_view_apply_decor(wm, win);
}

void
syro_view_sync_all(struct syro_wm *wm)
{
	if (wm == NULL) {
		return;
	}

	for (struct syro_win_node *node = wm->model.head; node != NULL;
	     node = node->next) {
		struct syro_win *win = node->wm_handle;
		struct swc_rectangle geom = {0, 0, 0, 0};
		int32_t sx = 0;
		int32_t sy = 0;

		if (win == NULL || win->swc == NULL) {
			continue;
		}
		if (wm->drag_mode != SYRO_DRAG_NONE && wm->drag_win == win) {
			continue;
		}
		if (swc_window_get_geometry(win->swc, &geom) &&
		    geom.width > 0 && geom.height > 0) {
			node->width = geom.width;
			node->height = geom.height;
		}
		syro_canvas_world_to_screen(&wm->canvas, node->wx, node->wy,
		                            &sx, &sy);
		swc_window_set_position(win->swc, sx, sy);
		sync_decor_title_visibility(wm, win);
	}
	syro_ipc_notify_camera(wm);
}

void
syro_view_sync_all_sizes(struct syro_wm *wm)
{
	if (wm == NULL) {
		return;
	}

	for (struct syro_win_node *node = wm->model.head; node != NULL;
	     node = node->next) {
		struct syro_win *win = node->wm_handle;
		struct swc_rectangle geom = {0, 0, 0, 0};

		if (win == NULL || win->swc == NULL) {
			continue;
		}
		if (swc_window_get_geometry(win->swc, &geom) &&
		    geom.width > 0 && geom.height > 0) {
			node->width = geom.width;
			node->height = geom.height;
		}
	}
}

void
syro_view_begin_move(struct syro_wm *wm, struct syro_win *win)
{
	int32_t fx = 0;
	int32_t fy = 0;
	int32_t px;
	int32_t py;

	if (wm == NULL || win == NULL || win->swc == NULL ||
	    win->node == NULL) {
		return;
	}
	syro_anim_cancel(wm);
	if (wm->drag_mode != SYRO_DRAG_NONE) {
		end_active_drag(wm);
	}
	if (!swc_cursor_position(&fx, &fy)) {
		return;
	}
	syro_canvas_cursor_to_compositor(&wm->canvas, wl_fixed_to_int(fx),
	                                 wl_fixed_to_int(fy), &px, &py);

	if (win->node->is_fullscreen) {
		struct syro_rect outer;
		double cursor_wx = wm->canvas.cam_x + (double)px;
		double cursor_wy = wm->canvas.cam_y + (double)py;

		exit_fullscreen_window(wm, win);
		outer = syro_wm_model_outer_rect(win->node);
		if (cursor_wx < outer.x || cursor_wx > outer.x + outer.width ||
		    cursor_wy < outer.y || cursor_wy > outer.y + outer.height) {
			int32_t sx = 0;
			int32_t sy = 0;

			win->node->wx =
				cursor_wx - (double)win->node->width * 0.5;
			win->node->wy =
				cursor_wy + (double)win->node->decor.top * 0.5;
			syro_canvas_world_to_screen(&wm->canvas, win->node->wx,
			                            win->node->wy, &sx, &sy);
			swc_window_set_position(win->swc, sx, sy);
		}
	}

	win->node->has_saved_pre_max = false;
	syro_view_sync_all_sizes(wm);

	wm->drag_grab_offset_x = win->node->wx - (wm->canvas.cam_x + (double)px);
	wm->drag_grab_offset_y = win->node->wy - (wm->canvas.cam_y + (double)py);
	wm->drag_last_px = px;
	wm->drag_last_py = py;
	wm->drag_mode = SYRO_DRAG_MOVE;
	wm->drag_win = win;
	syro_visual_sync_cursor(wm);
	sync_decor_title_visibility(wm, win);
	arm_drag_timer(wm, drag_frame_ms(wm));
}

void
syro_view_end_move(struct syro_wm *wm)
{
	if (wm == NULL || wm->drag_mode != SYRO_DRAG_MOVE) {
		return;
	}
	end_active_drag(wm);
}

void
syro_view_begin_resize(struct syro_wm *wm, struct syro_win *win)
{
	if (wm == NULL || win == NULL || win->swc == NULL ||
	    win->node == NULL) {
		return;
	}
	syro_anim_cancel(wm);
	if (wm->drag_mode != SYRO_DRAG_NONE) {
		end_active_drag(wm);
	}
	if (win->node->is_fullscreen) {
		exit_fullscreen_window(wm, win);
	}
	win->node->has_saved_pre_max = false;
	wm->drag_mode = SYRO_DRAG_RESIZE;
	wm->drag_win = win;
	syro_visual_sync_cursor(wm);
	sync_decor_title_visibility(wm, win);
	swc_window_begin_resize(win->swc, SWC_WINDOW_EDGE_AUTO);
}

void
syro_view_end_resize(struct syro_wm *wm)
{
	if (wm == NULL || wm->drag_mode != SYRO_DRAG_RESIZE) {
		return;
	}
	end_active_drag(wm);
}

void
syro_view_resize_focused_by(struct syro_wm *wm, int32_t dw, int32_t dh)
{
	struct syro_win_node *node;
	struct syro_win *win;
	struct swc_rectangle geom = {0, 0, 0, 0};
	int64_t nw;
	int64_t nh;

	if (wm == NULL || wm->model.focused == NULL) {
		return;
	}

	node = wm->model.focused;
	win = node->wm_handle;
	if (win == NULL || win->swc == NULL) {
		return;
	}

	if (node->is_fullscreen) {
		exit_fullscreen_window(wm, win);
	}
	node->has_saved_pre_max = false;

	if (swc_window_get_geometry(win->swc, &geom) &&
	    geom.width > 0 && geom.height > 0) {
		node->width = geom.width;
		node->height = geom.height;
	}

	nw = (int64_t)node->width + (int64_t)dw;
	nh = (int64_t)node->height + (int64_t)dh;
	if (nw < SYRO_MIN_WIN_W) {
		nw = SYRO_MIN_WIN_W;
	}
	if (nh < SYRO_MIN_WIN_H) {
		nh = SYRO_MIN_WIN_H;
	}

	swc_window_set_size(win->swc, (uint32_t)nw, (uint32_t)nh);
	node->width = (uint32_t)nw;
	node->height = (uint32_t)nh;
	sync_decor_title_visibility(wm, win);
}

struct syro_win *
syro_view_find_by_swc(struct syro_wm *wm, const struct swc_window *swc_win)
{
	if (wm == NULL || swc_win == NULL) {
		return NULL;
	}

	for (struct syro_win_node *node = wm->model.head; node != NULL;
	     node = node->next) {
		struct syro_win *win = node->wm_handle;
		if (win != NULL && win->swc == swc_win) {
			return win;
		}
	}
	return NULL;
}

void
syro_view_cleanup_all(struct syro_wm *wm)
{
	if (wm == NULL) {
		return;
	}

	for (struct syro_win_node *node = wm->model.head; node != NULL;
	     node = node->next) {
		free(node->wm_handle);
		node->wm_handle = NULL;
	}
	arm_drag_timer(wm, 0);
	wm->drag_mode = SYRO_DRAG_NONE;
	wm->drag_win = NULL;
	wm->left_btn_forwarded = false;
	wm->client_scroll_axes = 0;
	syro_wm_model_destroy(&wm->model);
}

void
syro_view_cycle_focus(struct syro_wm *wm, bool forward)
{
	struct syro_win_node *old_node;
	struct syro_win_node *next;
	struct syro_win *next_win;

	if (wm == NULL) {
		return;
	}

	if (wm->drag_mode != SYRO_DRAG_NONE) {
		end_active_drag(wm);
	}

	syro_view_sync_all_sizes(wm);
	old_node = wm->model.focused;
	next = syro_wm_model_cycle(&wm->model, forward);
	if (next == NULL || next->wm_handle == NULL) {
		return;
	}

	next_win = next->wm_handle;
	if (next_win->swc != NULL) {
		for (size_t i = 0; i < wm->model.count; i++) {
			swc_window_stack(next_win->swc, -1);
		}
		if (forward && wm->model.count >= 3 &&
		    wm->model.tail != NULL &&
		    wm->model.tail->wm_handle != NULL) {
			struct syro_win *tail_win = wm->model.tail->wm_handle;
			if (tail_win->swc != NULL) {
				for (size_t i = 0; i < wm->model.count; i++) {
					swc_window_stack(tail_win->swc, 1);
				}
			}
		}
		swc_window_focus(next_win->swc);
	}

	if (old_node != NULL && old_node->wm_handle != NULL &&
	    old_node->wm_handle != next_win) {
		syro_view_apply_decor(wm, old_node->wm_handle);
	}
	syro_view_apply_decor(wm, next_win);

	if (!syro_wm_model_is_fully_on_screen(next, &wm->canvas)) {
		struct syro_rect rect = syro_wm_model_outer_rect(next);
		double tx = wm->canvas.cam_x;
		double ty = wm->canvas.cam_y;

		syro_canvas_center_on_rect(&wm->canvas, rect, &tx, &ty);
		syro_anim_jump_to(wm, tx, ty);
	} else {
		syro_anim_cancel(wm);
	}
}

void
syro_view_focus_direction(struct syro_wm *wm, enum syro_direction dir)
{
	struct syro_win_node *target;
	struct syro_win *target_win;

	if (wm == NULL) {
		return;
	}

	if (wm->drag_mode != SYRO_DRAG_NONE) {
		end_active_drag(wm);
	}

	syro_view_sync_all_sizes(wm);
	target = syro_spatial_find_neighbor(&wm->model, &wm->canvas, dir);
	if (target == NULL || target->wm_handle == NULL) {
		return;
	}

	target_win = target->wm_handle;
	syro_view_focus_and_raise(wm, target_win);

	if (!syro_wm_model_is_fully_on_screen(target, &wm->canvas)) {
		struct syro_rect rect = syro_wm_model_outer_rect(target);
		double tx = wm->canvas.cam_x;
		double ty = wm->canvas.cam_y;

		syro_canvas_center_on_rect(&wm->canvas, rect, &tx, &ty);
		syro_anim_jump_to(wm, tx, ty);
	} else {
		syro_anim_cancel(wm);
	}
}

void
syro_view_arrange_focused(struct syro_wm *wm, enum syro_arrange_action action)
{
	struct syro_win_node *node;
	struct syro_win *win;
	struct syro_content_rect rect;
	int32_t sx = 0;
	int32_t sy = 0;
	bool ok;

	if (wm == NULL || wm->model.focused == NULL) {
		return;
	}

	node = wm->model.focused;
	win = node->wm_handle;
	if (win == NULL || win->swc == NULL) {
		return;
	}

	if (wm->drag_mode != SYRO_DRAG_NONE) {
		end_active_drag(wm);
	}
	syro_anim_cancel(wm);
	syro_view_sync_all_sizes(wm);

	if (node->is_fullscreen) {
		exit_fullscreen_window(wm, win);
	}

	if (action == SYRO_ARRANGE_MAXIMIZE) {
		ok = syro_spatial_toggle_maximize(&wm->canvas, node,
		                                  SYRO_MIN_WIN_W,
		                                  SYRO_MIN_WIN_H, &rect);
	} else {
		node->has_saved_pre_max = false;
		ok = syro_spatial_compute_arrange(&wm->canvas, node, action,
		                                  SYRO_MIN_WIN_W,
		                                  SYRO_MIN_WIN_H, &rect);
	}
	if (!ok) {
		return;
	}

	node->wx = rect.wx;
	node->wy = rect.wy;
	node->width = rect.width;
	node->height = rect.height;

	swc_window_set_size(win->swc, rect.width, rect.height);
	syro_canvas_world_to_screen(&wm->canvas, node->wx, node->wy, &sx, &sy);
	swc_window_set_position(win->swc, sx, sy);
	sync_decor_title_visibility(wm, win);
}

void
syro_view_toggle_fullscreen(struct syro_wm *wm)
{
	struct syro_win_node *node;
	struct syro_win *win;

	if (wm == NULL || wm->model.focused == NULL ||
	    wm->primary_screen == NULL || wm->primary_screen->swc == NULL) {
		return;
	}

	node = wm->model.focused;
	win = node->wm_handle;
	if (win == NULL || win->swc == NULL) {
		return;
	}

	if (wm->drag_mode != SYRO_DRAG_NONE) {
		end_active_drag(wm);
	}
	syro_anim_cancel(wm);
	syro_view_sync_all_sizes(wm);

	if (node->is_fullscreen) {
		exit_fullscreen_window(wm, win);
		return;
	}

	node->saved_pre_fs_rect.x = node->wx;
	node->saved_pre_fs_rect.y = node->wy;
	node->saved_pre_fs_rect.width = (double)node->width;
	node->saved_pre_fs_rect.height = (double)node->height;
	node->is_fullscreen = true;

	node->wx = wm->canvas.cam_x;
	node->wy = wm->canvas.cam_y;
	node->width = wm->canvas.view_w;
	node->height = wm->canvas.view_h;

	win->title_text_enabled = false;
	swc_window_set_decor(win->swc, NULL);
	swc_window_set_fullscreen(win->swc, wm->primary_screen->swc);
}

void
syro_view_move_focused_by(struct syro_wm *wm, double dx, double dy)
{
	struct syro_win_node *node;
	struct syro_win *win;
	struct syro_snap_result snap;
	int32_t sx = 0;
	int32_t sy = 0;

	if (wm == NULL || wm->model.focused == NULL) {
		return;
	}

	node = wm->model.focused;
	win = node->wm_handle;
	if (win == NULL || win->swc == NULL) {
		return;
	}

	if (wm->drag_mode != SYRO_DRAG_NONE) {
		end_active_drag(wm);
	}
	syro_anim_cancel(wm);
	syro_view_sync_all_sizes(wm);

	if (node->is_fullscreen) {
		exit_fullscreen_window(wm, win);
	}
	node->has_saved_pre_max = false;

	snap = syro_spatial_snap_move(&wm->model, &wm->canvas, node,
	                              node->wx + dx, node->wy + dy,
	                              wm->cfg.snap_distance);
	node->wx = snap.wx;
	node->wy = snap.wy;

	syro_canvas_world_to_screen(&wm->canvas, node->wx, node->wy, &sx, &sy);
	swc_window_set_position(win->swc, sx, sy);
	sync_decor_title_visibility(wm, win);
}

void
syro_view_toggle_overview(struct syro_wm *wm)
{
	struct syro_rect bounds;
	double tx;
	double ty;
	double tz;
	uint64_t focus_id = 0;

	if (wm == NULL) {
		return;
	}

	if (wm->overview.active) {
		(void)syro_view_cancel_overview(wm);
		syro_input_set_overview_escape(wm, false);
		return;
	}

	if (wm->drag_mode != SYRO_DRAG_NONE) {
		end_active_drag(wm);
	}
	syro_view_sync_all_sizes(wm);

	if (wm->model.focused != NULL) {
		focus_id = wm->model.focused->id;
	}
	syro_overview_enter(&wm->overview, wm->canvas.cam_x, wm->canvas.cam_y,
	                    wm->canvas.zoom, focus_id);
	syro_input_set_overview_escape(wm, true);
	syro_visual_sync_cursor(wm);

	if (syro_wm_model_bounds(&wm->model, &bounds) &&
	    syro_canvas_fit_bounds(&wm->canvas, bounds, wm->cfg.overview_margin,
	                           wm->cfg.min_zoom, &tx, &ty, &tz)) {
		syro_anim_jump_camera(wm, tx, ty, tz);
	} else {
		syro_anim_jump_camera(wm, wm->canvas.cam_x, wm->canvas.cam_y,
		                      SYRO_OVERVIEW_EMPTY_ZOOM);
	}
}

bool
syro_view_cancel_overview(struct syro_wm *wm)
{
	double tx = 0.0;
	double ty = 0.0;
	double tz = 1.0;
	uint64_t focus_id = 0;

	if (wm == NULL ||
	    !syro_overview_cancel(&wm->overview, &tx, &ty, &tz, &focus_id)) {
		return false;
	}
	syro_visual_sync_cursor(wm);

	if (focus_id != 0) {
		struct syro_win_node *node =
			syro_wm_model_find_by_id(&wm->model, focus_id);
		if (node != NULL && node->wm_handle != NULL) {
			syro_view_focus_and_raise(wm, node->wm_handle);
		}
	}

	syro_anim_jump_camera(wm, tx, ty, tz);
	return true;
}

void
syro_view_select_from_overview(struct syro_wm *wm, struct syro_win *win)
{
	struct syro_rect rect;
	double tx = 0.0;
	double ty = 0.0;

	if (wm == NULL || win == NULL || win->node == NULL) {
		return;
	}

	syro_overview_accept(&wm->overview);
	syro_input_set_overview_escape(wm, false);
	syro_visual_sync_cursor(wm);
	syro_view_sync_all_sizes(wm);
	syro_view_focus_and_raise(wm, win);

	rect = syro_wm_model_outer_rect(win->node);
	syro_canvas_center_on_rect(&wm->canvas, rect, &tx, &ty);
	syro_anim_jump_camera(wm, tx, ty, 1.0);
}

void
syro_view_zoom_step(struct syro_wm *wm, double factor)
{
	double target_zoom;

	if (wm == NULL || !isfinite(factor) || factor <= 0.0) {
		return;
	}

	if (wm->overview.active) {
		syro_overview_accept(&wm->overview);
		syro_input_set_overview_escape(wm, false);
	}

	target_zoom = wm->canvas.zoom * factor;
	if (target_zoom < wm->cfg.min_zoom) {
		target_zoom = wm->cfg.min_zoom;
	} else if (target_zoom > SYRO_ZOOM_MAX) {
		target_zoom = SYRO_ZOOM_MAX;
	}
	if (fabs(target_zoom - 1.0) < 0.04) {
		target_zoom = 1.0;
	}

	syro_anim_jump_camera(wm, wm->canvas.cam_x, wm->canvas.cam_y,
	                      target_zoom);
}

void
syro_view_zoom_reset(struct syro_wm *wm)
{
	if (wm == NULL) {
		return;
	}

	if (wm->overview.active) {
		syro_overview_accept(&wm->overview);
		syro_input_set_overview_escape(wm, false);
	}

	syro_anim_jump_camera(wm, wm->canvas.cam_x, wm->canvas.cam_y, 1.0);
}
