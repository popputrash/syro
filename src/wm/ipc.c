#include "wm/wm.h"

#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

#define SYRO_IPC_LINE_MAX  1024
#define SYRO_IPC_REPLY_MAX 8192

struct syro_ipc_client {
	struct syro_wm *wm;
	int fd;
	struct wl_event_source *src;
	char buf[SYRO_IPC_LINE_MAX];
	size_t len;
	bool subscribed_camera;
};

static bool
set_nonblock_cloexec(int fd)
{
	int flags = fcntl(fd, F_GETFL, 0);

	if (flags < 0 || fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0) {
		return false;
	}
	flags = fcntl(fd, F_GETFD, 0);
	if (flags < 0 || fcntl(fd, F_SETFD, flags | FD_CLOEXEC) < 0) {
		return false;
	}
	return true;
}

static bool
write_nonblock_checked(int fd, const char *data, size_t len)
{
	size_t off = 0;

	while (off < len) {
		ssize_t n = write(fd, data + off, len - off);
		if (n > 0) {
			off += (size_t)n;
		} else if (n < 0 && errno == EINTR) {
			continue;
		} else if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
			return true;
		} else {
			return false;
		}
	}
	return true;
}

static void
write_all_nonblock(int fd, const char *data, size_t len)
{
	(void)write_nonblock_checked(fd, data, len);
}

static void
close_client(struct syro_ipc_client *cl)
{
	struct syro_wm *wm;

	if (cl == NULL) {
		return;
	}

	wm = cl->wm;
	if (wm != NULL) {
		for (size_t i = 0; i < SYRO_IPC_MAX_CLIENTS; i++) {
			if (wm->ipc_clients[i] == cl) {
				wm->ipc_clients[i] = NULL;
				break;
			}
		}
	}
	if (cl->src != NULL) {
		wl_event_source_remove(cl->src);
		cl->src = NULL;
	}
	if (cl->fd >= 0) {
		close(cl->fd);
		cl->fd = -1;
	}
	free(cl);
}

static void
format_query_windows(struct syro_wm *wm, char *reply_buf, size_t reply_size)
{
	size_t off = 0;
	int n;

	syro_view_sync_all_sizes(wm);
	for (const struct syro_win_node *node = wm->model.head; node != NULL;
	     node = node->next) {
		const struct syro_win *win = node->wm_handle;
		const char *title = "";
		const char *app_id = "";

		if (win != NULL && win->swc != NULL) {
			if (win->swc->title != NULL) {
				title = win->swc->title;
			}
			if (win->swc->app_id != NULL) {
				app_id = win->swc->app_id;
			}
		}
		n = snprintf(reply_buf + off, reply_size - off,
		             "window id=%llu x=%.1f y=%.1f w=%u h=%u focused=%d fullscreen=%d app_id=%s title=%s\n",
		             (unsigned long long)node->id, node->wx, node->wy,
		             node->width, node->height,
		             (wm->model.focused == node) ? 1 : 0,
		             node->is_fullscreen ? 1 : 0, app_id, title);
		if (n < 0 || (size_t)n >= reply_size - off) {
			break;
		}
		off += (size_t)n;
	}
	(void)snprintf(reply_buf + off, reply_size - off, "ok %zu\n",
	               wm->model.count);
}

static void
format_query_bookmarks(const struct syro_wm *wm, char *reply_buf,
                       size_t reply_size)
{
	size_t off = 0;
	size_t count = 0;
	int n;

	for (unsigned int i = 0; i < SYRO_BOOKMARK_SLOTS; i++) {
		double x = 0.0;
		double y = 0.0;
		double z = 1.0;

		if (!syro_bookmarks_get(&wm->bookmarks, i, &x, &y, &z)) {
			continue;
		}
		count++;
		n = snprintf(reply_buf + off, reply_size - off,
		             "bookmark slot=%u x=%.2f y=%.2f zoom=%.3f\n", i, x,
		             y, z);
		if (n < 0 || (size_t)n >= reply_size - off) {
			break;
		}
		off += (size_t)n;
	}
	(void)snprintf(reply_buf + off, reply_size - off, "ok %zu\n", count);
}

