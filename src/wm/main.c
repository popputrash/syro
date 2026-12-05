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
	       "Minimal infinite-canvas Wayland window manager (Milestone 4).\n"
	       "Must be launched on a TTY via swc-launch.\n"
	       "\n"
	       "Options:\n"
	       "  -h, --help                     Show this help and exit\n"
	       "  -v, --version                  Show version and exit\n"
	       "\n"
	       "Default bindings:\n"
	       "  Logo + Return                  Spawn terminal\n"
	       "  Logo + q                       Close focused window\n"
	       "  Logo + Shift + e               Quit compositor\n"
	       "  Logo + Space / Logo + o        Toggle zoom-out overview (Esc cancels)\n"
	       "  Logo + = / - / BackSpace       Zoom in / zoom out / reset zoom\n"
	       "  Logo + Tab / Shift + Tab       Cycle windows (eased jump if off-screen)\n"
	       "  Logo + Arrows/HJKL             2D directional focus (eased jump if off-screen)\n"
	       "  Logo + 1..9 / Shift + 1..9     Jump to / save spatial bookmark\n"
	       "  Logo + 0                       Eased jump to canvas origin (0, 0)\n"
	       "  Logo + c / m / f               Center / toggle maximize / toggle fullscreen\n"
	       "  Logo + Shift + Arrows/HJKL     Snap focused window to viewport half\n"
	       "  Logo + Ctrl + Arrows/HJKL      Pan canvas\n"
	       "  Logo + Alt + Arrows/HJKL       Resize focused window\n"
	       "  Logo + Alt+Shift + Arrows/HJKL Move focused window (magnetic snap)\n"
	       "  Logo + 2-finger scroll         Pan canvas anywhere\n"
	       "  2-finger scroll                Pan on empty canvas, scroll in windows\n"
	       "  Left-click                     Focus, raise, or drag titlebar\n"
	       "  Logo + Left-Drag               Move window (live magnetic snap)\n"
	       "  Logo + Shift + Left-Drag       Resize window\n"
	       "  Logo + Right-Drag              Resize window\n",
	       prog);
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
	.new_device = syro_input_configure_device,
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
		fprintf(stderr, "syro: unknown option '%s'\n", argv[i]);
		print_usage(argv[0]);
		return 1;
	}

	signal(SIGPIPE, SIG_IGN);
	wl_list_init(&wm.screens);
	syro_canvas_init(&wm.canvas, 1920, 1080);
	syro_wm_model_init(&wm.model, SYRO_CASCADE_STEP);
	syro_bookmarks_init(&wm.bookmarks);
	syro_overview_init(&wm.overview);
	syro_scroll_latch_init(&wm.scroll_latch, SYRO_SCROLL_LATCH_MS);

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

	if (!syro_input_register_bindings(&wm)) {
		goto out;
	}

	wm.sigint_src = wl_event_loop_add_signal(
		wm.event_loop, SIGINT, handle_term_signal, NULL);
	wm.sigterm_src = wl_event_loop_add_signal(
		wm.event_loop, SIGTERM, handle_term_signal, NULL);
	wm.sigchld_src = wl_event_loop_add_signal(
		wm.event_loop, SIGCHLD, handle_sigchld, NULL);
	if (wm.sigint_src == NULL || wm.sigterm_src == NULL ||
	    wm.sigchld_src == NULL) {
		fprintf(stderr, "syro: failed to register signal handlers\n");
		goto out;
	}

	wl_display_run(wm.display);
	exit_code = 0;

out:
	wm.shutting_down = true;
	syro_anim_finalize(&wm);
	syro_view_finalize(&wm);
	if (wm.sigint_src != NULL) {
		wl_event_source_remove(wm.sigint_src);
	}
	if (wm.sigterm_src != NULL) {
		wl_event_source_remove(wm.sigterm_src);
	}
	if (wm.sigchld_src != NULL) {
		wl_event_source_remove(wm.sigchld_src);
	}
	if (swc_ready) {
		swc_finalize();
	}
	cleanup_screens();
	if (wm.display != NULL) {
		wl_display_destroy(wm.display);
	}
	syro_view_cleanup_all(&wm);
	return exit_code;
}
