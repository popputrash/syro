#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>

#include "core/core.h"
#include "wm/wm.h"

static struct syro_wm wm;

static void
print_usage(const char *prog)
{
	printf("Usage: %s [options]\n"
	       "\n"
	       "Minimal infinite-canvas Wayland window manager (Milestone 6).\n"
	       "Must be launched on a TTY via swc-launch.\n"
	       "\n"
	       "Options:\n"
	       "  -c, --config <path>            Load config file (default: ~/.config/syro/syro.conf)\n"
	       "  -h, --help                     Show this help and exit\n"
	       "  -v, --version                  Show version and exit\n"
	       "\n"
	       "Default bindings:\n"
	       "  Mod + Return                   Spawn terminal\n"
	       "  Mod + q                        Close focused window\n"
	       "  Mod + Shift + r                Reload config (also SIGHUP / syroctl reload)\n"
	       "  Mod + Shift + e                Quit compositor\n"
	       "  Mod + Space / Mod + o          Toggle zoom-out overview (Esc cancels)\n"
	       "  Mod + = / - / BackSpace        Zoom in / zoom out / reset zoom\n"
	       "  Mod + Tab / Shift + Tab        Cycle windows (eased jump if off-screen)\n"
	       "  Mod + Arrows/HJKL              2D directional focus (eased jump if off-screen)\n"
	       "  Mod + 1..9 / Shift + 1..9      Jump to / save spatial bookmark\n"
	       "  Mod + 0                        Eased jump to canvas origin (0, 0)\n"
	       "  Mod + c / m / f                Center / toggle maximize / toggle fullscreen\n"
	       "  Mod + Shift + Arrows/HJKL      Snap focused window to viewport half\n"
	       "  Mod + Ctrl + Arrows/HJKL       Pan canvas\n"
	       "  Mod + Alt + Arrows/HJKL        Resize focused window\n"
	       "  Mod + Alt+Shift + Arrows/HJKL  Move focused window (magnetic snap)\n"
	       "  Mod + 2-finger scroll          Pan canvas anywhere\n"
	       "  2-finger scroll                Pan on empty canvas, scroll in windows\n"
	       "  Left-click                     Focus, raise, or drag titlebar\n"
	       "  Mod + Left-Drag                Move window (live magnetic snap)\n"
	       "  Mod + Shift + Left-Drag        Resize window\n"
	       "  Mod + Right-Drag               Resize window\n",
	       prog);
}

static void
log_config_warn(size_t line_num, const char *message, void *user_data)
{
	const char *path = user_data;

	fprintf(stderr, "syro: %s:%zu: %s\n", path != NULL ? path : "syro.conf",
	        line_num, message);
}

static bool
load_config_into(struct syro_wm *w, struct syro_config *dst)
{
	if (w->config_path[0] == '\0') {
		return false;
	}
	return syro_config_load_file(dst, w->config_path, log_config_warn,
	                             w->config_path);
}

bool
syro_wm_reload_config(struct syro_wm *w)
{
	struct syro_config next_cfg;
	bool loaded;

	if (w == NULL) {
		return false;
	}

	syro_config_default(&next_cfg);
	loaded = load_config_into(w, &next_cfg);
	if (!loaded && w->config_path_explicit) {
		fprintf(stderr,
		        "syro: failed to reload %s (keeping active config)\n",
		        w->config_path);
		return false;
	}

	w->cfg = next_cfg;
	w->scroll_latch.timeout_ms = w->cfg.scroll_latch_ms;
	syro_anim_apply_config(w);
	syro_view_apply_config(w);
	syro_input_unregister_bindings(w);
	if (!syro_input_register_bindings(w)) {
		fprintf(stderr,
		        "syro: warning: some bindings failed to register on reload\n");
	}
	fprintf(stderr, "syro: config reloaded (%s)\n",
	        loaded ? w->config_path : "defaults");
	return loaded;
}

static void
update_viewport_from_screen(struct syro_screen *scr)
{
	uint32_t w;
	uint32_t h;

	if (scr == NULL || scr->swc == NULL) {
		return;
	}

	if (scr->swc->usable_geometry.width > 0 &&
	    scr->swc->usable_geometry.height > 0) {
		w = scr->swc->usable_geometry.width;
		h = scr->swc->usable_geometry.height;
	} else {
		w = scr->swc->geometry.width;
		h = scr->swc->geometry.height;
	}

	if (w > 0 && h > 0) {
		syro_canvas_set_viewport(&wm.canvas, w, h);
		syro_view_sync_all(&wm);
	}
}

