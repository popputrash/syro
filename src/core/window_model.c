#include "core/window_model.h"

#include <math.h>
#include <stdlib.h>

#define SYRO_DEFAULT_SPAWN_W 800
#define SYRO_DEFAULT_SPAWN_H 600
#define SYRO_DEFAULT_VIEW_W 1920
#define SYRO_DEFAULT_VIEW_H 1080
#define SYRO_CASCADE_SLOTS 6
#define SYRO_TOP_MARGIN_PX 8.0

static struct syro_decor_extents
effective_decor(const struct syro_win_node *node)
{
	struct syro_decor_extents zero = {0, 0, 0, 0};

	if (node == NULL || node->is_fullscreen) {
		return zero;
	}
	return node->decor;
}

static bool
model_contains(const struct syro_window_model *model,
               const struct syro_win_node *node)
{
	for (const struct syro_win_node *it = model->head; it != NULL;
	     it = it->next) {
		if (it == node) {
			return true;
		}
	}
	return false;
}

void
syro_wm_model_init(struct syro_window_model *model, uint32_t cascade_step)
{
	if (model == NULL) {
		return;
	}
	model->head = NULL;
	model->tail = NULL;
	model->focused = NULL;
	model->count = 0;
	model->next_id = 0;
	model->cascade_index = 0;
	model->cascade_step = cascade_step;
}

void
syro_wm_model_destroy(struct syro_window_model *model)
{
	struct syro_win_node *cur;

	if (model == NULL) {
		return;
	}
	cur = model->head;
	while (cur != NULL) {
		struct syro_win_node *next = cur->next;
		free(cur);
		cur = next;
	}
	model->head = NULL;
	model->tail = NULL;
	model->focused = NULL;
	model->count = 0;
}

struct syro_win_node *
syro_wm_model_add(struct syro_window_model *model, void *wm_handle, double wx,
                  double wy, uint32_t width, uint32_t height,
                  struct syro_decor_extents decor)
{
	struct syro_win_node *node;

	if (model == NULL) {
		return NULL;
	}
	node = calloc(1, sizeof(*node));
	if (node == NULL) {
		return NULL;
	}

	node->id = ++model->next_id;
	node->wx = wx;
	node->wy = wy;
	node->width = width;
	node->height = height;
	node->decor = decor;
	node->wm_handle = wm_handle;
	node->prev = NULL;
	node->next = model->head;

	if (model->head != NULL) {
		model->head->prev = node;
	} else {
		model->tail = node;
	}
	model->head = node;
	model->count++;
	return node;
}

struct syro_win_node *
syro_wm_model_remove(struct syro_window_model *model,
                     struct syro_win_node *node)
{
	if (model == NULL) {
		return NULL;
	}
	if (node == NULL || !model_contains(model, node)) {
		return model->focused;
	}

	if (node->prev != NULL) {
		node->prev->next = node->next;
	} else {
		model->head = node->next;
	}

	if (node->next != NULL) {
		node->next->prev = node->prev;
	} else {
		model->tail = node->prev;
	}

	if (model->count > 0) {
		model->count--;
	}
	if (model->focused == node) {
		model->focused = model->head;
	}

	free(node);
	return model->focused;
}

size_t
syro_wm_model_raise(struct syro_window_model *model, struct syro_win_node *node)
{
	const struct syro_win_node *cur;
	size_t steps = 0;

	if (model == NULL || node == NULL || node == model->head) {
		return 0;
	}

	cur = model->head;
	while (cur != NULL && cur != node) {
		steps++;
		cur = cur->next;
	}
	if (cur == NULL) {
		return 0;
	}

	node->prev->next = node->next;
	if (node->next != NULL) {
		node->next->prev = node->prev;
	} else {
		model->tail = node->prev;
	}

	node->prev = NULL;
	node->next = model->head;
	model->head->prev = node;
	model->head = node;
	return steps;
}

void
syro_wm_model_set_focus(struct syro_window_model *model,
                        struct syro_win_node *node)
{
	if (model == NULL) {
		return;
	}
	if (node == NULL || model_contains(model, node)) {
		model->focused = node;
	}
}