bool
syro_ipc_exec_cmd(struct syro_wm *wm, const struct syro_ipc_cmd *cmd,
                  char *reply_buf, size_t reply_size)
{
	if (wm == NULL || cmd == NULL) {
		if (reply_buf != NULL && reply_size > 0) {
			syro_ipc_format_err(reply_buf, reply_size,
			                    "invalid state");
		}
		return false;
	}

	switch (cmd->type) {
	case SYRO_IPC_CMD_PAN:
		syro_anim_cancel(wm);
		syro_canvas_pan(&wm->canvas, cmd->x, cmd->y);
		syro_view_sync_all(wm);
		syro_ipc_format_ok(reply_buf, reply_size, NULL);
		return true;

	case SYRO_IPC_CMD_GOTO:
		if (wm->overview.active) {
			syro_overview_accept(&wm->overview);
			syro_input_set_overview_escape(wm, false);
		}
		syro_anim_jump_to(wm, cmd->x, cmd->y);
		syro_ipc_format_ok(reply_buf, reply_size, NULL);
		return true;

	case SYRO_IPC_CMD_ORIGIN:
		if (wm->overview.active) {
			syro_overview_accept(&wm->overview);
			syro_input_set_overview_escape(wm, false);
		}
		syro_anim_jump_camera(wm, 0.0, 0.0, 1.0);
		syro_ipc_format_ok(reply_buf, reply_size, NULL);
		return true;

	case SYRO_IPC_CMD_ZOOM_SET:
		if (wm->overview.active) {
			syro_overview_accept(&wm->overview);
			syro_input_set_overview_escape(wm, false);
		}
		syro_anim_jump_camera(wm, wm->canvas.cam_x, wm->canvas.cam_y,
		                      cmd->zoom);
		syro_ipc_format_ok(reply_buf, reply_size, NULL);
		return true;

	case SYRO_IPC_CMD_ZOOM_IN:
		syro_view_zoom_step(wm, SYRO_ZOOM_STEP_FACTOR);
		syro_ipc_format_ok(reply_buf, reply_size, NULL);
		return true;

	case SYRO_IPC_CMD_ZOOM_OUT:
		syro_view_zoom_step(wm, 1.0 / SYRO_ZOOM_STEP_FACTOR);
		syro_ipc_format_ok(reply_buf, reply_size, NULL);
		return true;

	case SYRO_IPC_CMD_ZOOM_RESET:
		syro_view_zoom_reset(wm);
		syro_ipc_format_ok(reply_buf, reply_size, NULL);
		return true;

	case SYRO_IPC_CMD_OVERVIEW:
		if (cmd->overview_op == SYRO_IPC_OVERVIEW_TOGGLE) {
			syro_view_toggle_overview(wm);
		} else if (cmd->overview_op == SYRO_IPC_OVERVIEW_ON) {
			if (!wm->overview.active) {
				syro_view_toggle_overview(wm);
			}
		} else if (cmd->overview_op == SYRO_IPC_OVERVIEW_OFF) {
			if (wm->overview.active) {
				syro_view_toggle_overview(wm);
			}
		}
		syro_ipc_format_ok(reply_buf, reply_size, NULL);
		return true;

	case SYRO_IPC_CMD_FOCUS_DIR:
		syro_view_focus_direction(wm, cmd->dir);
		syro_ipc_format_ok(reply_buf, reply_size, NULL);
		return true;

	case SYRO_IPC_CMD_FOCUS_CYCLE:
		syro_view_cycle_focus(wm, cmd->cycle_forward);
		syro_ipc_format_ok(reply_buf, reply_size, NULL);
		return true;

	case SYRO_IPC_CMD_BOOKMARK_SAVE:
		if (syro_bookmarks_save(&wm->bookmarks, cmd->bookmark_slot,
		                        wm->canvas.cam_x, wm->canvas.cam_y,
		                        wm->canvas.zoom)) {
			syro_ipc_format_ok(reply_buf, reply_size, NULL);
			return true;
		}
		syro_ipc_format_err(reply_buf, reply_size,
		                    "invalid bookmark slot");
		return false;

	case SYRO_IPC_CMD_BOOKMARK_GOTO: {
		double tx = 0.0;
		double ty = 0.0;
		double tz = 1.0;

		if (!syro_bookmarks_get(&wm->bookmarks, cmd->bookmark_slot, &tx,
		                        &ty, &tz)) {
			syro_ipc_format_err(reply_buf, reply_size,
			                    "bookmark slot empty");
			return false;
		}
		if (wm->overview.active) {
			syro_overview_accept(&wm->overview);
			syro_input_set_overview_escape(wm, false);
		}
		syro_anim_jump_camera(wm, tx, ty, tz);
		syro_ipc_format_ok(reply_buf, reply_size, NULL);
		return true;
	}

	case SYRO_IPC_CMD_BOOKMARK_CLEAR:
		if (syro_bookmarks_clear(&wm->bookmarks, cmd->bookmark_slot)) {
			syro_ipc_format_ok(reply_buf, reply_size, NULL);
			return true;
		}
		syro_ipc_format_err(reply_buf, reply_size,
		                    "invalid bookmark slot");
		return false;

	case SYRO_IPC_CMD_WINDOW_ARRANGE:
		syro_view_arrange_focused(wm, cmd->arrange_action);
		syro_ipc_format_ok(reply_buf, reply_size, NULL);
		return true;

	case SYRO_IPC_CMD_WINDOW_FULLSCREEN:
		syro_view_toggle_fullscreen(wm);
		syro_ipc_format_ok(reply_buf, reply_size, NULL);
		return true;

	case SYRO_IPC_CMD_WINDOW_CLOSE:
		if (wm->model.focused != NULL) {
			struct syro_win *win = wm->model.focused->wm_handle;
			if (win != NULL && win->swc != NULL) {
				swc_window_close(win->swc);
			}
		}
		syro_ipc_format_ok(reply_buf, reply_size, NULL);
		return true;

	case SYRO_IPC_CMD_QUERY_CAMERA: {
		char payload[160];

		snprintf(payload, sizeof(payload),
		         "x=%.2f y=%.2f zoom=%.3f view=%ux%u overview=%d",
		         wm->canvas.cam_x, wm->canvas.cam_y, wm->canvas.zoom,
		         wm->canvas.view_w, wm->canvas.view_h,
		         wm->overview.active ? 1 : 0);
		syro_ipc_format_ok(reply_buf, reply_size, payload);
		return true;
	}

	case SYRO_IPC_CMD_QUERY_WINDOWS:
		if (reply_buf != NULL && reply_size > 0) {
			format_query_windows(wm, reply_buf, reply_size);
		}
		return true;

	case SYRO_IPC_CMD_QUERY_BOOKMARKS:
		if (reply_buf != NULL && reply_size > 0) {
			format_query_bookmarks(wm, reply_buf, reply_size);
		}
		return true;

	case SYRO_IPC_CMD_SUBSCRIBE_CAMERA:
		syro_ipc_format_ok(reply_buf, reply_size, "subscribed");
		return true;

	case SYRO_IPC_CMD_SPAWN:
		syro_wm_spawn_command(cmd->spawn_cmd);
		syro_ipc_format_ok(reply_buf, reply_size, NULL);
		return true;

	case SYRO_IPC_CMD_RELOAD:
		if (syro_wm_reload_config(wm)) {
			syro_ipc_format_ok(reply_buf, reply_size, "reloaded");
		} else {
			syro_ipc_format_ok(reply_buf, reply_size, "defaults");
		}
		return true;

	case SYRO_IPC_CMD_QUIT:
		syro_ipc_format_ok(reply_buf, reply_size, NULL);
		return true;

	case SYRO_IPC_CMD_INVALID:
	default:
		syro_ipc_format_err(reply_buf, reply_size, "unknown command");
		return false;
	}
}

