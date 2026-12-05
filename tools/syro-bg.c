#include <ctype.h>
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <poll.h>
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <wayland-client.h>
#include <wld/wayland.h>
#include <wld/wld.h>

#include "core/canvas.h"
#include "core/core.h"
#include "core/grid.h"
#include "core/ipc_proto.h"
#include "wlr-layer-shell-unstable-v1-client-protocol.h"

#define SYRO_BG_DEFAULT_BG     0xff11151du
#define SYRO_BG_DEFAULT_DOT    0xff283244u
#define SYRO_BG_DEFAULT_MAJOR  0xff3d4d68u
#define SYRO_BG_DEFAULT_ORIGIN 0xff6e9effu
#define SYRO_BG_ORIGIN_ARM     18
#define SYRO_BG_IPC_BUF        2048

struct syro_bg_app {
	struct wl_display *display;
	struct wl_registry *registry;
	struct wl_compositor *compositor;
	struct zwlr_layer_shell_v1 *layer_shell;
	struct wl_surface *surface;
	struct zwlr_layer_surface_v1 *layer_surface;
	struct wl_callback *frame_cb;

	struct wld_context *wld_ctx;
	struct wld_renderer *wld_renderer;
	struct wld_surface *wld_surface;

	uint32_t width;
	uint32_t height;
	bool configured;
	bool dirty;
	bool frame_pending;
	bool running;

	int ipc_fd;
	char ipc_buf[SYRO_BG_IPC_BUF];
	size_t ipc_len;

	struct syro_canvas canvas;
	struct syro_grid_config grid_cfg;
	uint32_t bg_color;
	uint32_t dot_color;
	uint32_t major_color;
	uint32_t origin_color;
};

static volatile sig_atomic_t g_stop = 0;

static void
handle_signal(int sig)
{
	(void)sig;
	g_stop = 1;
}

static void
print_usage(const char *prog)
{
	printf("Usage: %s [options]\n"
	       "\n"
	       "Minimal neuwld parallax dot-grid background companion for syro.\n"
	       "\n"
	       "Options:\n"
	       "  -s, --socket <path>      Override syro IPC socket path (default: $SYRO_SOCKET)\n"
	       "  --spacing <px>           World grid dot spacing in pixels (default: 48)\n"
	       "  --parallax <0.1..1.0>    Parallax factor (1.0 = world-locked, default: 1.0)\n"
	       "  --bg <#RRGGBB>           Background fill color (default: #11151d)\n"
	       "  --dot <#RRGGBB>          Minor dot color (default: #283244)\n"
	       "  --major <#RRGGBB>        Major dot color (default: #3d4d68)\n"
	       "  --origin <#RRGGBB>       Origin (0, 0) crosshair color (default: #6e9eff)\n"
	       "  -h, --help               Show this help and exit\n"
	       "  -v, --version            Show version and exit\n",
	       prog);
}

static bool
parse_color_arg(const char *s, uint32_t *out)
{
	char *end = NULL;
	unsigned long val;
	size_t len;

	if (s == NULL || out == NULL) {
		return false;
	}
	if (s[0] == '#') {
		s++;
	} else if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) {
		s += 2;
	}
	len = strlen(s);
	if (len != 6 && len != 8) {
		return false;
	}
	for (size_t i = 0; i < len; i++) {
		if (!isxdigit((unsigned char)s[i])) {
			return false;
		}
	}
	errno = 0;
	val = strtoul(s, &end, 16);
	if (errno != 0 || end == s || *end != '\0') {
		return false;
	}
	*out = 0xff000000u | ((uint32_t)val & 0x00ffffffu);
	return true;
}

static bool
parse_double_arg(const char *s, double min_v, double max_v, double *out)
{
	char *end = NULL;
	double v;

	if (s == NULL || s[0] == '\0' || out == NULL) {
		return false;
	}
	errno = 0;
	v = strtod(s, &end);
	if (errno != 0 || end == s || *end != '\0' || !isfinite(v) ||
	    v < min_v || v > max_v) {
		return false;
	}
	*out = v;
	return true;
}