struct syro_win_node *
syro_wm_model_find_by_handle(struct syro_window_model *model,
                             const void *wm_handle)
{
	if (model == NULL || wm_handle == NULL) {
		return NULL;
	}
	for (struct syro_win_node *it = model->head; it != NULL;
	     it = it->next) {
		if (it->wm_handle == wm_handle) {
			return it;
		}
	}
	return NULL;
}

struct syro_win_node *
syro_wm_model_find_by_id(struct syro_window_model *model, uint64_t id)
{
	if (model == NULL || id == 0) {
		return NULL;
	}
	for (struct syro_win_node *it = model->head; it != NULL;
	     it = it->next) {
		if (it->id == id) {
			return it;
		}
	}
	return NULL;
}

bool
syro_wm_model_bounds(const struct syro_window_model *model,
                     struct syro_rect *out_bounds)
{
	double min_x = 0.0;
	double min_y = 0.0;
	double max_x = 0.0;
	double max_y = 0.0;
	bool first = true;

	if (model == NULL || out_bounds == NULL || model->count == 0 ||
	    model->head == NULL) {
		return false;
	}

	for (const struct syro_win_node *it = model->head; it != NULL;
	     it = it->next) {
		struct syro_rect r = syro_wm_model_outer_rect(it);
		double x1 = r.x + r.width;
		double y1 = r.y + r.height;

		if (first) {
			min_x = r.x;
			min_y = r.y;
			max_x = x1;
			max_y = y1;
			first = false;
		} else {
			if (r.x < min_x) {
				min_x = r.x;
			}
			if (r.y < min_y) {
				min_y = r.y;
			}
			if (x1 > max_x) {
				max_x = x1;
			}
			if (y1 > max_y) {
				max_y = y1;
			}
		}
	}

	out_bounds->x = min_x;
	out_bounds->y = min_y;
	out_bounds->width = max_x - min_x;
	out_bounds->height = max_y - min_y;
	return true;
}

void
syro_wm_model_sync_from_screen(struct syro_win_node *node,
                               const struct syro_canvas *canvas, int32_t sx,
                               int32_t sy, uint32_t width, uint32_t height)
{
	if (node == NULL || canvas == NULL) {
		return;
	}
	syro_canvas_screen_to_world(canvas, sx, sy, &node->wx, &node->wy);
	if (width > 0) {
		node->width = width;
	}
	if (height > 0) {
		node->height = height;
	}
}

void
syro_wm_model_compute_spawn_pos(struct syro_window_model *model,
                                const struct syro_canvas *canvas,
                                uint32_t width, uint32_t height,
                                struct syro_decor_extents decor,
                                const struct syro_win_node *parent,
                                double *out_wx, double *out_wy)
{
	uint32_t est_w = width > 0 ? width : SYRO_DEFAULT_SPAWN_W;
	uint32_t est_h = height > 0 ? height : SYRO_DEFAULT_SPAWN_H;
	double wx;
	double wy;

	if (parent != NULL) {
		uint32_t parent_w =
			parent->width > 0 ? parent->width : SYRO_DEFAULT_SPAWN_W;
		uint32_t parent_h = parent->height > 0 ? parent->height
		                                       : SYRO_DEFAULT_SPAWN_H;
		double pcx = parent->wx + (double)parent_w / 2.0;
		double pcy = parent->wy + (double)parent_h / 2.0;

		wx = pcx - (double)est_w / 2.0;
		wy = pcy - (double)est_h / 2.0;
	} else {
		uint32_t vw = (canvas != NULL && canvas->view_w > 0)
		                  ? canvas->view_w
		                  : SYRO_DEFAULT_VIEW_W;
		uint32_t vh = (canvas != NULL && canvas->view_h > 0)
		                  ? canvas->view_h
		                  : SYRO_DEFAULT_VIEW_H;
		double cam_x = canvas != NULL ? canvas->cam_x : 0.0;
		double cam_y = canvas != NULL ? canvas->cam_y : 0.0;
		double outer_w = (double)est_w + (double)decor.left +
		                 (double)decor.right;
		double outer_h = (double)est_h + (double)decor.top +
		                 (double)decor.bottom;
		double world_vw = (double)vw;
		double world_vh = (double)vh;

		wx = cam_x + (world_vw - outer_w) / 2.0 + (double)decor.left;
		wy = cam_y + (world_vh - outer_h) / 2.0 + (double)decor.top;

		if (model != NULL) {
			int32_t slot =
				(int32_t)(model->cascade_index %
				          SYRO_CASCADE_SLOTS) -
				2;
			double offset =
				(double)slot * (double)model->cascade_step;

			wx += offset;
			wy += offset;
			model->cascade_index++;
		}

		if (world_vh > outer_h + 2.0 * SYRO_TOP_MARGIN_PX) {
			double min_wy =
				cam_y + (double)decor.top + SYRO_TOP_MARGIN_PX;
			if (wy < min_wy) {
				wy = min_wy;
			}
		}
	}

	if (out_wx != NULL) {
		*out_wx = wx;
	}
	if (out_wy != NULL) {
		*out_wy = wy;
	}
}

