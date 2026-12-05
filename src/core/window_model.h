#ifndef SYRO_WINDOW_MODEL_H
#define SYRO_WINDOW_MODEL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "core/canvas.h"

/** Region of a decorated window hit by a screen-space point. */
enum syro_hit_part {
	SYRO_HIT_NONE = 0,
	SYRO_HIT_CONTENT,
	SYRO_HIT_TITLEBAR,
	SYRO_HIT_BORDER,
};

/** Window model entry stored in front-to-back Z-order. */
struct syro_win_node {
	uint64_t id;
	double wx;
	double wy;
	uint32_t width;
	uint32_t height;
	struct syro_decor_extents decor;
	bool has_saved_pre_max;
	struct syro_rect saved_pre_max_rect;
	bool is_fullscreen;
	struct syro_rect saved_pre_fs_rect;
	void *wm_handle;
	struct syro_win_node *prev;
	struct syro_win_node *next;
};

/** Doubly-linked window list tracking focus, IDs, and spawn cascade state. */
struct syro_window_model {
	struct syro_win_node *head;
	struct syro_win_node *tail;
	struct syro_win_node *focused;
	size_t count;
	uint64_t next_id;
	uint32_t cascade_index;
	uint32_t cascade_step;
};

/** Result returned by screen-space hit-testing against the window model. */
struct syro_hit_result {
	struct syro_win_node *node;
	enum syro_hit_part part;
};

/** Initialize an empty window model with the given cascade step in pixels. */
void syro_wm_model_init(struct syro_window_model *model, uint32_t cascade_step);

/** Free all tracked window nodes and reset model list/focus state. */
void syro_wm_model_destroy(struct syro_window_model *model);

/** Allocate and insert a new window node at head (frontmost Z-order). */
struct syro_win_node *syro_wm_model_add(struct syro_window_model *model,
                                        void *wm_handle, double wx, double wy,
                                        uint32_t width, uint32_t height,
                                        struct syro_decor_extents decor);

/** Remove and free node, updating focus to head if needed; returns new focus. */
struct syro_win_node *syro_wm_model_remove(struct syro_window_model *model,
                                           struct syro_win_node *node);

/** Move node to head (frontmost) and return the number of Z-steps moved. */
size_t syro_wm_model_raise(struct syro_window_model *model,
                           struct syro_win_node *node);

/** Set the currently focused window node (or NULL to clear focus). */
void syro_wm_model_set_focus(struct syro_window_model *model,
                             struct syro_win_node *node);

/** Look up a window node by its opaque platform handle pointer. */
struct syro_win_node *
syro_wm_model_find_by_handle(struct syro_window_model *model,
                             const void *wm_handle);

/** Look up a window node by its stable monotonic model ID. */
struct syro_win_node *
syro_wm_model_find_by_id(struct syro_window_model *model, uint64_t id);

/** Compute world-space outer bounding box across all windows (false if empty). */
bool syro_wm_model_bounds(const struct syro_window_model *model,
                          struct syro_rect *out_bounds);

/** Resync a node's world position (and non-zero size) from screen coords. */
void syro_wm_model_sync_from_screen(struct syro_win_node *node,
                                    const struct syro_canvas *canvas,
                                    int32_t sx, int32_t sy, uint32_t width,
                                    uint32_t height);

/** Compute initial world content coordinates for a newly spawned window. */
void syro_wm_model_compute_spawn_pos(struct syro_window_model *model,
                                     const struct syro_canvas *canvas,
                                     uint32_t width, uint32_t height,
                                     struct syro_decor_extents decor,
                                     const struct syro_win_node *parent,
                                     double *out_wx, double *out_wy);

/** Hit-test screen point (sx, sy) from head to tail against window rects. */
struct syro_hit_result
syro_wm_model_hit_test(const struct syro_window_model *model,
                       const struct syro_canvas *canvas, int32_t sx,
                       int32_t sy);

/** Return true if node's outer decor box intersects the viewport + margin. */
bool syro_wm_model_is_on_screen(const struct syro_win_node *node,
                                const struct syro_canvas *canvas,
                                int32_t margin);

/** Return true if node's titlebar text region fits safely inside the viewport. */
bool syro_wm_model_title_fits_viewport(const struct syro_win_node *node,
                                       const struct syro_canvas *canvas);

/** Rotate window list for Mod+Tab (forward=true) / Mod+Shift+Tab (forward=false)
 *  and return the newly focused head node (or NULL if empty). */
struct syro_win_node *syro_wm_model_cycle(struct syro_window_model *model,
                                          bool forward);

/** Return node's outer decorated bounding rect in world space. */
struct syro_rect syro_wm_model_outer_rect(const struct syro_win_node *node);

/** Return true if node's entire outer decorated rect fits within the viewport. */
bool syro_wm_model_is_fully_on_screen(const struct syro_win_node *node,
                                      const struct syro_canvas *canvas);

#endif