static void render_frame(struct syro_bg_app *app);

static void
frame_done(void *data, struct wl_callback *cb, uint32_t time)
{
	struct syro_bg_app *app = data;

	(void)time;
	if (app->frame_cb == cb) {
		app->frame_cb = NULL;
	}
	wl_callback_destroy(cb);
	app->frame_pending = false;

	if (app->dirty && app->running) {
		render_frame(app);
	}
}

static const struct wl_callback_listener frame_listener = {
	.done = frame_done,
};

static bool
ensure_wld_surface(struct syro_bg_app *app, uint32_t width, uint32_t height)
{
	if (app->wld_surface != NULL && app->width == width &&
	    app->height == height) {
		return true;
	}

	if (app->wld_surface != NULL) {
		wld_destroy_surface(app->wld_surface);
		app->wld_surface = NULL;
	}

	app->wld_surface = wld_wayland_create_surface(
		app->wld_ctx, width, height, WLD_FORMAT_XRGB8888, 0,
		app->surface);
	if (app->wld_surface == NULL) {
		fprintf(stderr, "syro-bg: wld_wayland_create_surface failed\n");
		return false;
	}

	app->width = width;
	app->height = height;
	syro_canvas_set_viewport(&app->canvas, width, height);
	/* Anchor the home origin crosshair at the center of the cam=(0,0) screen. */
	app->grid_cfg.origin_x = (double)width * 0.5;
	app->grid_cfg.origin_y = (double)height * 0.5;
	return true;
}

static void
draw_clipped_rect(struct wld_renderer *renderer, uint32_t color, int32_t x,
                  int32_t y, int32_t w, int32_t h, uint32_t max_w,
                  uint32_t max_h)
{
	int32_t x1 = x;
	int32_t y1 = y;
	int32_t x2 = x + w;
	int32_t y2 = y + h;

	if (w <= 0 || h <= 0 || max_w == 0 || max_h == 0) {
		return;
	}
	if (x1 < 0) {
		x1 = 0;
	}
	if (y1 < 0) {
		y1 = 0;
	}
	if (x2 > (int32_t)max_w) {
		x2 = (int32_t)max_w;
	}
	if (y2 > (int32_t)max_h) {
		y2 = (int32_t)max_h;
	}
	if (x2 <= x1 || y2 <= y1) {
		return;
	}

	wld_fill_rectangle(renderer, color, x1, y1, (uint32_t)(x2 - x1),
	                   (uint32_t)(y2 - y1));
}