struct syro_hit_result
syro_wm_model_hit_test(const struct syro_window_model *model,
                       const struct syro_canvas *canvas, int32_t sx, int32_t sy)
{
	struct syro_hit_result miss = {NULL, SYRO_HIT_NONE};
	int64_t px = sx;
	int64_t py = sy;

	if (model == NULL || canvas == NULL) {
		return miss;
	}

	for (struct syro_win_node *node = model->head; node != NULL;
	     node = node->next) {
		int32_t win_sx = 0;
		int32_t win_sy = 0;
		int64_t cx0;
		int64_t cy0;
		int64_t cx1;
		int64_t cy1;
		int64_t ox0;
		int64_t oy0;
		int64_t ox1;
		int64_t oy1;

		if (node->width == 0 || node->height == 0) {
			continue;
		}

		syro_canvas_world_to_screen(canvas, node->wx, node->wy, &win_sx,
		                            &win_sy);
		cx0 = win_sx;
		cy0 = win_sy;
		cx1 = cx0 + (int64_t)node->width;
		cy1 = cy0 + (int64_t)node->height;

		if (px >= cx0 && px < cx1 && py >= cy0 && py < cy1) {
			return (struct syro_hit_result){node, SYRO_HIT_CONTENT};
		}

		struct syro_decor_extents dec = effective_decor(node);

		ox0 = cx0 - (int64_t)dec.left;
		ox1 = cx1 + (int64_t)dec.right;
		oy0 = cy0 - (int64_t)dec.top;
		oy1 = cy1 + (int64_t)dec.bottom;

		if (dec.top > 0 && px >= ox0 && px < ox1 &&
		    py >= oy0 && py < cy0) {
			return (struct syro_hit_result){node,
			                                SYRO_HIT_TITLEBAR};
		}

		if (px >= ox0 && px < ox1 && py >= oy0 && py < oy1) {
			return (struct syro_hit_result){node, SYRO_HIT_BORDER};
		}
	}

	return miss;
}

bool
syro_wm_model_is_on_screen(const struct syro_win_node *node,
                           const struct syro_canvas *canvas, int32_t margin)
{
	int32_t win_sx = 0;
	int32_t win_sy = 0;
	int64_t ox0;
	int64_t oy0;
	int64_t ox1;
	int64_t oy1;
	int64_t sx_min;
	int64_t sy_min;
	int64_t sx_max;
	int64_t sy_max;

	if (node == NULL || canvas == NULL) {
		return false;
	}

	sx_min = -(int64_t)margin;
	sy_min = -(int64_t)margin;
	sx_max = (int64_t)canvas->view_w + (int64_t)margin;
	sy_max = (int64_t)canvas->view_h + (int64_t)margin;
	if (sx_min >= sx_max || sy_min >= sy_max) {
		return false;
	}

	struct syro_decor_extents dec = effective_decor(node);

	syro_canvas_world_to_screen(canvas, node->wx, node->wy, &win_sx,
	                            &win_sy);
	ox0 = (int64_t)win_sx - (int64_t)dec.left;
	oy0 = (int64_t)win_sy - (int64_t)dec.top;
	ox1 = (int64_t)win_sx + (int64_t)node->width + (int64_t)dec.right;
	oy1 = (int64_t)win_sy + (int64_t)node->height + (int64_t)dec.bottom;

	return ox1 > sx_min && ox0 < sx_max && oy1 > sy_min && oy0 < sy_max;
}

