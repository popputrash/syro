#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "core/core.h"

static int tests_run = 0;
static int tests_failed = 0;

#define ASSERT(cond)                                                          \
	do {                                                                  \
		if (!(cond)) {                                                \
			fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__,         \
			        __LINE__, #cond);                             \
			return 1;                                             \
		}                                                             \
	} while (0)

typedef int (*test_fn)(void);

void run_canvas_tests(int *tests_run, int *tests_failed);
void run_config_tests(int *tests_run, int *tests_failed);
void run_grid_tests(int *tests_run, int *tests_failed);
void run_ipc_proto_tests(int *tests_run, int *tests_failed);
void run_physics_tests(int *tests_run, int *tests_failed);
void run_spatial_tests(int *tests_run, int *tests_failed);
void run_window_model_tests(int *tests_run, int *tests_failed);

static int
run_test(const char *name, test_fn fn)
{
	tests_run++;
	if (fn() != 0) {
		fprintf(stderr, "  [FAIL] %s\n", name);
		tests_failed++;
		return 1;
	}
	printf("  [PASS] %s\n", name);
	return 0;
}

static int
test_core_version(void)
{
	const char *ver = syro_core_version();

	ASSERT(ver != NULL);
	ASSERT(ver[0] != '\0');
	ASSERT(strcmp(ver, "0.0.1") == 0);
	return 0;
}

int
main(void)
{
	printf("Running syro core tests...\n");
	run_test("core_version", test_core_version);
	run_canvas_tests(&tests_run, &tests_failed);
	run_config_tests(&tests_run, &tests_failed);
	run_grid_tests(&tests_run, &tests_failed);
	run_ipc_proto_tests(&tests_run, &tests_failed);
	run_physics_tests(&tests_run, &tests_failed);
	run_spatial_tests(&tests_run, &tests_failed);
	run_window_model_tests(&tests_run, &tests_failed);
	printf("Tests run: %d, failed: %d\n", tests_run, tests_failed);
	return tests_failed == 0 ? 0 : 1;
}