static bool
process_client_line(struct syro_ipc_client *cl, const char *line)
{
	struct syro_ipc_cmd cmd;
	char err[128];
	char reply[SYRO_IPC_REPLY_MAX];
	bool ok;

	if (!syro_ipc_parse_command(line, &cmd, err, sizeof(err))) {
		syro_ipc_format_err(reply, sizeof(reply), err);
		if (!write_nonblock_checked(cl->fd, reply, strlen(reply))) {
			close_client(cl);
			return false;
		}
		return true;
	}

	if (cmd.type == SYRO_IPC_CMD_SUBSCRIBE_CAMERA) {
		char ev[160];
		int ev_len;

		cl->subscribed_camera = true;
		syro_ipc_format_ok(reply, sizeof(reply), "subscribed");
		if (!write_nonblock_checked(cl->fd, reply, strlen(reply))) {
			close_client(cl);
			return false;
		}
		if (cl->wm != NULL) {
			ev_len = syro_ipc_format_camera_event(
				ev, sizeof(ev), cl->wm->canvas.cam_x,
				cl->wm->canvas.cam_y, cl->wm->canvas.zoom,
				cl->wm->canvas.view_w, cl->wm->canvas.view_h,
				cl->wm->overview.active);
			if (ev_len > 0 &&
			    !write_nonblock_checked(cl->fd, ev, (size_t)ev_len)) {
				close_client(cl);
				return false;
			}
		}
		return true;
	}

	ok = syro_ipc_exec_cmd(cl->wm, &cmd, reply, sizeof(reply));
	if (!write_nonblock_checked(cl->fd, reply, strlen(reply))) {
		close_client(cl);
		return false;
	}

	if (ok && cmd.type == SYRO_IPC_CMD_QUIT && cl->wm != NULL &&
	    cl->wm->display != NULL) {
		wl_display_terminate(cl->wm->display);
	}
	return true;
}