bool
syro_wm_model_title_fits_viewport(const struct syro_win_node *node,
                                  const struct syro_canvas *canvas)
{
	const int64_t pad = 4;
	int32_t win_sx = 0;
	int32_t win_sy = 0;
	uint32_t est_w;
	int64_t x0;
	int64_t x1;
	int64_t y0;
	int64_t y1;

	struct syro_decor_extents dec = effective_decor(node);

	if (node == NULL || canvas == NULL || dec.top == 0 ||
	    canvas->view_w == 0 || canvas->view_h == 0) {
		return false;
	}

	syro_canvas_world_to_screen(canvas, node->wx, node->wy, &win_sx,
	                            &win_sy);
	est_w = node->width > 0 ? node->width : SYRO_DEFAULT_SPAWN_W;

	x0 = (int64_t)win_sx - (int64_t)dec.left;
	x1 = (int64_t)win_sx + (int64_t)est_w + (int64_t)dec.right;
	y0 = (int64_t)win_sy - (int64_t)dec.top;
	y1 = (int64_t)win_sy;

	return x0 >= pad && x1 <= (int64_t)canvas->view_w - pad &&
	       y0 >= pad && y1 <= (int64_t)canvas->view_h - pad;
}

struct syro_win_node *
syro_wm_model_cycle(struct syro_window_model *model, bool forward)
{
	if (model == NULL || model->count == 0 || model->head == NULL) {
		return NULL;
	}

	if (model->count == 1 || model->head == model->tail) {
		model->focused = model->head;
		return model->head;
	}

	if (forward) {
		struct syro_win_node *old_head = model->head;

		model->head = old_head->next;
		model->head->prev = NULL;

		old_head->prev = model->tail;
		old_head->next = NULL;
		model->tail->next = old_head;
		model->tail = old_head;
	} else {
		struct syro_win_node *old_tail = model->tail;

		model->tail = old_tail->prev;
		model->tail->next = NULL;

		old_tail->next = model->head;
		old_tail->prev = NULL;
		model->head->prev = old_tail;
		model->head = old_tail;
	}

	model->focused = model->head;
	return model->head;
}

struct syro_rect
syro_wm_model_outer_rect(const struct syro_win_node *node)
{
	uint32_t w;
	uint32_t h;
	struct syro_rect r = {0.0, 0.0, 0.0, 0.0};

	struct syro_decor_extents dec;

	if (node == NULL) {
		return r;
	}

	dec = effective_decor(node);
	w = node->width > 0 ? node->width : SYRO_DEFAULT_SPAWN_W;
	h = node->height > 0 ? node->height : SYRO_DEFAULT_SPAWN_H;

	r.x = node->wx - (double)dec.left;
	r.y = node->wy - (double)dec.top;
	r.width = (double)w + (double)dec.left + (double)dec.right;
	r.height = (double)h + (double)dec.top + (double)dec.bottom;
	return r;
}

bool
syro_wm_model_is_fully_on_screen(const struct syro_win_node *node,
                                  const struct syro_canvas *canvas)
{
	int32_t win_sx = 0;
	int32_t win_sy = 0;
	uint32_t est_w;
	uint32_t est_h;
	int64_t ox0;
	int64_t oy0;
	int64_t ox1;
	int64_t oy1;

	struct syro_decor_extents dec;

	if (node == NULL || canvas == NULL || canvas->view_w == 0 ||
	    canvas->view_h == 0) {
		return false;
	}

	dec = effective_decor(node);
	syro_canvas_world_to_screen(canvas, node->wx, node->wy, &win_sx,
	                            &win_sy);
	est_w = node->width > 0 ? node->width : SYRO_DEFAULT_SPAWN_W;
	est_h = node->height > 0 ? node->height : SYRO_DEFAULT_SPAWN_H;

	ox0 = (int64_t)win_sx - (int64_t)dec.left;
	oy0 = (int64_t)win_sy - (int64_t)dec.top;
	ox1 = (int64_t)win_sx + (int64_t)est_w + (int64_t)dec.right;
	oy1 = (int64_t)win_sy + (int64_t)est_h + (int64_t)dec.bottom;

	return ox0 >= 0 && oy0 >= 0 && ox1 <= (int64_t)canvas->view_w &&
	       oy1 <= (int64_t)canvas->view_h;
}
