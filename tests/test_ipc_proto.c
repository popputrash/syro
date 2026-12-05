#include <math.h>
#include <stdio.h>
#include <string.h>

#include "core/ipc_proto.h"

#define ASSERT(cond)                                                          \
	do {                                                                  \
		if (!(cond)) {                                                \
			fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__,         \
			        __LINE__, #cond);                             \
			return 1;                                             \
		}                                                             \
	} while (0)

#define ASSERT_NEAR(actual, expected, eps)                                    \
	ASSERT(fabs((actual) - (expected)) <= (eps))

typedef int (*ipc_test_fn)(void);

static int
run_ipc_test(const char *name, ipc_test_fn fn, int *tests_run,
             int *tests_failed)
{
	(*tests_run)++;
	if (fn() != 0) {
		fprintf(stderr, "  [FAIL] %s\n", name);
		(*tests_failed)++;
		return 1;
	}
	printf("  [PASS] %s\n", name);
	return 0;
}

static int
test_ipc_parse_valid_commands(void)
{
	struct syro_ipc_cmd cmd;
	char err[128];

	ASSERT(syro_ipc_parse_command("pan -120.5 45\n", &cmd, err,
	                              sizeof(err)));
	ASSERT(cmd.type == SYRO_IPC_CMD_PAN);
	ASSERT_NEAR(cmd.x, -120.5, 1e-9);
	ASSERT_NEAR(cmd.y, 45.0, 1e-9);

	ASSERT(syro_ipc_parse_command("  goto 500 -250  ", &cmd, err,
	                              sizeof(err)));
	ASSERT(cmd.type == SYRO_IPC_CMD_GOTO);
	ASSERT_NEAR(cmd.x, 500.0, 1e-9);
	ASSERT_NEAR(cmd.y, -250.0, 1e-9);

	ASSERT(syro_ipc_parse_command("origin", &cmd, err, sizeof(err)));
	ASSERT(cmd.type == SYRO_IPC_CMD_ORIGIN);

	ASSERT(syro_ipc_parse_command("zoom 0.5", &cmd, err, sizeof(err)));
	ASSERT(cmd.type == SYRO_IPC_CMD_ZOOM_SET);
	ASSERT_NEAR(cmd.zoom, 0.5, 1e-9);

	ASSERT(syro_ipc_parse_command("zoom in", &cmd, err, sizeof(err)));
	ASSERT(cmd.type == SYRO_IPC_CMD_ZOOM_IN);
	ASSERT(syro_ipc_parse_command("zoom out", &cmd, err, sizeof(err)));
	ASSERT(cmd.type == SYRO_IPC_CMD_ZOOM_OUT);
	ASSERT(syro_ipc_parse_command("zoom reset", &cmd, err, sizeof(err)));
	ASSERT(cmd.type == SYRO_IPC_CMD_ZOOM_RESET);

	ASSERT(syro_ipc_parse_command("overview", &cmd, err, sizeof(err)));
	ASSERT(cmd.type == SYRO_IPC_CMD_OVERVIEW &&
	       cmd.overview_op == SYRO_IPC_OVERVIEW_TOGGLE);
	ASSERT(syro_ipc_parse_command("overview on", &cmd, err, sizeof(err)));
	ASSERT(cmd.overview_op == SYRO_IPC_OVERVIEW_ON);
	ASSERT(syro_ipc_parse_command("overview off", &cmd, err, sizeof(err)));
	ASSERT(cmd.overview_op == SYRO_IPC_OVERVIEW_OFF);

	ASSERT(syro_ipc_parse_command("focus left", &cmd, err, sizeof(err)));
	ASSERT(cmd.type == SYRO_IPC_CMD_FOCUS_DIR && cmd.dir == SYRO_DIR_LEFT);
	ASSERT(syro_ipc_parse_command("focus next", &cmd, err, sizeof(err)));
	ASSERT(cmd.type == SYRO_IPC_CMD_FOCUS_CYCLE && cmd.cycle_forward);
	ASSERT(syro_ipc_parse_command("focus prev", &cmd, err, sizeof(err)));
	ASSERT(cmd.type == SYRO_IPC_CMD_FOCUS_CYCLE && !cmd.cycle_forward);

	ASSERT(syro_ipc_parse_command("bookmark save 4", &cmd, err,
	                              sizeof(err)));
	ASSERT(cmd.type == SYRO_IPC_CMD_BOOKMARK_SAVE &&
	       cmd.bookmark_slot == 4);
	ASSERT(syro_ipc_parse_command("bookmark goto 9", &cmd, err,
	                              sizeof(err)));
	ASSERT(cmd.type == SYRO_IPC_CMD_BOOKMARK_GOTO &&
	       cmd.bookmark_slot == 9);
	ASSERT(syro_ipc_parse_command("bookmark clear 1", &cmd, err,
	                              sizeof(err)));
	ASSERT(cmd.type == SYRO_IPC_CMD_BOOKMARK_CLEAR &&
	       cmd.bookmark_slot == 1);

	ASSERT(syro_ipc_parse_command("window center", &cmd, err, sizeof(err)));
	ASSERT(cmd.type == SYRO_IPC_CMD_WINDOW_ARRANGE &&
	       cmd.arrange_action == SYRO_ARRANGE_CENTER);
	ASSERT(syro_ipc_parse_command("window maximize", &cmd, err,
	                              sizeof(err)));
	ASSERT(cmd.type == SYRO_IPC_CMD_WINDOW_ARRANGE &&
	       cmd.arrange_action == SYRO_ARRANGE_MAXIMIZE);
	ASSERT(syro_ipc_parse_command("window fullscreen", &cmd, err,
	                              sizeof(err)));
	ASSERT(cmd.type == SYRO_IPC_CMD_WINDOW_FULLSCREEN);
	ASSERT(syro_ipc_parse_command("window close", &cmd, err, sizeof(err)));
	ASSERT(cmd.type == SYRO_IPC_CMD_WINDOW_CLOSE);

	ASSERT(syro_ipc_parse_command("query camera", &cmd, err, sizeof(err)));
	ASSERT(cmd.type == SYRO_IPC_CMD_QUERY_CAMERA);
	ASSERT(syro_ipc_parse_command("query windows", &cmd, err, sizeof(err)));
	ASSERT(cmd.type == SYRO_IPC_CMD_QUERY_WINDOWS);
	ASSERT(syro_ipc_parse_command("query bookmarks", &cmd, err,
	                              sizeof(err)));
	ASSERT(cmd.type == SYRO_IPC_CMD_QUERY_BOOKMARKS);

	ASSERT(syro_ipc_parse_command("subscribe camera", &cmd, err,
	                              sizeof(err)));
	ASSERT(cmd.type == SYRO_IPC_CMD_SUBSCRIBE_CAMERA);

	ASSERT(syro_ipc_parse_command("spawn kitty -e htop\n", &cmd, err,
	                              sizeof(err)));
	ASSERT(cmd.type == SYRO_IPC_CMD_SPAWN);
	ASSERT(strcmp(cmd.spawn_cmd, "kitty -e htop") == 0);

	ASSERT(syro_ipc_parse_command("reload", &cmd, err, sizeof(err)));
	ASSERT(cmd.type == SYRO_IPC_CMD_RELOAD);
	ASSERT(syro_ipc_parse_command("quit", &cmd, err, sizeof(err)));
	ASSERT(cmd.type == SYRO_IPC_CMD_QUIT);

	return 0;
}