void
syro_ipc_notify_camera(struct syro_wm *wm)
{
	char ev[160];
	int ev_len;
	bool has_sub = false;

	if (wm == NULL || wm->shutting_down) {
		return;
	}

	for (size_t i = 0; i < SYRO_IPC_MAX_CLIENTS; i++) {
		if (wm->ipc_clients[i] != NULL &&
		    wm->ipc_clients[i]->subscribed_camera) {
			has_sub = true;
			break;
		}
	}
	if (!has_sub) {
		return;
	}

	if (wm->ipc_cam_cached &&
	    fabs(wm->canvas.cam_x - wm->ipc_last_cam_x) < 1e-3 &&
	    fabs(wm->canvas.cam_y - wm->ipc_last_cam_y) < 1e-3 &&
	    fabs(wm->canvas.zoom - wm->ipc_last_zoom) < 1e-4 &&
	    wm->canvas.view_w == wm->ipc_last_view_w &&
	    wm->canvas.view_h == wm->ipc_last_view_h &&
	    wm->overview.active == wm->ipc_last_overview) {
		return;
	}

	wm->ipc_cam_cached = true;
	wm->ipc_last_cam_x = wm->canvas.cam_x;
	wm->ipc_last_cam_y = wm->canvas.cam_y;
	wm->ipc_last_zoom = wm->canvas.zoom;
	wm->ipc_last_view_w = wm->canvas.view_w;
	wm->ipc_last_view_h = wm->canvas.view_h;
	wm->ipc_last_overview = wm->overview.active;

	ev_len = syro_ipc_format_camera_event(
		ev, sizeof(ev), wm->canvas.cam_x, wm->canvas.cam_y,
		wm->canvas.zoom, wm->canvas.view_w, wm->canvas.view_h,
		wm->overview.active);
	if (ev_len <= 0) {
		return;
	}

	for (size_t i = 0; i < SYRO_IPC_MAX_CLIENTS; i++) {
		struct syro_ipc_client *cl = wm->ipc_clients[i];
		if (cl == NULL || !cl->subscribed_camera) {
			continue;
		}
		if (!write_nonblock_checked(cl->fd, ev, (size_t)ev_len)) {
			close_client(cl);
		}
	}
}

static int
handle_ipc_client(int fd, uint32_t mask, void *data)
{
	struct syro_ipc_client *cl = data;
	ssize_t n;

	if ((mask & (WL_EVENT_ERROR | WL_EVENT_HANGUP)) != 0 &&
	    (mask & WL_EVENT_READABLE) == 0) {
		close_client(cl);
		return 0;
	}

	for (;;) {
		if (cl->len >= sizeof(cl->buf) - 1) {
			char reply[64];
			syro_ipc_format_err(reply, sizeof(reply),
			                    "line too long");
			write_all_nonblock(cl->fd, reply, strlen(reply));
			close_client(cl);
			return 0;
		}

		n = read(fd, cl->buf + cl->len, sizeof(cl->buf) - 1 - cl->len);
		if (n > 0) {
			char *nl;

			cl->len += (size_t)n;
			cl->buf[cl->len] = '\0';

			while ((nl = strchr(cl->buf, '\n')) != NULL) {
				size_t line_len = (size_t)(nl - cl->buf);
				size_t rem;

				*nl = '\0';
				if (!process_client_line(cl, cl->buf)) {
					return 0;
				}

				rem = cl->len - (line_len + 1);
				if (rem > 0) {
					memmove(cl->buf, nl + 1, rem);
				}
				cl->len = rem;
				cl->buf[cl->len] = '\0';
			}
		} else if (n == 0) {
			if (cl->len > 0) {
				if (!process_client_line(cl, cl->buf)) {
					return 0;
				}
			}
			close_client(cl);
			return 0;
		} else if (errno == EINTR) {
			continue;
		} else if (errno == EAGAIN || errno == EWOULDBLOCK) {
			break;
		} else {
			close_client(cl);
			return 0;
		}
	}

	return 0;
}