static void
screen_destroy(void *data)
{
	struct syro_screen *scr = data;

	wl_list_remove(&scr->link);
	if (wm.primary_screen == scr) {
		if (!wl_list_empty(&wm.screens)) {
			struct syro_screen *next = NULL;
			next = wl_container_of(wm.screens.next, next, link);
			wm.primary_screen = next;
			update_viewport_from_screen(next);
			fprintf(stderr,
			        "syro: primary screen promoted (%ux%u)\n",
			        next->swc->geometry.width,
			        next->swc->geometry.height);
		} else {
			wm.primary_screen = NULL;
			fprintf(stderr, "syro: primary screen destroyed\n");
		}
	}
	free(scr);
}

static void
screen_geometry_changed(void *data)
{
	struct syro_screen *scr = data;

	if (scr == wm.primary_screen) {
		update_viewport_from_screen(scr);
		fprintf(stderr, "syro: primary screen geometry %ux%u+%d+%d\n",
		        scr->swc->geometry.width, scr->swc->geometry.height,
		        scr->swc->geometry.x, scr->swc->geometry.y);
	}
}

static void
screen_usable_geometry_changed(void *data)
{
	struct syro_screen *scr = data;

	if (scr == wm.primary_screen) {
		update_viewport_from_screen(scr);
		fprintf(stderr,
		        "syro: primary usable geometry %ux%u+%d+%d\n",
		        scr->swc->usable_geometry.width,
		        scr->swc->usable_geometry.height,
		        scr->swc->usable_geometry.x,
		        scr->swc->usable_geometry.y);
	}
}

static void
screen_entered(void *data)
{
	(void)data;
}

static const struct swc_screen_handler screen_handler = {
	.destroy = screen_destroy,
	.geometry_changed = screen_geometry_changed,
	.usable_geometry_changed = screen_usable_geometry_changed,
	.entered = screen_entered,
};

static void
new_screen(struct swc_screen *swc_scr)
{
	struct syro_screen *scr = calloc(1, sizeof(*scr));

	if (scr == NULL) {
		fprintf(stderr, "syro: failed to allocate screen wrapper\n");
		return;
	}

	scr->swc = swc_scr;
	wl_list_insert(wm.screens.prev, &scr->link);
	swc_screen_set_handler(swc_scr, &screen_handler, scr);

	if (wm.primary_screen == NULL) {
		wm.primary_screen = scr;
		update_viewport_from_screen(scr);
		fprintf(stderr, "syro: primary screen %ux%u+%d+%d\n",
		        swc_scr->geometry.width, swc_scr->geometry.height,
		        swc_scr->geometry.x, swc_scr->geometry.y);
	} else {
		fprintf(stderr,
		        "syro: secondary screen %ux%u+%d+%d ignored\n",
		        swc_scr->geometry.width, swc_scr->geometry.height,
		        swc_scr->geometry.x, swc_scr->geometry.y);
	}
}

static void
handle_new_window(struct swc_window *swc_win)
{
	syro_view_new(&wm, swc_win);
}

static void
handle_new_device(struct libinput_device *device)
{
	syro_input_configure_device(&wm, device);
}

static void
handle_activate(void)
{
	fprintf(stderr, "syro: session activated\n");
}

static void
handle_deactivate(void)
{
	fprintf(stderr, "syro: session deactivated\n");
}

static const struct swc_manager swc_manager = {
	.new_screen = new_screen,
	.new_window = handle_new_window,
	.new_device = handle_new_device,
	.activate = handle_activate,
	.deactivate = handle_deactivate,
};

static int
handle_term_signal(int signal_number, void *data)
{
	(void)signal_number;
	(void)data;

	wl_display_terminate(wm.display);
	return 0;
}

static int
handle_sighup(int signal_number, void *data)
{
	(void)signal_number;
	(void)data;

	(void)syro_wm_reload_config(&wm);
	return 0;
}

static int
handle_sigchld(int signal_number, void *data)
{
	(void)signal_number;
	(void)data;

	while (waitpid(-1, NULL, WNOHANG) > 0) {
	}
	return 0;
}

static void
cleanup_screens(void)
{
	while (!wl_list_empty(&wm.screens)) {
		struct syro_screen *scr = NULL;
		scr = wl_container_of(wm.screens.next, scr, link);
		wl_list_remove(&scr->link);
		free(scr);
	}
	wm.primary_screen = NULL;
}