static int
test_ipc_parse_invalid_and_format(void)
{
	struct syro_ipc_cmd cmd;
	char err[128];
	char buf[128];

	ASSERT(!syro_ipc_parse_command("", &cmd, err, sizeof(err)));
	ASSERT(!syro_ipc_parse_command("   \n", &cmd, err, sizeof(err)));
	ASSERT(!syro_ipc_parse_command("bogus", &cmd, err, sizeof(err)));
	ASSERT(!syro_ipc_parse_command("pan 10", &cmd, err, sizeof(err)));
	ASSERT(!syro_ipc_parse_command("pan 10 nan", &cmd, err, sizeof(err)));
	ASSERT(!syro_ipc_parse_command("zoom 0.01", &cmd, err, sizeof(err)));
	ASSERT(!syro_ipc_parse_command("zoom 99", &cmd, err, sizeof(err)));
	ASSERT(!syro_ipc_parse_command("bookmark save 0", &cmd, err,
	                               sizeof(err)));
	ASSERT(!syro_ipc_parse_command("bookmark goto 10", &cmd, err,
	                               sizeof(err)));
	ASSERT(!syro_ipc_parse_command("overview maybe", &cmd, err,
	                               sizeof(err)));
	ASSERT(!syro_ipc_parse_command("focus diagonal", &cmd, err,
	                               sizeof(err)));
	ASSERT(!syro_ipc_parse_command("query everything", &cmd, err,
	                               sizeof(err)));
	ASSERT(!syro_ipc_parse_command("subscribe windows", &cmd, err,
	                               sizeof(err)));
	ASSERT(!syro_ipc_parse_command("origin extra", &cmd, err, sizeof(err)));
	ASSERT(!syro_ipc_parse_command("spawn   ", &cmd, err, sizeof(err)));

	ASSERT(syro_ipc_format_ok(buf, sizeof(buf), NULL) > 0);
	ASSERT(strcmp(buf, "ok\n") == 0);
	ASSERT(syro_ipc_format_ok(buf, sizeof(buf), "cam 0 0 1.0") > 0);
	ASSERT(strcmp(buf, "ok cam 0 0 1.0\n") == 0);
	ASSERT(syro_ipc_format_err(buf, sizeof(buf), "bad arg") > 0);
	ASSERT(strcmp(buf, "err bad arg\n") == 0);

	ASSERT(syro_ipc_socket_path("/run/user/1000", "wayland-0", buf,
	                            sizeof(buf)));
	ASSERT(strcmp(buf, "/run/user/1000/syro-wayland-0.sock") == 0);
	ASSERT(syro_ipc_socket_path(NULL, "wayland-1", buf, sizeof(buf)));
	ASSERT(strcmp(buf, "/tmp/syro-wayland-1.sock") == 0);
	ASSERT(!syro_ipc_socket_path("/run", "../escape", buf, sizeof(buf)));
	ASSERT(!syro_ipc_socket_path("/run", "a/b", buf, sizeof(buf)));
	ASSERT(!syro_ipc_socket_path("/run", "", buf, sizeof(buf)));

	{
		double cx = 0.0;
		double cy = 0.0;
		double z = 0.0;
		uint32_t vw = 0;
		uint32_t vh = 0;
		bool ov = false;

		ASSERT(syro_ipc_format_camera_event(buf, sizeof(buf), -125.5,
		                                    320.25, 0.75, 1920, 1080,
		                                    true) > 0);
		ASSERT(syro_ipc_parse_camera_event(buf, &cx, &cy, &z, &vw, &vh,
		                                   &ov));
		ASSERT_NEAR(cx, -125.5, 1e-6);
		ASSERT_NEAR(cy, 320.25, 1e-6);
		ASSERT_NEAR(z, 0.75, 1e-6);
		ASSERT(vw == 1920 && vh == 1080 && ov);

		ASSERT(syro_ipc_parse_camera_event(
			"ok x=10.00 y=-20.00 zoom=1.000 view=1280x720 overview=0\n",
			&cx, &cy, &z, &vw, &vh, &ov));
		ASSERT_NEAR(cx, 10.0, 1e-6);
		ASSERT_NEAR(cy, -20.0, 1e-6);
		ASSERT_NEAR(z, 1.0, 1e-6);
		ASSERT(vw == 1280 && vh == 720 && !ov);

		ASSERT(!syro_ipc_parse_camera_event("err failed\n", &cx, &cy,
		                                    &z, &vw, &vh, &ov));
		ASSERT(!syro_ipc_parse_camera_event(
			"camera x=0 y=0 zoom=0 view=100x100 overview=0", &cx,
			&cy, &z, &vw, &vh, &ov));
	}

	return 0;
}

void
run_ipc_proto_tests(int *tests_run, int *tests_failed)
{
	run_ipc_test("ipc_parse_valid_commands", test_ipc_parse_valid_commands,
	             tests_run, tests_failed);
	run_ipc_test("ipc_parse_invalid_and_format",
	             test_ipc_parse_invalid_and_format, tests_run,
	             tests_failed);
}
