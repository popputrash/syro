#include "core/grid.h"

#include <math.h>
#include <string.h>

#define SYRO_GRID_DEFAULT_SPACING     48.0
#define SYRO_GRID_DEFAULT_PARALLAX    1.0
#define SYRO_GRID_DEFAULT_MIN_SCREEN  20.0
#define SYRO_GRID_DEFAULT_MAJOR_EVERY 4u
#define SYRO_GRID_DEFAULT_ORIGIN_RAD  24.0
#define SYRO_GRID_MAX_AXIS_DOTS       4096u

void
syro_grid_config_default(struct syro_grid_config *cfg)
{
	if (cfg == NULL) {
		return;
	}
	cfg->base_spacing = SYRO_GRID_DEFAULT_SPACING;
	cfg->parallax = SYRO_GRID_DEFAULT_PARALLAX;
	cfg->min_screen_spacing = SYRO_GRID_DEFAULT_MIN_SCREEN;
	cfg->major_every = SYRO_GRID_DEFAULT_MAJOR_EVERY;
	cfg->origin_margin = SYRO_GRID_DEFAULT_ORIGIN_RAD;
	cfg->origin_x = 0.0;
	cfg->origin_y = 0.0;
}

static double
sanitize_positive(double val, double min_val, double fallback)
{
	if (!isfinite(val) || val < min_val) {
		return fallback;
	}
	return val;
}

static double
sanitize_parallax(double parallax)
{
	if (!isfinite(parallax) || parallax <= 0.0) {
		return SYRO_GRID_DEFAULT_PARALLAX;
	}
	if (parallax > 1.0) {
		return 1.0;
	}
	return parallax;
}

static double
world_to_grid_screen(double world, double eff_cam, double half_view,
                     double zoom)
{
	return (world - eff_cam - half_view) * zoom + half_view;
}

bool
syro_grid_compute(const struct syro_canvas *canvas,
                  const struct syro_grid_config *cfg,
                  struct syro_grid_layout *out)
{
	struct syro_grid_config def;
	const struct syro_grid_config *c;
	double zoom;
	double base_spacing;
	double min_screen;
	double parallax;
	double origin_margin;
	double world_step;
	double screen_step;
	double half_w;
	double half_h;
	double eff_cam_x;
	double eff_cam_y;
	double world_min_x;
	double world_max_x;
	double world_min_y;
	double world_max_y;
	int64_t first_x;
	int64_t last_x;
	int64_t first_y;
	int64_t last_y;
	double ox;
	double oy;
	double origin_x;
	double origin_y;

	if (canvas == NULL || out == NULL || canvas->view_w == 0 ||
	    canvas->view_h == 0) {
		return false;
	}

	memset(out, 0, sizeof(*out));

	if (cfg == NULL) {
		syro_grid_config_default(&def);
		c = &def;
	} else {
		c = cfg;
	}

	zoom = (isfinite(canvas->zoom) && canvas->zoom > 0.0) ? canvas->zoom
	                                                      : 1.0;
	base_spacing =
		sanitize_positive(c->base_spacing, 8.0, SYRO_GRID_DEFAULT_SPACING);
	min_screen = sanitize_positive(c->min_screen_spacing, 4.0,
	                               SYRO_GRID_DEFAULT_MIN_SCREEN);
	parallax = sanitize_parallax(c->parallax);
	origin_margin = (isfinite(c->origin_margin) && c->origin_margin >= 0.0)
	                    ? c->origin_margin
	                    : SYRO_GRID_DEFAULT_ORIGIN_RAD;
	origin_x = isfinite(c->origin_x) ? c->origin_x : 0.0;
	origin_y = isfinite(c->origin_y) ? c->origin_y : 0.0;

	/* Double world step until rendered dot spacing stays legible. */
	world_step = base_spacing;
	while (world_step * zoom < min_screen && world_step < 1e9) {
		world_step *= 2.0;
	}
	screen_step = world_step * zoom;

	half_w = (double)canvas->view_w * 0.5;
	half_h = (double)canvas->view_h * 0.5;
	eff_cam_x = canvas->cam_x * parallax;
	eff_cam_y = canvas->cam_y * parallax;

	world_min_x = eff_cam_x + half_w - half_w / zoom;
	world_max_x = eff_cam_x + half_w + half_w / zoom;
	world_min_y = eff_cam_y + half_h - half_h / zoom;
	world_max_y = eff_cam_y + half_h + half_h / zoom;

	first_x = (int64_t)ceil((world_min_x - origin_x) / world_step - 1e-9);
	last_x = (int64_t)floor((world_max_x - origin_x) / world_step + 1e-9);
	first_y = (int64_t)ceil((world_min_y - origin_y) / world_step - 1e-9);
	last_y = (int64_t)floor((world_max_y - origin_y) / world_step + 1e-9);

	out->world_step = world_step;
	out->screen_step = screen_step;
	out->first_index_x = first_x;
	out->first_index_y = first_y;
	out->first_screen_x = world_to_grid_screen(
		origin_x + (double)first_x * world_step, eff_cam_x, half_w,
		zoom);
	out->first_screen_y = world_to_grid_screen(
		origin_y + (double)first_y * world_step, eff_cam_y, half_h,
		zoom);

	if (last_x >= first_x) {
		int64_t span_x = last_x - first_x + 1;
		out->count_x = span_x > (int64_t)SYRO_GRID_MAX_AXIS_DOTS
		                   ? SYRO_GRID_MAX_AXIS_DOTS
		                   : (uint32_t)span_x;
	}
	if (last_y >= first_y) {
		int64_t span_y = last_y - first_y + 1;
		out->count_y = span_y > (int64_t)SYRO_GRID_MAX_AXIS_DOTS
		                   ? SYRO_GRID_MAX_AXIS_DOTS
		                   : (uint32_t)span_y;
	}

	ox = world_to_grid_screen(origin_x, eff_cam_x, half_w, zoom);
	oy = world_to_grid_screen(origin_y, eff_cam_y, half_h, zoom);
	out->origin_screen_x = ox;
	out->origin_screen_y = oy;
	out->origin_visible =
		ox >= -origin_margin &&
		ox <= (double)canvas->view_w + origin_margin &&
		oy >= -origin_margin &&
		oy <= (double)canvas->view_h + origin_margin;

	return true;
}

bool
syro_grid_is_major(int64_t index, uint32_t major_every)
{
	int64_t rem;

	if (major_every == 0) {
		return false;
	}
	rem = index % (int64_t)major_every;
	return rem == 0;
}
