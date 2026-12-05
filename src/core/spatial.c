#include "core/spatial.h"

#include <float.h>
#include <math.h>
#include <stddef.h>

#define SYRO_DIR_MIN_PRIMARY_PX  0.5
#define SYRO_DIR_CONE_SLOPE      2.0
#define SYRO_DIR_PERP_GAP_WEIGHT 2.5
#define SYRO_DIR_PERP_CTR_WEIGHT 0.35

static double
interval_gap(double a0, double a1, double b0, double b1)
{
	if (a1 < b0) {
		return b0 - a1;
	}
	if (b1 < a0) {
		return a0 - b1;
	}
	return 0.0;
}

static uint32_t
clamp_content_dim(uint32_t outer_dim, uint32_t decor_sum, uint32_t min_dim)
{
	uint32_t content = outer_dim > decor_sum ? (outer_dim - decor_sum) : 0;

	if (content < min_dim) {
		content = min_dim;
	}
	return content;
}

static void
consider_snap(double delta, double threshold_px, double *best_delta,
              double *best_abs, bool *snapped)
{
	double ad = fabs(delta);

	if (ad <= threshold_px && (!*snapped || ad < *best_abs)) {
		*best_delta = delta;
		*best_abs = ad;
		*snapped = true;
	}
}

struct syro_win_node *
syro_spatial_find_neighbor(const struct syro_window_model *model,
                           const struct syro_canvas *canvas,
                           enum syro_direction dir)
{
	struct syro_rect src;
	double src_cx;
	double src_cy;
	struct syro_win_node *best_cone = NULL;
	double best_cone_score = DBL_MAX;
	struct syro_win_node *best_any = NULL;
	double best_any_score = DBL_MAX;

	if (model == NULL || model->count == 0 || model->head == NULL) {
		return NULL;
	}

	if (model->focused != NULL) {
		src = syro_wm_model_outer_rect(model->focused);
		src_cx = src.x + src.width * 0.5;
		src_cy = src.y + src.height * 0.5;
	} else if (canvas != NULL) {
		double z = (isfinite(canvas->zoom) && canvas->zoom > 0.0)
		               ? canvas->zoom
		               : 1.0;
		src_cx = canvas->cam_x + ((double)canvas->view_w / z) * 0.5;
		src_cy = canvas->cam_y + ((double)canvas->view_h / z) * 0.5;
		src = (struct syro_rect){src_cx, src_cy, 0.0, 0.0};
	} else {
		src_cx = 0.0;
		src_cy = 0.0;
		src = (struct syro_rect){0.0, 0.0, 0.0, 0.0};
	}

	for (struct syro_win_node *node = model->head; node != NULL;
	     node = node->next) {
		struct syro_rect cand;
		double cx;
		double cy;
		double dx;
		double dy;
		double primary;
		double perp_center;
		double perp_gap;
		double score;
		bool in_cone;

		if (node == model->focused) {
			continue;
		}

		cand = syro_wm_model_outer_rect(node);
		cx = cand.x + cand.width * 0.5;
		cy = cand.y + cand.height * 0.5;
		dx = cx - src_cx;
		dy = cy - src_cy;

		switch (dir) {
		case SYRO_DIR_LEFT:
			primary = -dx;
			perp_center = fabs(dy);
			perp_gap = interval_gap(src.y, src.y + src.height,
			                        cand.y, cand.y + cand.height);
			break;
		case SYRO_DIR_RIGHT:
			primary = dx;
			perp_center = fabs(dy);
			perp_gap = interval_gap(src.y, src.y + src.height,
			                        cand.y, cand.y + cand.height);
			break;
		case SYRO_DIR_UP:
			primary = -dy;
			perp_center = fabs(dx);
			perp_gap = interval_gap(src.x, src.x + src.width,
			                        cand.x, cand.x + cand.width);
			break;
		case SYRO_DIR_DOWN:
			primary = dy;
			perp_center = fabs(dx);
			perp_gap = interval_gap(src.x, src.x + src.width,
			                        cand.x, cand.x + cand.width);
			break;
		default:
			return NULL;
		}

		if (primary <= SYRO_DIR_MIN_PRIMARY_PX) {
			continue;
		}

		score = primary + SYRO_DIR_PERP_GAP_WEIGHT * perp_gap +
		        SYRO_DIR_PERP_CTR_WEIGHT * perp_center;
		in_cone = (perp_gap == 0.0) ||
		          (perp_center <= primary * SYRO_DIR_CONE_SLOPE);

		if (in_cone && score < best_cone_score) {
			best_cone_score = score;
			best_cone = node;
		}
		if (score < best_any_score) {
			best_any_score = score;
			best_any = node;
		}
	}

