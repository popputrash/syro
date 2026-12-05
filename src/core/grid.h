#ifndef SYRO_GRID_H
#define SYRO_GRID_H

#include <stdbool.h>
#include <stdint.h>

#include "core/canvas.h"

/** Configuration for the infinite-canvas parallax dot grid. */
struct syro_grid_config {
	double base_spacing;       /**< World pixels between dots (default 48). */
	double parallax;           /**< Depth scale in (0, 1] (1.0 = world-locked). */
	double min_screen_spacing; /**< Minimum screen px between dots (default 20). */
	uint32_t major_every;      /**< Major dot interval (0 = disabled, default 4). */
	double origin_margin;      /**< Crosshair radius in px for visibility test. */
	double origin_x;           /**< World X of grid/crosshair anchor (default 0). */
	double origin_y;           /**< World Y of grid/crosshair anchor (default 0). */
};

/** Screen-space layout of visible grid dots and canvas origin crosshair. */
struct syro_grid_layout {
	double world_step;      /**< Effective world-space step (base * 2^k). */
	double screen_step;     /**< Screen-space pixel distance between dots. */
	double first_screen_x;  /**< Screen X of first visible dot column. */
	double first_screen_y;  /**< Screen Y of first visible dot row. */
	int64_t first_index_x;  /**< Integer grid index of first column. */
	int64_t first_index_y;  /**< Integer grid index of first row. */
	uint32_t count_x;       /**< Number of visible dot columns. */
	uint32_t count_y;       /**< Number of visible dot rows. */
	double origin_screen_x; /**< Screen X of world origin (0, 0). */
	double origin_screen_y; /**< Screen Y of world origin (0, 0). */
	bool origin_visible;    /**< True if origin crosshair intersects viewport. */
};

/** Populate cfg with sensible defaults for subtle spatial cueing. */
void syro_grid_config_default(struct syro_grid_config *cfg);

/**
 * Compute visible dot-grid and origin crosshair screen coordinates for canvas.
 * Matches neuswc's center-anchored zoom projection:
 *   screen = (world - cam * parallax - view/2) * zoom + view/2
 * Returns false on invalid inputs or empty viewport.
 */
bool syro_grid_compute(const struct syro_canvas *canvas,
                       const struct syro_grid_config *cfg,
                       struct syro_grid_layout *out);

/** Return true if a signed grid index falls on a major grid division. */
bool syro_grid_is_major(int64_t index, uint32_t major_every);

#endif
