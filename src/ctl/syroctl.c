#include <errno.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include "core/core.h"
#include "core/ipc_proto.h"

static void
print_usage(const char *prog)
{
	printf("Usage: %s [-s <socket>] <command> [args...]\n"
	       "\n"
	       "Control a running syro Wayland compositor over its Unix IPC socket.\n"
	       "\n"
	       "Options:\n"
	       "  -s, --socket <path>   Override socket path (default: $SYRO_SOCKET or\n"
	       "                        $XDG_RUNTIME_DIR/syro-$WAYLAND_DISPLAY.sock)\n"
	       "  -h, --help            Show this help and exit\n"
	       "  -v, --version         Show version and exit\n"
	       "\n"
	       "Commands:\n"
	       "  pan <dx> <dy>\n"
	       "  goto <wx> <wy>\n"
	       "  origin\n"
	       "  zoom <level|in|out|reset>\n"
	       "  overview [on|off|toggle]\n"
	       "  focus <left|right|up|down|next|prev>\n"
	       "  bookmark <save|goto|clear> <1..9>\n"
	       "  window <center|left|right|top|bottom|maximize|fullscreen|close>\n"
	       "  query <camera|windows|bookmarks>\n"
	       "  spawn <command...>\n"
	       "  reload\n"
	       "  quit\n",
	       prog);
}

static bool
write_all(int fd, const char *buf, size_t len)
{
	size_t off = 0;

	while (off < len) {
		ssize_t n = write(fd, buf + off, len - off);
		if (n > 0) {
			off += (size_t)n;
		} else if (n < 0 && errno == EINTR) {
			continue;
		} else {
			return false;
		}
	}
	return true;
}

static bool
line_is_terminal_status(const char *line, bool *out_ok)
{
	if (strcmp(line, "ok") == 0 || strncmp(line, "ok ", 3) == 0) {
		*out_ok = true;
		return true;
	}
	if (strcmp(line, "err") == 0 || strncmp(line, "err ", 4) == 0) {
		*out_ok = false;
		return true;
	}
	return false;
}

int
main(int argc, char *argv[])
{
	const char *sock_override = NULL;
	char sock_path[512];
	char cmd_line[1024];
	size_t cmd_len = 0;
	int arg_idx = 1;
	struct sockaddr_un addr;
	int fd;
	char resp[8192];
	size_t resp_len = 0;
	bool got_status = false;
	bool status_ok = false;

	while (arg_idx < argc) {
		if (strcmp(argv[arg_idx], "-h") == 0 ||
		    strcmp(argv[arg_idx], "--help") == 0) {
			print_usage(argv[0]);
			return 0;
		}
		if (strcmp(argv[arg_idx], "-v") == 0 ||
		    strcmp(argv[arg_idx], "--version") == 0) {
			printf("syroctl %s\n", syro_core_version());
			return 0;
		}
		if (strcmp(argv[arg_idx], "-s") == 0 ||
		    strcmp(argv[arg_idx], "--socket") == 0) {
			if (arg_idx + 1 >= argc) {
				fprintf(stderr,
				        "syroctl: %s requires a path argument\n",
				        argv[arg_idx]);
				return 1;
			}
			sock_override = argv[arg_idx + 1];
			arg_idx += 2;
			continue;
		}
		break;
	}

	if (arg_idx >= argc) {
		print_usage(argv[0]);
		return 1;
	}

	for (int i = arg_idx; i < argc; i++) {
		size_t alen = strlen(argv[i]);

		if (cmd_len > 0) {
			if (cmd_len + 1 >= sizeof(cmd_line) - 1) {
				fprintf(stderr, "syroctl: command too long\n");
				return 1;
			}
			cmd_line[cmd_len++] = ' ';
		}
		if (cmd_len + alen >= sizeof(cmd_line) - 1) {
			fprintf(stderr, "syroctl: command too long\n");
			return 1;
		}
		memcpy(cmd_line + cmd_len, argv[i], alen);
		cmd_len += alen;
	}
	cmd_line[cmd_len++] = '\n';
	cmd_line[cmd_len] = '\0';

	if (sock_override != NULL && sock_override[0] != '\0') {
		if (snprintf(sock_path, sizeof(sock_path), "%s",
		             sock_override) >= (int)sizeof(sock_path)) {
			fprintf(stderr, "syroctl: socket path too long\n");
			return 1;
		}
	} else {
		const char *env_sock = getenv("SYRO_SOCKET");

		if (env_sock != NULL && env_sock[0] != '\0') {
			if (snprintf(sock_path, sizeof(sock_path), "%s",
			             env_sock) >= (int)sizeof(sock_path)) {
				fprintf(stderr,
				        "syroctl: SYRO_SOCKET path too long\n");
				return 1;
			}
		} else {
			const char *runtime_dir = getenv("XDG_RUNTIME_DIR");
			const char *wl_disp = getenv("WAYLAND_DISPLAY");

			if (!syro_ipc_socket_path(runtime_dir, wl_disp,
			                          sock_path,
			                          sizeof(sock_path))) {
				fprintf(stderr,
				        "syroctl: cannot resolve socket (set SYRO_SOCKET or WAYLAND_DISPLAY)\n");
				return 1;
			}
		}
	}

	if (strlen(sock_path) >= sizeof(addr.sun_path)) {
		fprintf(stderr, "syroctl: socket path too long: %s\n",
		        sock_path);
		return 1;
	}

	fd = socket(AF_UNIX, SOCK_STREAM, 0);
	if (fd < 0) {
		perror("syroctl: socket");
		return 1;
	}

	memset(&addr, 0, sizeof(addr));
	addr.sun_family = AF_UNIX;
	strcpy(addr.sun_path, sock_path);

	if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
		fprintf(stderr, "syroctl: connect %s: %s\n", sock_path,
		        strerror(errno));
		close(fd);
		return 1;
	}

	if (!write_all(fd, cmd_line, cmd_len)) {
		perror("syroctl: write");
		close(fd);
		return 1;
	}
	(void)shutdown(fd, SHUT_WR);

	for (;;) {
		ssize_t n;

		if (resp_len >= sizeof(resp) - 1) {
			break;
		}
		n = read(fd, resp + resp_len, sizeof(resp) - 1 - resp_len);
		if (n > 0) {
			resp_len += (size_t)n;
			resp[resp_len] = '\0';
		} else if (n == 0) {
			break;
		} else if (errno == EINTR) {
			continue;
		} else {
			perror("syroctl: read");
			close(fd);
			return 1;
		}
	}
	close(fd);

	if (resp_len == 0) {
		fprintf(stderr, "syroctl: empty response from compositor\n");
		return 1;
	}

	/* Print response and inspect last non-empty line for ok/err status. */
	{
		char *p = resp;

		while (*p != '\0') {
			char *nl = strchr(p, '\n');

			if (nl != NULL) {
				*nl = '\0';
			}
			if (p[0] != '\0') {
				bool ok = false;

				if (line_is_terminal_status(p, &ok)) {
					got_status = true;
					status_ok = ok;
				}
				if (got_status && !status_ok) {
					fprintf(stderr, "%s\n", p);
				} else {
					printf("%s\n", p);
				}
			}
			if (nl == NULL) {
				break;
			}
			p = nl + 1;
		}
	}

	return (got_status && status_ok) ? 0 : 1;
}