	return best_cone != NULL ? best_cone : best_any;
}

void
syro_bookmarks_init(struct syro_bookmarks *bm)
{
	if (bm == NULL) {
		return;
	}

	for (unsigned int i = 0; i < SYRO_BOOKMARK_SLOTS; i++) {
		bm->slots[i].occupied = false;
		bm->slots[i].cam_x = 0.0;
		bm->slots[i].cam_y = 0.0;
		bm->slots[i].zoom = 1.0;
	}
	bm->slots[0].occupied = true;
}

bool
syro_bookmarks_save(struct syro_bookmarks *bm, unsigned int slot, double cam_x,
                    double cam_y, double zoom)
{
	if (bm == NULL || slot == 0 || slot >= SYRO_BOOKMARK_SLOTS) {
		return false;
	}
	if (!isfinite(cam_x) || !isfinite(cam_y)) {
		return false;
	}
	if (!isfinite(zoom) || zoom <= 0.0) {
		zoom = 1.0;
	}

	bm->slots[slot].occupied = true;
	bm->slots[slot].cam_x = cam_x;
	bm->slots[slot].cam_y = cam_y;
	bm->slots[slot].zoom = zoom;
	return true;
}

bool
syro_bookmarks_get(const struct syro_bookmarks *bm, unsigned int slot,
                   double *out_cam_x, double *out_cam_y, double *out_zoom)
{
	if (bm == NULL || slot >= SYRO_BOOKMARK_SLOTS) {
		return false;
	}
	if (slot == 0) {
		if (out_cam_x != NULL) {
			*out_cam_x = 0.0;
		}
		if (out_cam_y != NULL) {
			*out_cam_y = 0.0;
		}
		if (out_zoom != NULL) {
			*out_zoom = 1.0;
		}
		return true;
	}
	if (!bm->slots[slot].occupied) {
		return false;
	}

	if (out_cam_x != NULL) {
		*out_cam_x = bm->slots[slot].cam_x;
	}
	if (out_cam_y != NULL) {
		*out_cam_y = bm->slots[slot].cam_y;
	}
	if (out_zoom != NULL) {
		*out_zoom = bm->slots[slot].zoom;
	}
	return true;
}

bool
syro_bookmarks_clear(struct syro_bookmarks *bm, unsigned int slot)
{
	if (bm == NULL || slot == 0 || slot >= SYRO_BOOKMARK_SLOTS) {
		return false;
	}

	bm->slots[slot].occupied = false;
	bm->slots[slot].cam_x = 0.0;
	bm->slots[slot].cam_y = 0.0;
	bm->slots[slot].zoom = 1.0;
	return true;
}

bool
syro_spatial_compute_arrange(const struct syro_canvas *canvas,
                             const struct syro_win_node *node,
                             enum syro_arrange_action action, uint32_t min_w,
                             uint32_t min_h,
                             struct syro_content_rect *out_rect)
{
	uint32_t vw;
	uint32_t vh;
	uint32_t dec_h;
	uint32_t dec_v;
	uint32_t half_w;
	uint32_t half_h;
	struct syro_content_rect r;

	if (canvas == NULL || node == NULL || out_rect == NULL ||
	    canvas->view_w == 0 || canvas->view_h == 0) {
		return false;
	}