static void
render_frame(struct syro_bg_app *app)
{
	struct syro_canvas draw_canvas;
	struct syro_grid_layout layout;

	if (app == NULL || !app->configured || app->wld_surface == NULL ||
	    app->wld_renderer == NULL || app->width == 0 || app->height == 0) {
		return;
	}
	if (app->frame_pending) {
		app->dirty = true;
		return;
	}

	if (!wld_set_target_surface(app->wld_renderer, app->wld_surface)) {
		return;
	}

	wld_fill_rectangle(app->wld_renderer, app->bg_color, 0, 0, app->width,
	                   app->height);

	/*
	 * neuswc keeps STACK_LAYER_BACKGROUND full-screen unscaled during zoom,
	 * so syro_grid_compute() projects dots directly using live camera zoom.
	 */
	draw_canvas = app->canvas;
	draw_canvas.view_w = app->width;
	draw_canvas.view_h = app->height;

	if (syro_grid_compute(&draw_canvas, &app->grid_cfg, &layout)) {
		for (uint32_t iy = 0; iy < layout.count_y; iy++) {
			int64_t gy = layout.first_index_y + (int64_t)iy;
			int32_t py = (int32_t)lround(
				layout.first_screen_y +
				(double)iy * layout.screen_step);
			bool maj_y =
				syro_grid_is_major(gy, app->grid_cfg.major_every);

			if (py < -2 || py >= (int32_t)app->height + 2) {
				continue;
			}

			for (uint32_t ix = 0; ix < layout.count_x; ix++) {
				int64_t gx = layout.first_index_x + (int64_t)ix;
				int32_t px = (int32_t)lround(
					layout.first_screen_x +
					(double)ix * layout.screen_step);
				bool major = maj_y &&
				             syro_grid_is_major(
					             gx,
					             app->grid_cfg.major_every);

				if (px < -2 || px >= (int32_t)app->width + 2) {
					continue;
				}
				if (major) {
					draw_clipped_rect(
						app->wld_renderer,
						app->major_color, px - 1,
						py - 1, 3, 3, app->width,
						app->height);
				} else {
					draw_clipped_rect(
						app->wld_renderer,
						app->dot_color, px, py, 2, 2,
						app->width, app->height);
				}
			}
		}

		if (layout.origin_visible) {
			int32_t ox = (int32_t)lround(layout.origin_screen_x);
			int32_t oy = (int32_t)lround(layout.origin_screen_y);

			/* Crosshair arms (clipped to surface bounds). */
			draw_clipped_rect(app->wld_renderer, app->origin_color,
			                  ox - SYRO_BG_ORIGIN_ARM, oy,
			                  SYRO_BG_ORIGIN_ARM - 3, 1, app->width,
			                  app->height);
			draw_clipped_rect(app->wld_renderer, app->origin_color,
			                  ox + 4, oy, SYRO_BG_ORIGIN_ARM - 3, 1,
			                  app->width, app->height);
			draw_clipped_rect(app->wld_renderer, app->origin_color,
			                  ox, oy - SYRO_BG_ORIGIN_ARM, 1,
			                  SYRO_BG_ORIGIN_ARM - 3, app->width,
			                  app->height);
			draw_clipped_rect(app->wld_renderer, app->origin_color,
			                  ox, oy + 4, 1, SYRO_BG_ORIGIN_ARM - 3,
			                  app->width, app->height);
			/* 5x5 hollow origin square. */
			draw_clipped_rect(app->wld_renderer, app->origin_color,
			                  ox - 2, oy - 2, 5, 1, app->width,
			                  app->height);
			draw_clipped_rect(app->wld_renderer, app->origin_color,
			                  ox - 2, oy + 2, 5, 1, app->width,
			                  app->height);
			draw_clipped_rect(app->wld_renderer, app->origin_color,
			                  ox - 2, oy - 1, 1, 3, app->width,
			                  app->height);
			draw_clipped_rect(app->wld_renderer, app->origin_color,
			                  ox + 2, oy - 1, 1, 3, app->width,
			                  app->height);
		}
	}

	wld_flush(app->wld_renderer);

	app->frame_cb = wl_surface_frame(app->surface);
	if (app->frame_cb != NULL) {
		wl_callback_add_listener(app->frame_cb, &frame_listener, app);
		app->frame_pending = true;
	}
	wl_surface_damage(app->surface, 0, 0, (int32_t)app->width,
	                  (int32_t)app->height);
	app->dirty = false;
	(void)wld_swap(app->wld_surface);
}

static void
layer_surface_configure(void *data, struct zwlr_layer_surface_v1 *layer_surface,
                        uint32_t serial, uint32_t width, uint32_t height)
{
	struct syro_bg_app *app = data;

	zwlr_layer_surface_v1_ack_configure(layer_surface, serial);
	if (width == 0 || height == 0) {
		return;
	}
	if (!ensure_wld_surface(app, width, height)) {
		return;
	}
	app->configured = true;
	app->dirty = true;
	render_frame(app);
}