static int
handle_ipc_accept(int fd, uint32_t mask, void *data)
{
	struct syro_wm *wm = data;

	(void)mask;

	for (;;) {
		int cfd;
		size_t slot = SYRO_IPC_MAX_CLIENTS;
		struct syro_ipc_client *cl;

		cfd = accept(fd, NULL, NULL);
		if (cfd < 0) {
			if (errno == EINTR) {
				continue;
			}
			if (errno == EAGAIN || errno == EWOULDBLOCK) {
				break;
			}
			perror("syro: ipc accept");
			break;
		}

		if (!set_nonblock_cloexec(cfd)) {
			close(cfd);
			continue;
		}

		for (size_t i = 0; i < SYRO_IPC_MAX_CLIENTS; i++) {
			if (wm->ipc_clients[i] == NULL) {
				slot = i;
				break;
			}
		}
		if (slot == SYRO_IPC_MAX_CLIENTS) {
			close(cfd);
			continue;
		}

		cl = calloc(1, sizeof(*cl));
		if (cl == NULL) {
			close(cfd);
			continue;
		}

		cl->wm = wm;
		cl->fd = cfd;
		cl->src = wl_event_loop_add_fd(
			wm->event_loop, cfd, WL_EVENT_READABLE,
			handle_ipc_client, cl);
		if (cl->src == NULL) {
			close(cfd);
			free(cl);
			continue;
		}
		wm->ipc_clients[slot] = cl;
	}

	return 0;
}

bool
syro_ipc_init(struct syro_wm *wm, const char *wayland_display)
{
	struct sockaddr_un addr;
	const char *runtime_dir;
	int fd;

	if (wm == NULL || wm->event_loop == NULL || wayland_display == NULL) {
		return false;
	}

	wm->ipc_fd = -1;
	wm->ipc_path[0] = '\0';
	runtime_dir = getenv("XDG_RUNTIME_DIR");
	if (!syro_ipc_socket_path(runtime_dir, wayland_display, wm->ipc_path,
	                          sizeof(wm->ipc_path))) {
		fprintf(stderr, "syro: failed to build IPC socket path\n");
		return false;
	}

	if (strlen(wm->ipc_path) >= sizeof(addr.sun_path)) {
		fprintf(stderr, "syro: IPC socket path too long: %s\n",
		        wm->ipc_path);
		wm->ipc_path[0] = '\0';
		return false;
	}

	fd = socket(AF_UNIX, SOCK_STREAM, 0);
	if (fd < 0) {
		perror("syro: ipc socket");
		wm->ipc_path[0] = '\0';
		return false;
	}

	if (!set_nonblock_cloexec(fd)) {
		perror("syro: ipc fcntl");
		close(fd);
		wm->ipc_path[0] = '\0';
		return false;
	}

	memset(&addr, 0, sizeof(addr));
	addr.sun_family = AF_UNIX;
	strcpy(addr.sun_path, wm->ipc_path);

	(void)unlink(wm->ipc_path);
	if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
		perror("syro: ipc bind");
		close(fd);
		wm->ipc_path[0] = '\0';
		return false;
	}
	(void)chmod(wm->ipc_path, 0600);

	if (listen(fd, 16) < 0) {
		perror("syro: ipc listen");
		close(fd);
		(void)unlink(wm->ipc_path);
		wm->ipc_path[0] = '\0';
		return false;
	}

	wm->ipc_src = wl_event_loop_add_fd(wm->event_loop, fd,
	                                   WL_EVENT_READABLE,
	                                   handle_ipc_accept, wm);
	if (wm->ipc_src == NULL) {
		fprintf(stderr, "syro: wl_event_loop_add_fd failed (ipc)\n");
		close(fd);
		(void)unlink(wm->ipc_path);
		wm->ipc_path[0] = '\0';
		return false;
	}

	wm->ipc_fd = fd;
	(void)setenv("SYRO_SOCKET", wm->ipc_path, 1);
	fprintf(stderr, "syro: IPC socket listening at %s\n", wm->ipc_path);
	return true;
}

void
syro_ipc_finalize(struct syro_wm *wm)
{
	if (wm == NULL) {
		return;
	}

	for (size_t i = 0; i < SYRO_IPC_MAX_CLIENTS; i++) {
		if (wm->ipc_clients[i] != NULL) {
			close_client(wm->ipc_clients[i]);
		}
	}
	if (wm->ipc_src != NULL) {
		wl_event_source_remove(wm->ipc_src);
		wm->ipc_src = NULL;
	}
	if (wm->ipc_fd >= 0) {
		close(wm->ipc_fd);
		wm->ipc_fd = -1;
	}
	if (wm->ipc_path[0] != '\0') {
		(void)unlink(wm->ipc_path);
		wm->ipc_path[0] = '\0';
	}
}