	vw = canvas->view_w;
	vh = canvas->view_h;
	dec_h = node->decor.left + node->decor.right;
	dec_v = node->decor.top + node->decor.bottom;
	half_w = vw / 2;
	half_h = vh / 2;

	switch (action) {
	case SYRO_ARRANGE_CENTER: {
		uint32_t w = node->width >= min_w ? node->width : min_w;
		uint32_t h = node->height >= min_h ? node->height : min_h;
		double outer_w = (double)w + (double)dec_h;
		double outer_h = (double)h + (double)dec_v;

		r.wx = canvas->cam_x + ((double)vw - outer_w) * 0.5 +
		       (double)node->decor.left;
		r.wy = canvas->cam_y + ((double)vh - outer_h) * 0.5 +
		       (double)node->decor.top;
		r.width = w;
		r.height = h;
		break;
	}
	case SYRO_ARRANGE_LEFT_HALF:
		r.wx = canvas->cam_x + (double)node->decor.left;
		r.wy = canvas->cam_y + (double)node->decor.top;
		r.width = clamp_content_dim(half_w, dec_h, min_w);
		r.height = clamp_content_dim(vh, dec_v, min_h);
		break;
	case SYRO_ARRANGE_RIGHT_HALF:
		r.wx = canvas->cam_x + (double)half_w +
		       (double)node->decor.left;
		r.wy = canvas->cam_y + (double)node->decor.top;
		r.width = clamp_content_dim(vw - half_w, dec_h, min_w);
		r.height = clamp_content_dim(vh, dec_v, min_h);
		break;
	case SYRO_ARRANGE_TOP_HALF:
		r.wx = canvas->cam_x + (double)node->decor.left;
		r.wy = canvas->cam_y + (double)node->decor.top;
		r.width = clamp_content_dim(vw, dec_h, min_w);
		r.height = clamp_content_dim(half_h, dec_v, min_h);
		break;
	case SYRO_ARRANGE_BOTTOM_HALF:
		r.wx = canvas->cam_x + (double)node->decor.left;
		r.wy = canvas->cam_y + (double)half_h +
		       (double)node->decor.top;
		r.width = clamp_content_dim(vw, dec_h, min_w);
		r.height = clamp_content_dim(vh - half_h, dec_v, min_h);
		break;
	case SYRO_ARRANGE_MAXIMIZE:
		r.wx = canvas->cam_x + (double)node->decor.left;
		r.wy = canvas->cam_y + (double)node->decor.top;
		r.width = clamp_content_dim(vw, dec_h, min_w);
		r.height = clamp_content_dim(vh, dec_v, min_h);
		break;
	default:
		return false;
	}

	*out_rect = r;
	return true;
}

bool
syro_spatial_toggle_maximize(const struct syro_canvas *canvas,
                             struct syro_win_node *node, uint32_t min_w,
                             uint32_t min_h,
                             struct syro_content_rect *out_rect)
{
	if (canvas == NULL || node == NULL || out_rect == NULL) {
		return false;
	}

	if (node->has_saved_pre_max) {
		uint32_t w = node->saved_pre_max_rect.width >= (double)min_w
		                 ? (uint32_t)lround(node->saved_pre_max_rect.width)
		                 : min_w;
		uint32_t h = node->saved_pre_max_rect.height >= (double)min_h
		                 ? (uint32_t)lround(node->saved_pre_max_rect.height)
		                 : min_h;

		out_rect->wx = node->saved_pre_max_rect.x;
		out_rect->wy = node->saved_pre_max_rect.y;
		out_rect->width = w;
		out_rect->height = h;
		node->has_saved_pre_max = false;
		return true;
	}

	if (!syro_spatial_compute_arrange(canvas, node, SYRO_ARRANGE_MAXIMIZE,
	                                  min_w, min_h, out_rect)) {
		return false;
	}

	node->saved_pre_max_rect.x = node->wx;
	node->saved_pre_max_rect.y = node->wy;
	node->saved_pre_max_rect.width = (double)node->width;
	node->saved_pre_max_rect.height = (double)node->height;
	node->has_saved_pre_max = true;
	return true;
}

