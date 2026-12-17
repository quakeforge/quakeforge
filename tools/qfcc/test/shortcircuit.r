#include "test-harness.h"

typedef struct qdb_state_s {
	unsigned    staddr;
	unsigned    func;
	string      file;
	unsigned    line;
} qdb_state_t;

qdb_state_t a = {
	.staddr = 67,
	.func = 42,
	.file = "life",
	.line = 69,
};

qdb_state_t b = {
	.staddr = 67,
	.func = 42,
	.file = "life",
	.line = 70,
};
//#pragma code no-short-circuit
static int
is_new_line (qdb_state_t last_state, qdb_state_t state)
{
	return !(last_state.staddr == state.staddr
			 && last_state.func == state.func
			 && last_state.file == state.file
			 && last_state.line == state.line);
}

int
main()
{
	int ret1 = is_new_line (a, a);
	int ret2 = is_new_line (a, b);
	printf ("is_new_line: %d %d\n", ret1, ret1);
	if (ret1) return 1;
	if (!ret2) return 1;
	return 0;
}