int
main(int argc, char *argv[])
{
	const char *socket_name = NULL;
	const char *cli_config = NULL;
	bool swc_ready = false;
	int exit_code = 1;

	for (int i = 1; i < argc; i++) {
		if (strcmp(argv[i], "-v") == 0 ||
		    strcmp(argv[i], "--version") == 0) {
			printf("syro %s\n", syro_core_version());
			return 0;
		}
		if (strcmp(argv[i], "-h") == 0 ||
		    strcmp(argv[i], "--help") == 0) {
			print_usage(argv[0]);
			return 0;
		}
		if (strcmp(argv[i], "-c") == 0 ||
		    strcmp(argv[i], "--config") == 0) {
			if (i + 1 >= argc) {
				fprintf(stderr,
				        "syro: %s requires a file path\n",
				        argv[i]);
				return 1;
			}
			cli_config = argv[++i];
			continue;
		}
		fprintf(stderr, "syro: unknown option '%s'\n", argv[i]);
		print_usage(argv[0]);
		return 1;
	}

	signal(SIGPIPE, SIG_IGN);
	wl_list_init(&wm.screens);
	wm.ipc_fd = -1;

	syro_config_default(&wm.cfg);
	if (cli_config != NULL) {
		if (snprintf(wm.config_path, sizeof(wm.config_path), "%s",
		             cli_config) >= (int)sizeof(wm.config_path)) {
			fprintf(stderr, "syro: config path too long\n");
			return 1;
		}
		wm.config_path_explicit = true;
	} else {
		(void)syro_config_default_path(getenv("XDG_CONFIG_HOME"),
		                               getenv("HOME"), wm.config_path,
		                               sizeof(wm.config_path));
	}
	if (wm.config_path[0] != '\0') {
		if (load_config_into(&wm, &wm.cfg)) {
			fprintf(stderr, "syro: loaded config from %s\n",
			        wm.config_path);
		} else if (wm.config_path_explicit) {
			fprintf(stderr,
			        "syro: warning: could not read %s (using defaults)\n",
			        wm.config_path);
		}
	}

	syro_canvas_init(&wm.canvas, 1920, 1080);
	syro_wm_model_init(&wm.model, wm.cfg.cascade_step);
	syro_bookmarks_init(&wm.bookmarks);
	syro_overview_init(&wm.overview);
	syro_scroll_latch_init(&wm.scroll_latch, wm.cfg.scroll_latch_ms);

	wm.display = wl_display_create();
	if (wm.display == NULL) {
		fprintf(stderr, "syro: wl_display_create failed\n");
		goto out;
	}

	wm.event_loop = wl_display_get_event_loop(wm.display);
	if (wm.event_loop == NULL) {
		fprintf(stderr, "syro: wl_display_get_event_loop failed\n");
		goto out;
	}

	socket_name = wl_display_add_socket_auto(wm.display);
	if (socket_name == NULL) {
		fprintf(stderr, "syro: wl_display_add_socket_auto failed\n");
		goto out;
	}
	if (setenv("WAYLAND_DISPLAY", socket_name, 1) != 0) {
		perror("syro: setenv WAYLAND_DISPLAY");
		goto out;
	}

	if (!syro_anim_init(&wm)) {
		goto out;
	}
	if (!syro_view_init(&wm)) {
		goto out;
	}

	if (!swc_initialize(wm.display, wm.event_loop, &swc_manager)) {
		fprintf(stderr,
		        "syro: swc_initialize failed (launch via swc-launch)\n");
		goto out;
	}
	swc_ready = true;

	if (!syro_visual_init(&wm)) {
		fprintf(stderr,
		        "syro: warning: some neuwld visual assets failed to initialize\n");
	}

	if (!syro_input_register_bindings(&wm)) {
		goto out;
	}

	if (!syro_ipc_init(&wm, socket_name)) {
		fprintf(stderr,
		        "syro: warning: IPC disabled (could not start socket)\n");
	}

	wm.sigint_src = wl_event_loop_add_signal(
		wm.event_loop, SIGINT, handle_term_signal, NULL);
	wm.sigterm_src = wl_event_loop_add_signal(
		wm.event_loop, SIGTERM, handle_term_signal, NULL);
	wm.sighup_src = wl_event_loop_add_signal(
		wm.event_loop, SIGHUP, handle_sighup, NULL);
	wm.sigchld_src = wl_event_loop_add_signal(
		wm.event_loop, SIGCHLD, handle_sigchld, NULL);
	if (wm.sigint_src == NULL || wm.sigterm_src == NULL ||
	    wm.sighup_src == NULL || wm.sigchld_src == NULL) {
		fprintf(stderr, "syro: failed to register signal handlers\n");
		goto out;
	}

	wl_display_run(wm.display);
	exit_code = 0;

out:
	wm.shutting_down = true;
	syro_ipc_finalize(&wm);
	syro_anim_finalize(&wm);
	syro_view_finalize(&wm);
	if (wm.sigint_src != NULL) {
		wl_event_source_remove(wm.sigint_src);
	}
	if (wm.sigterm_src != NULL) {
		wl_event_source_remove(wm.sigterm_src);
	}
	if (wm.sighup_src != NULL) {
		wl_event_source_remove(wm.sighup_src);
	}
	if (wm.sigchld_src != NULL) {
		wl_event_source_remove(wm.sigchld_src);
	}
	if (swc_ready) {
		syro_visual_finalize(&wm);
		swc_finalize();
	}
	cleanup_screens();
	if (wm.display != NULL) {
		wl_display_destroy(wm.display);
	}
	syro_view_cleanup_all(&wm);
	return exit_code;
}