struct syro_snap_result
syro_spatial_snap_move(const struct syro_window_model *model,
                       const struct syro_canvas *canvas,
                       const struct syro_win_node *moving, double raw_wx,
                       double raw_wy, double threshold_px)
{
	struct syro_snap_result res = {raw_wx, raw_wy, false, false};
	struct syro_decor_extents dec = {0, 0, 0, 0};
	double m_left;
	double m_right;
	double m_top;
	double m_bottom;
	double best_dx = 0.0;
	double best_dy = 0.0;
	double best_abs_dx = DBL_MAX;
	double best_abs_dy = DBL_MAX;

	if (moving == NULL || !isfinite(raw_wx) || !isfinite(raw_wy) ||
	    !isfinite(threshold_px) || threshold_px <= 0.0) {
		return res;
	}

	if (!moving->is_fullscreen) {
		dec = moving->decor;
	}

	m_left = raw_wx - (double)dec.left;
	m_right = raw_wx + (double)moving->width + (double)dec.right;
	m_top = raw_wy - (double)dec.top;
	m_bottom = raw_wy + (double)moving->height + (double)dec.bottom;

	if (canvas != NULL && canvas->view_w > 0 && canvas->view_h > 0) {
		double vp_left = canvas->cam_x;
		double vp_right = canvas->cam_x + (double)canvas->view_w;
		double vp_top = canvas->cam_y;
		double vp_bottom = canvas->cam_y + (double)canvas->view_h;

		consider_snap(vp_left - m_left, threshold_px, &best_dx,
		              &best_abs_dx, &res.snapped_x);
		consider_snap(vp_right - m_right, threshold_px, &best_dx,
		              &best_abs_dx, &res.snapped_x);
		consider_snap(vp_top - m_top, threshold_px, &best_dy,
		              &best_abs_dy, &res.snapped_y);
		consider_snap(vp_bottom - m_bottom, threshold_px, &best_dy,
		              &best_abs_dy, &res.snapped_y);
	}

	if (model != NULL) {
		for (const struct syro_win_node *other = model->head;
		     other != NULL; other = other->next) {
			struct syro_rect o;
			double o_left;
			double o_right;
			double o_top;
			double o_bottom;

			if (other == moving) {
				continue;
			}

			o = syro_wm_model_outer_rect(other);
			o_left = o.x;
			o_right = o.x + o.width;
			o_top = o.y;
			o_bottom = o.y + o.height;

			if (m_bottom + threshold_px >= o_top &&
			    m_top - threshold_px <= o_bottom) {
				consider_snap(o_right - m_left, threshold_px,
				              &best_dx, &best_abs_dx,
				              &res.snapped_x);
				consider_snap(o_left - m_right, threshold_px,
				              &best_dx, &best_abs_dx,
				              &res.snapped_x);
				consider_snap(o_left - m_left, threshold_px,
				              &best_dx, &best_abs_dx,
				              &res.snapped_x);
				consider_snap(o_right - m_right, threshold_px,
				              &best_dx, &best_abs_dx,
				              &res.snapped_x);
			}

			if (m_right + threshold_px >= o_left &&
			    m_left - threshold_px <= o_right) {
				consider_snap(o_bottom - m_top, threshold_px,
				              &best_dy, &best_abs_dy,
				              &res.snapped_y);
				consider_snap(o_top - m_bottom, threshold_px,
				              &best_dy, &best_abs_dy,
				              &res.snapped_y);
				consider_snap(o_top - m_top, threshold_px,
				              &best_dy, &best_abs_dy,
				              &res.snapped_y);
				consider_snap(o_bottom - m_bottom, threshold_px,
				              &best_dy, &best_abs_dy,
				              &res.snapped_y);
			}
		}
	}

	if (res.snapped_x) {
		res.wx = raw_wx + best_dx;
	}
	if (res.snapped_y) {
		res.wy = raw_wy + best_dy;
	}
	return res;
}