static void
layer_surface_closed(void *data, struct zwlr_layer_surface_v1 *layer_surface)
{
	struct syro_bg_app *app = data;

	(void)layer_surface;
	app->running = false;
}

static const struct zwlr_layer_surface_v1_listener layer_surface_listener = {
	.configure = layer_surface_configure,
	.closed = layer_surface_closed,
};

static void
registry_global(void *data, struct wl_registry *registry, uint32_t name,
                const char *interface, uint32_t version)
{
	struct syro_bg_app *app = data;

	if (strcmp(interface, wl_compositor_interface.name) == 0) {
		uint32_t v = version < 4 ? version : 4;
		app->compositor =
			wl_registry_bind(registry, name,
			                 &wl_compositor_interface, v);
	} else if (strcmp(interface, zwlr_layer_shell_v1_interface.name) == 0) {
		uint32_t v = version < 4 ? version : 4;
		app->layer_shell =
			wl_registry_bind(registry, name,
			                 &zwlr_layer_shell_v1_interface, v);
	}
}

static void
registry_global_remove(void *data, struct wl_registry *registry, uint32_t name)
{
	(void)data;
	(void)registry;
	(void)name;
}

static const struct wl_registry_listener registry_listener = {
	.global = registry_global,
	.global_remove = registry_global_remove,
};

static bool
resolve_ipc_path(const char *cli_path, char *out_buf, size_t out_size)
{
	const char *env_sock;
	const char *wl_disp;

	if (cli_path != NULL && cli_path[0] != '\0') {
		int n = snprintf(out_buf, out_size, "%s", cli_path);
		return n > 0 && (size_t)n < out_size;
	}
	env_sock = getenv("SYRO_SOCKET");
	if (env_sock != NULL && env_sock[0] != '\0') {
		int n = snprintf(out_buf, out_size, "%s", env_sock);
		return n > 0 && (size_t)n < out_size;
	}
	wl_disp = getenv("WAYLAND_DISPLAY");
	if (wl_disp != NULL && wl_disp[0] != '\0') {
		return syro_ipc_socket_path(getenv("XDG_RUNTIME_DIR"), wl_disp,
		                            out_buf, out_size);
	}
	return false;
}

static int
connect_and_subscribe_ipc(const char *sock_path)
{
	struct sockaddr_un addr;
	static const char sub_cmd[] = "subscribe camera\n";
	size_t off = 0;
	int fd;
	int flags;

	if (sock_path == NULL || sock_path[0] == '\0' ||
	    strlen(sock_path) >= sizeof(addr.sun_path)) {
		return -1;
	}

	fd = socket(AF_UNIX, SOCK_STREAM, 0);
	if (fd < 0) {
		return -1;
	}

	flags = fcntl(fd, F_GETFD, 0);
	if (flags >= 0) {
		(void)fcntl(fd, F_SETFD, flags | FD_CLOEXEC);
	}

	memset(&addr, 0, sizeof(addr));
	addr.sun_family = AF_UNIX;
	strcpy(addr.sun_path, sock_path);

	if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
		close(fd);
		return -1;
	}

	while (off < sizeof(sub_cmd) - 1) {
		ssize_t n = write(fd, sub_cmd + off,
		                  (sizeof(sub_cmd) - 1) - off);
		if (n > 0) {
			off += (size_t)n;
		} else if (n < 0 && errno == EINTR) {
			continue;
		} else {
			close(fd);
			return -1;
		}
	}

	flags = fcntl(fd, F_GETFL, 0);
	if (flags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0) {
		close(fd);
		return -1;
	}
	return fd;
}

