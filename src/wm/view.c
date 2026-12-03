#include "wm/wm.h"

#include <stdio.h>
#include <stdlib.h>

#define SYRO_MIN_WIN_W 160
#define SYRO_MIN_WIN_H 100

static bool
should_enable_title_text(const struct syro_wm *wm, const struct syro_win *win)
{
	if (wm == NULL || win == NULL || win->node == NULL) {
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
end_active_drag(struct syro_wm *wm)
{
	struct syro_win *win;
	struct swc_rectangle geom = {0, 0, 0, 0};

	if (wm == NULL || wm->drag_mode == SYRO_DRAG_NONE) {
		return;
	}

	win = wm->drag_win;
	if (win != NULL && win->swc != NULL) {
		if (wm->drag_mode == SYRO_DRAG_MOVE) {
			swc_window_end_move(win->swc);
		} else if (wm->drag_mode == SYRO_DRAG_RESIZE) {
			swc_window_end_resize(win->swc);
		}

		if (win->node != NULL &&
		    swc_window_get_geometry(win->swc, &geom)) {
			syro_wm_model_sync_from_screen(
				win->node, &wm->canvas, geom.x, geom.y,
				geom.width, geom.height);
		}
	}

	wm->drag_mode = SYRO_DRAG_NONE;
	wm->drag_win = NULL;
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
		wm->drag_mode = SYRO_DRAG_NONE;
		wm->drag_win = NULL;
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

struct syro_decor_extents
syro_view_default_decor_extents(void)
{
	struct syro_decor_extents decor = {
		.top = SYRO_DECOR_TITLEBAR,
		.right = SYRO_DECOR_BORDER,
		.bottom = SYRO_DECOR_BORDER,
		.left = SYRO_DECOR_BORDER,
	};
	return decor;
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

	decor = syro_view_default_decor_extents();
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

	active = (wm->model.focused == win->node);
	show_title = should_enable_title_text(wm, win);
	win->title_text_enabled = show_title;

	if (win->swc->title != NULL && win->swc->title[0] != '\0') {
		title = win->swc->title;
	} else if (win->swc->app_id != NULL && win->swc->app_id[0] != '\0') {
		title = win->swc->app_id;
	}

	decor = (struct swc_decor){
		.color = active ? SYRO_DECOR_ACTIVE_BG : SYRO_DECOR_INACTIVE_BG,
		.top = win->node->decor.top,
		.right = win->node->decor.right,
		.bottom = win->node->decor.bottom,
		.left = win->node->decor.left,
		.parts = NULL,
		.title = {
			.enabled = show_title,
			.edge = SWC_DECOR_EDGE_TOP,
			.align = SWC_DECOR_ALIGN_START,
			.string = show_title ? title : NULL,
			.color = active ? SYRO_DECOR_ACTIVE_FG
			                : SYRO_DECOR_INACTIVE_FG,
			.padding = 8,
			.offset_x = 0,
			.offset_y = 0,
			.font = SYRO_DECOR_FONT,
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
	if (wm == NULL || win == NULL || win->swc == NULL) {
		return;
	}
	syro_anim_cancel(wm);
	if (wm->drag_mode != SYRO_DRAG_NONE) {
		end_active_drag(wm);
	}
	wm->drag_mode = SYRO_DRAG_MOVE;
	wm->drag_win = win;
	sync_decor_title_visibility(wm, win);
	swc_window_begin_move(win->swc);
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
	if (wm == NULL || win == NULL || win->swc == NULL) {
		return;
	}
	syro_anim_cancel(wm);
	if (wm->drag_mode != SYRO_DRAG_NONE) {
		end_active_drag(wm);
	}
	wm->drag_mode = SYRO_DRAG_RESIZE;
	wm->drag_win = win;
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