static void
handle_ipc_readable(struct syro_bg_app *app)
{
	bool updated = false;

	for (;;) {
		ssize_t n;

		if (app->ipc_len >= sizeof(app->ipc_buf) - 1) {
			app->ipc_len = 0;
		}

		n = read(app->ipc_fd, app->ipc_buf + app->ipc_len,
		         sizeof(app->ipc_buf) - 1 - app->ipc_len);
		if (n > 0) {
			char *nl;

			app->ipc_len += (size_t)n;
			app->ipc_buf[app->ipc_len] = '\0';

			while ((nl = strchr(app->ipc_buf, '\n')) != NULL) {
				size_t line_len = (size_t)(nl - app->ipc_buf);
				size_t rem;
				double cx = 0.0;
				double cy = 0.0;
				double z = 1.0;
				uint32_t vw = 0;
				uint32_t vh = 0;
				bool ov = false;

				*nl = '\0';
				if (syro_ipc_parse_camera_event(
					    app->ipc_buf, &cx, &cy, &z, &vw,
					    &vh, &ov)) {
					app->canvas.cam_x = cx;
					app->canvas.cam_y = cy;
					app->canvas.zoom = z;
					updated = true;
				}

				rem = app->ipc_len - (line_len + 1);
				if (rem > 0) {
					memmove(app->ipc_buf, nl + 1, rem);
				}
				app->ipc_len = rem;
				app->ipc_buf[app->ipc_len] = '\0';
			}
		} else if (n == 0) {
			close(app->ipc_fd);
			app->ipc_fd = -1;
			break;
		} else if (errno == EINTR) {
			continue;
		} else if (errno == EAGAIN || errno == EWOULDBLOCK) {
			break;
		} else {
			close(app->ipc_fd);
			app->ipc_fd = -1;
			break;
		}
	}

	if (updated) {
		app->dirty = true;
		render_frame(app);
	}
}

static void
cleanup_app(struct syro_bg_app *app)
{
	if (app->ipc_fd >= 0) {
		close(app->ipc_fd);
		app->ipc_fd = -1;
	}
	if (app->frame_cb != NULL) {
		wl_callback_destroy(app->frame_cb);
		app->frame_cb = NULL;
	}
	if (app->wld_surface != NULL) {
		wld_destroy_surface(app->wld_surface);
		app->wld_surface = NULL;
	}
	if (app->wld_renderer != NULL) {
		wld_destroy_renderer(app->wld_renderer);
		app->wld_renderer = NULL;
	}
	if (app->wld_ctx != NULL) {
		wld_destroy_context(app->wld_ctx);
		app->wld_ctx = NULL;
	}
	if (app->layer_surface != NULL) {
		zwlr_layer_surface_v1_destroy(app->layer_surface);
		app->layer_surface = NULL;
	}
	if (app->surface != NULL) {
		wl_surface_destroy(app->surface);
		app->surface = NULL;
	}
	if (app->layer_shell != NULL) {
		zwlr_layer_shell_v1_destroy(app->layer_shell);
		app->layer_shell = NULL;
	}
	if (app->compositor != NULL) {
		wl_compositor_destroy(app->compositor);
		app->compositor = NULL;
	}
	if (app->registry != NULL) {
		wl_registry_destroy(app->registry);
		app->registry = NULL;
	}
	if (app->display != NULL) {
		wl_display_disconnect(app->display);
		app->display = NULL;
	}
}

int
main(int argc, char *argv[])
{
	struct syro_bg_app app;
	const char *cli_socket = NULL;
	char sock_path[512];
	struct wl_region *empty_region;
	int exit_code = 1;

	memset(&app, 0, sizeof(app));
	app.ipc_fd = -1;
	app.running = true;
	syro_canvas_init(&app.canvas, 1920, 1080);
	syro_grid_config_default(&app.grid_cfg);
	app.bg_color = SYRO_BG_DEFAULT_BG;
	app.dot_color = SYRO_BG_DEFAULT_DOT;
	app.major_color = SYRO_BG_DEFAULT_MAJOR;
	app.origin_color = SYRO_BG_DEFAULT_ORIGIN;

	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "-h") == 0 ||
		    strcmp(argv[i], "--help") == 0) {
			print_usage(argv[0]);
			return 0;
		}
		if (strcmp(argv[i], "-v") == 0 ||
		    strcmp(argv[i], "--version") == 0) {
			printf("syro-bg %s\n", syro_core_version());
			return 0;
		}
		if ((strcmp(argv[i], "-s") == 0 ||
		     strcmp(argv[i], "--socket") == 0) &&
		    i + 1 < argc) {
			cli_socket = argv[++i];
			continue;
		}
		if (strcmp(argv[i], "--spacing") == 0 && i + 1 < argc) {
			if (!parse_double_arg(argv[++i], 8.0, 512.0,
			                      &app.grid_cfg.base_spacing)) {
				fprintf(stderr, "syro-bg: invalid --spacing\n");
				return 1;
			}
			continue;
		}
		if (strcmp(argv[i], "--parallax") == 0 && i + 1 < argc) {
			if (!parse_double_arg(argv[++i], 0.1, 1.0,
			                      &app.grid_cfg.parallax)) {
				fprintf(stderr,
				        "syro-bg: invalid --parallax (expected 0.1..1.0)\n");
				return 1;
			}
			continue;
		}
		if (strcmp(argv[i], "--bg") == 0 && i + 1 < argc) {
			if (!parse_color_arg(argv[++i], &app.bg_color)) {
				fprintf(stderr, "syro-bg: invalid --bg color\n");
				return 1;
			}
			continue;
		}
		if (strcmp(argv[i], "--dot") == 0 && i + 1 < argc) {
			if (!parse_color_arg(argv[++i], &app.dot_color)) {
				fprintf(stderr,
				        "syro-bg: invalid --dot color\n");
				return 1;
			}
			continue;
		}
		if (strcmp(argv[i], "--major") == 0 && i + 1 < argc) {
			if (!parse_color_arg(argv[++i], &app.major_color)) {
				fprintf(stderr,
				        "syro-bg: invalid --major color\n");
				return 1;
			}
			continue;
		}
		if (strcmp(argv[i], "--origin") == 0 && i + 1 < argc) {
			if (!parse_color_arg(argv[++i], &app.origin_color)) {
				fprintf(stderr,
				        "syro-bg: invalid --origin color\n");
				return 1;
			}
			continue;
		}
		fprintf(stderr, "syro-bg: unknown or incomplete option '%s'\n",
		        argv[i]);
		print_usage(argv[0]);
		return 1;
	}

	signal(SIGPIPE, SIG_IGN);
	signal(SIGINT, handle_signal);
	signal(SIGTERM, handle_signal);

	app.display = wl_display_connect(NULL);
	if (app.display == NULL) {
		fprintf(stderr,
		        "syro-bg: failed to connect to Wayland display\n");
		goto out;
	}

	app.registry = wl_display_get_registry(app.display);
	if (app.registry == NULL) {
		fprintf(stderr, "syro-bg: wl_display_get_registry failed\n");
		goto out;
	}
	wl_registry_add_listener(app.registry, &registry_listener, &app);
	if (wl_display_roundtrip(app.display) < 0) {
		fprintf(stderr, "syro-bg: initial Wayland roundtrip failed\n");
		goto out;
	}

	if (app.compositor == NULL || app.layer_shell == NULL) {
		fprintf(stderr,
		        "syro-bg: compositor missing wl_compositor or zwlr_layer_shell_v1\n");
		goto out;
	}

	app.wld_ctx = wld_wayland_create_context(app.display, WLD_SHM, WLD_NONE);
	if (app.wld_ctx == NULL) {
		fprintf(stderr, "syro-bg: wld_wayland_create_context failed\n");
		goto out;
	}
	app.wld_renderer = wld_create_renderer(app.wld_ctx);
	if (app.wld_renderer == NULL) {
		fprintf(stderr, "syro-bg: wld_create_renderer failed\n");
		goto out;
	}

	app.surface = wl_compositor_create_surface(app.compositor);
	if (app.surface == NULL) {
		fprintf(stderr, "syro-bg: wl_compositor_create_surface failed\n");
		goto out;
	}

	/* Empty input region so background never intercepts clicks or scrolls. */
	empty_region = wl_compositor_create_region(app.compositor);
	if (empty_region != NULL) {
		wl_surface_set_input_region(app.surface, empty_region);
		wl_region_destroy(empty_region);
	}

	app.layer_surface = zwlr_layer_shell_v1_get_layer_surface(
		app.layer_shell, app.surface, NULL,
		ZWLR_LAYER_SHELL_V1_LAYER_BACKGROUND, "syro-bg");
	if (app.layer_surface == NULL) {
		fprintf(stderr, "syro-bg: get_layer_surface failed\n");
		goto out;
	}

	zwlr_layer_surface_v1_set_anchor(
		app.layer_surface,
		ZWLR_LAYER_SURFACE_V1_ANCHOR_TOP |
			ZWLR_LAYER_SURFACE_V1_ANCHOR_BOTTOM |
			ZWLR_LAYER_SURFACE_V1_ANCHOR_LEFT |
			ZWLR_LAYER_SURFACE_V1_ANCHOR_RIGHT);
	zwlr_layer_surface_v1_set_exclusive_zone(app.layer_surface, -1);
	zwlr_layer_surface_v1_set_keyboard_interactivity(
		app.layer_surface,
		ZWLR_LAYER_SURFACE_V1_KEYBOARD_INTERACTIVITY_NONE);
	zwlr_layer_surface_v1_set_size(app.layer_surface, 0, 0);
	zwlr_layer_surface_v1_add_listener(app.layer_surface,
	                                   &layer_surface_listener, &app);
	wl_surface_commit(app.surface);

	if (resolve_ipc_path(cli_socket, sock_path, sizeof(sock_path))) {
		app.ipc_fd = connect_and_subscribe_ipc(sock_path);
		if (app.ipc_fd < 0) {
			fprintf(stderr,
			        "syro-bg: warning: could not subscribe to %s (static grid)\n",
			        sock_path);
		}
	}

	while (app.running && !g_stop) {
		struct pollfd fds[2];
		nfds_t nfds = 1;
		int rc;

		while (wl_display_prepare_read(app.display) != 0) {
			if (wl_display_dispatch_pending(app.display) < 0) {
				app.running = false;
				goto loop_done;
			}
		}
		if (!app.running || g_stop) {
			wl_display_cancel_read(app.display);
			break;
		}

		if (wl_display_flush(app.display) < 0 && errno != EAGAIN) {
			wl_display_cancel_read(app.display);
			break;
		}

		fds[0].fd = wl_display_get_fd(app.display);
		fds[0].events = POLLIN;
		fds[0].revents = 0;
		if (app.ipc_fd >= 0) {
			fds[1].fd = app.ipc_fd;
			fds[1].events = POLLIN;
			fds[1].revents = 0;
			nfds = 2;
		}

		rc = poll(fds, nfds, -1);
		if (rc < 0) {
			wl_display_cancel_read(app.display);
			if (errno == EINTR) {
				continue;
			}
			break;
		}

		if ((fds[0].revents & POLLIN) != 0) {
			if (wl_display_read_events(app.display) < 0) {
				break;
			}
			if (wl_display_dispatch_pending(app.display) < 0) {
				break;
			}
		} else {
			wl_display_cancel_read(app.display);
		}

		if ((fds[0].revents & (POLLERR | POLLHUP)) != 0) {
			break;
		}

		if (nfds == 2 &&
		    (fds[1].revents & (POLLIN | POLLERR | POLLHUP)) != 0) {
			handle_ipc_readable(&app);
		}
	}

loop_done:
	exit_code = 0;

out:
	cleanup_app(&app);
	return exit_code;
}
