/*
	debug.c

	Debugging support

	Copyright (C) 2020 Bill Currie <bill@taniwha.org>

	Author: Bill Currie <bill@taniwha.org>
	Date: 2020/03/24

	This program is free software; you can redistribute it and/or
	modify it under the terms of the GNU General Public License
	as published by the Free Software Foundation; either version 2
	of the License, or (at your option) any later version.

	This program is distributed in the hope that it will be useful,
	but WITHOUT ANY WARRANTY; without even the implied warranty of
	MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.

	See the GNU General Public License for more details.

	You should have received a copy of the GNU General Public License
	along with this program; if not, write to:

		Free Software Foundation, Inc.
		59 Temple Place - Suite 330
		Boston, MA  02111-1307, USA

*/
#ifdef HAVE_CONFIG_H
# include "config.h"
#endif

#include <ctype.h>
#include <errno.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#include "QF/dstring.h"
#include "QF/hash.h"
#include "QF/keys.h"
#include "QF/quakefs.h"
#include "QF/sys.h"
#include "QF/zone.h"

#include "ruamoko/qwaq/qwaq.h"
#include "ruamoko/qwaq/ui/event.h"
#include "ruamoko/qwaq/debugger/debug.h"

typedef enum {
	qdbc_none,
	qdbc_quit,
	qdbc_run,
} qdb_command_t;

typedef struct qwaq_target_s {
	progs_t    *pr;
	struct qwaq_debug_s *debugger;
	qwaq_thread_t *thread;
	int         handle;
	prdebug_t   event;
	void       *param;
	rwcond_t    run_cond;
	qdb_command_t run_command;

	qdb_state_t state;
	pr_func_t   until_function;
	int         depth;
	bool        go_fast;
	bool        stepping;
} qwaq_target_t;

typedef struct qwaq_debug_s {
	progs_t    *pr;
	int       (*event_handler) (void *data, qwaq_event_t *event);
	void       *event_data;
	PR_RESMAP (qwaq_target_t) targets;
	progsinit_f *init_funcs;
	qwaq_thread_set_t target_threads;
} qwaq_debug_t;

#define always_inline inline __attribute__((__always_inline__))

static qwaq_target_t *
target_new (qwaq_debug_t *debug)
{
	qfZoneScoped (true);
	return PR_RESNEW (debug->targets);
}

static void
target_free (qwaq_debug_t *debug, qwaq_target_t *target)
{
	qfZoneScoped (true);
	PR_RESFREE (debug->targets, target);
}

static void
target_reset (qwaq_debug_t *debug)
{
	qfZoneScoped (true);
	PR_RESRESET (debug->targets);
}

static inline qwaq_target_t *
target_get (qwaq_debug_t *debug, unsigned index)
{
	qfZoneScoped (true);
	return PR_RESGET (debug->targets, index);
}

static inline int __attribute__((pure))
target_index (qwaq_debug_t *debug, qwaq_target_t *target)
{
	qfZoneScoped (true);
	return PR_RESINDEX (debug->targets, target);
}

static always_inline qwaq_target_t * __attribute__((pure))
get_target (qwaq_debug_t *debug, const char *name, int handle)
{
	qfZoneScoped (true);
	qwaq_target_t *target = target_get (debug, handle);

	if (!target || !target->debugger) {
		PR_RunError (debug->pr, "invalid target passed to %s", name + 4);
	}
	return target;
}

static qdb_state_t
get_state (progs_t *tpr)
{
	qfZoneScoped (true);
	pr_string_t file = 0;
	unsigned    line = 0;
	pr_func_t   func = 0;

	if (tpr->pr_xfunction) {
		func = tpr->pr_xfunction - tpr->function_table;
	}

	unsigned    staddr = tpr->pr_xstatement;
	pr_lineno_t *lineno;
	pr_auxfunction_t *aux;
	if (PR_Find_FuncLine (tpr, staddr, &aux, &lineno)) {
		file = tpr->pr_functions[aux->function].file;
		func = aux->function;
		line = aux->source_line;
		if (lineno) {
			line += PR_Get_Lineno_Line (tpr, lineno);
		}
	}

	qdb_state_t state = {
		.staddr = staddr,
		.func = func,
		.file = file,
		.line = line,
	};
	return state;
}

static bool
is_new_line (qdb_state_t last_state, qdb_state_t state)
{
	qfZoneScoped (true);
	return !(last_state.staddr != state.staddr
			 && last_state.func == state.func
			 && last_state.file == state.file
			 && last_state.line == state.line);
}

static void
qwaq_debug_handler (prdebug_t debug_event, void *param, void *data)
{
	qfZoneScoped (true);
	__auto_type target = (qwaq_target_t *) data;
	qwaq_debug_t *debug = target->debugger;
	qwaq_event_t event = {};
	int         ret;

	target->event = debug_event;
	target->param = param;
	event.what = qe_debug_event;
	event.message.pointer_val = target->handle;

	if (target->go_fast) {
		switch (debug_event) {
			case prd_trace:
				auto state = get_state (target->pr);
				if (is_new_line (target->state, state)) {
					break;
				}
				target->state = state;
				return;
			case prd_sub_enter:
			case prd_sub_exit:
				return;
			case prd_func_enter:
				if (target->until_function == *(pr_func_t *) param) {
					break;
				}
				target->pr->pr_trace = !target->stepping;
				return;
			case prd_func_exit:
				if (target->depth >= *(int *) param) {
					break;
				}
				return;
			// these are always handled in the high-level code
			case prd_none:
			case prd_break_point:
			case prd_watch_point:
			case prd_begin:
			case prd_terminate:
			case prd_run_error:
			case prd_error:
				break;
		}
	}

	do {
		ret = debug->event_handler (debug->event_data, &event);
		if (ret == EINVAL) {
			Sys_Error ("event queue broke");
		}
	} while (ret == ETIMEDOUT);

	pthread_mutex_lock (&target->run_cond.mut);
	while (target->run_command == qdbc_none) {
		pthread_cond_wait (&target->run_cond.rcond, &target->run_cond.mut);
	}
	qdb_command_t cmd = target->run_command;
	target->run_command = qdbc_none;
	pthread_mutex_unlock (&target->run_cond.mut);
	if (cmd == qdbc_quit
		|| debug_event == prd_run_error || debug_event == prd_error) {
		target->thread->return_code = -1 - (cmd != qdbc_quit);
		// return directly to run_progs
		Sys_longjmp (target->thread->jmpbuf);
	}
}

//FIXME need a better way to get this from one thread to the others
static pthread_cond_t debug_data_cond = PTHREAD_COND_INITIALIZER;
static pthread_mutex_t debug_data_mutex = PTHREAD_MUTEX_INITIALIZER;
static qwaq_debug_t *qwaq_debug_data;

static int
qwaq_debug_load (progs_t *pr)
{
	qfZoneScoped (true);
	__auto_type debug = (qwaq_debug_t *) PR_Resources_Find (pr, "qwaq-debug");

	pthread_mutex_lock (&debug_data_mutex);
	qwaq_debug_data = debug;	// FIXME ? see decl
	pthread_cond_broadcast (&debug_data_cond);
	pthread_mutex_unlock (&debug_data_mutex);

	return 1;
}

static void
qwaq_debug_clear (progs_t *pr, void *_res)
{
	qfZoneScoped (true);
	__auto_type debug = (qwaq_debug_t *) _res;
	target_reset (debug);
}

static void
qwaq_debug_destroy (progs_t *pr, void *_res)
{
	qfZoneScoped (true);
	free (_res);
}

static void
qwaq_target_clear (progs_t *pr, void *_res)
{
	qfZoneScoped (true);
}

static void
qwaq_target_destroy (progs_t *pr, void *_res)
{
	qfZoneScoped (true);
	// no block to free
}

static int
qwaq_target_load (progs_t *pr)
{
	qfZoneScoped (true);
	pthread_mutex_lock (&debug_data_mutex);
	while (!qwaq_debug_data) {
		pthread_cond_wait (&debug_data_cond, &debug_data_mutex);
	}
	pthread_mutex_unlock (&debug_data_mutex);

	qwaq_target_t *target = target_new (qwaq_debug_data);
	target->pr = pr;
	target->debugger = qwaq_debug_data;
	target->handle = target_index (qwaq_debug_data, target);
	target->thread = PR_Resources_Find (pr, "qwaq_thread");
	qwaq_init_cond (&target->run_cond);
	target->run_command = qdbc_none;

	pr->debug_handler = qwaq_debug_handler;
	//NOTE debug_data is qp from qdb_load_progs
	free (pr->debug_data);
	pr->debug_data = target;

	// start tracing immediately so the debugger has a chance to start up
	// before the target progs begin running
	pr->pr_trace = 1;
	pr->pr_trace_depth = -1;

	return 1;
}

static void
pre_debug_handler (prdebug_t debug_event, void *param, void *data)
{
	qfZoneScoped (true);
	qwaq_progs_t *qp = data;
	qwaq_debug_t *debug = qp->data;

	qwaq_target_t *target = target_new (debug);
	target->pr = qp->thread->pr;
	target->debugger = debug;
	target->handle = target_index (debug, target);
	target->thread = qp->thread;

	target->event = debug_event;
	target->param = param;
	qwaq_event_t event = {
		.what = qe_debug_event,
		.message.pointer_val = target->handle,
	};

	int ret;
	do {
		ret = debug->event_handler (debug->event_data, &event);
		if (ret == EINVAL) {
			Sys_Error ("event queue broke");
		}
	} while (ret == ETIMEDOUT);

	pthread_mutex_lock (&target->run_cond.mut);
	while (target->run_command == qdbc_none) {
		pthread_cond_wait (&target->run_cond.rcond, &target->run_cond.mut);
	}
	// don't care about the command: can't do anything but exit
	target->run_command = qdbc_none;
	pthread_mutex_unlock (&target->run_cond.mut);

	// signal that some error occured
	target->thread->return_code = -2;
	// return directly to run_progs
	Sys_longjmp (target->thread->jmpbuf);
}

static void
qdb_event_name (progs_t *pr, void *_res)
{
	qfZoneScoped (true);
	int         event = P_INT (pr, 0);

	R_STRING (pr) = 0;
	if (event >= 0 && event <= prd_error) {
		RETURN_STRING (pr, prdebug_names[event]);
	}
}

static void
qdb_load_progs (progs_t *pr, void *_res)
{
	qfZoneScoped (true);
	auto debug = (qwaq_debug_t *) _res;
	auto fname = P_GSTRING (pr, 0);

	if (!debug->init_funcs) {
		Sys_Error ("init_funcs not set");
	}

	size_t      memsize = 128 * 1024 * 1024;
	auto hunk = Hunk_Init (Sys_Alloc (memsize), memsize);

	qwaq_thread_t *thread = Hunk_Alloc (hunk, sizeof (*thread));

	char *arg0 = Hunk_Alloc (hunk, strlen (fname) + 1);
	strcpy (arg0, fname);

	*thread = (qwaq_thread_t) {
		.thread_index = debug->target_threads.size,
		.args = DARRAY_STATIC_INIT (8),
		.progsinit = debug->init_funcs,
		.hunk_size = memsize,
		.hunk = hunk,
	};
	DARRAY_APPEND (&thread->args, arg0);

	DARRAY_APPEND (&debug->target_threads, thread);
	qwaq_progs_t *qp = malloc (sizeof (*qp));
	// Have pre_debug_handler called on progs events until the target progs
	// are loaded. This catches errors during loading. The target's load
	// function (qwaq_target_load) hooks up the main event handler when
	// it runs, which is arranged to be after all other load funcs via
	// QWAQ_Debug_SetFuncs.
	// NOTE: qwaq_target_load free's qp
	*qp = (qwaq_progs_t) {
		.thread = thread,
		.debug_handler = pre_debug_handler,
		.debug_data = qp,
		.data = debug,
	};
	start_progs_thread (qp);
}

static void
qdb_set_trace (progs_t *pr, void *_res)
{
	qfZoneScoped (true);
	__auto_type debug = (qwaq_debug_t *) _res;
	pr_ptr_t    handle = P_INT (pr, 0);
	int         state = P_INT (pr, 1);
	qwaq_target_t *target = get_target (debug, __FUNCTION__, handle);
	progs_t    *tpr = target->pr;

	tpr->pr_trace = state;
}

static void
qdb_set_stepping (progs_t *pr, void *_res)
{
	qfZoneScoped (true);
	__auto_type debug = (qwaq_debug_t *) _res;
	pr_ptr_t    handle = P_INT (pr, 0);
	int         state = P_INT (pr, 1);
	qwaq_target_t *target = get_target (debug, __FUNCTION__, handle);

	target->stepping = state;
}

static void
qdb_set_breakpoint (progs_t *pr, void *_res)
{
	qfZoneScoped (true);
	__auto_type debug = (qwaq_debug_t *) _res;
	pr_ptr_t    handle = P_INT (pr, 0);
	unsigned    staddr = P_INT (pr, 1);
	qwaq_target_t *target = get_target (debug, __FUNCTION__, handle);
	progs_t    *tpr = target->pr;

	if (staddr >= tpr->progs->statements.count) {
		R_INT (pr) = -1;
		return;
	}
	int         set = (tpr->pr_statements[staddr].op & OP_BREAK) != 0;
	tpr->pr_statements[staddr].op |= OP_BREAK;
	R_INT (pr) = set;
}

static void
qdb_clear_breakpoint (progs_t *pr, void *_res)
{
	qfZoneScoped (true);
	__auto_type debug = (qwaq_debug_t *) _res;
	pr_ptr_t    handle = P_INT (pr, 0);
	unsigned    staddr = P_UINT (pr, 1);
	qwaq_target_t *target = get_target (debug, __FUNCTION__, handle);
	progs_t    *tpr = target->pr;

	if (staddr >= tpr->progs->statements.count) {
		R_INT (pr) = -1;
		return;
	}
	tpr->pr_statements[staddr].op &= ~OP_BREAK;
	R_INT (pr) = 0;
}

static void
qdb_set_watchpoint (progs_t *pr, void *_res)
{
	qfZoneScoped (true);
	__auto_type debug = (qwaq_debug_t *) _res;
	pr_ptr_t    handle = P_INT (pr, 0);
	pr_ptr_t    offset = P_UINT (pr, 1);
	qwaq_target_t *target = get_target (debug, __FUNCTION__, handle);
	progs_t    *tpr = target->pr;

	if (offset >= tpr->globals_size) {
		R_INT (pr) = -1;
		return;
	}
	tpr->watch = &tpr->pr_globals[offset];
	R_INT (pr) = 0;
}

static void
qdb_clear_watchpoint (progs_t *pr, void *_res)
{
	qfZoneScoped (true);
	__auto_type debug = (qwaq_debug_t *) _res;
	pr_ptr_t    handle = P_INT (pr, 0);
	qwaq_target_t *target = get_target (debug, __FUNCTION__, handle);
	progs_t    *tpr = target->pr;

	tpr->watch = 0;
	R_INT (pr) = 0;
}

static void
qdb_continue (progs_t *pr, void *_res)
{
	qfZoneScoped (true);
	__auto_type debug = (qwaq_debug_t *) _res;
	pr_ptr_t    handle = P_INT (pr, 0);
	qwaq_target_t *target = get_target (debug, __FUNCTION__, handle);

	pthread_mutex_lock (&target->run_cond.mut);
	target->run_command = qdbc_run;
	pthread_cond_signal (&target->run_cond.rcond);
	pthread_mutex_unlock (&target->run_cond.mut);
}

static void
qdb_until_new_line (progs_t *pr, void *_res)
{
	qfZoneScoped (true);
	__auto_type debug = (qwaq_debug_t *) _res;
	pr_ptr_t    handle = P_INT (pr, 0);
	qwaq_target_t *target = get_target (debug, __FUNCTION__, handle);

	target->state = get_state (target->pr);
	target->go_fast = true;
}

static void
qdb_until_function (progs_t *pr, void *_res)
{
	qfZoneScoped (true);
	__auto_type debug = (qwaq_debug_t *) _res;
	pr_ptr_t    handle = P_INT (pr, 0);
	qwaq_target_t *target = get_target (debug, __FUNCTION__, handle);

	target->until_function = P_INT (pr, 1);
	target->go_fast = true;
}

static void
qdb_until_depth (progs_t *pr, void *_res)
{
	qfZoneScoped (true);
	__auto_type debug = (qwaq_debug_t *) _res;
	pr_ptr_t    handle = P_INT (pr, 0);
	qwaq_target_t *target = get_target (debug, __FUNCTION__, handle);

	target->depth = P_INT (pr, 1);
	target->go_fast = true;
}

static void
qdb_terminate (progs_t *pr, void *_res)
{
	qfZoneScoped (true);
	__auto_type debug = (qwaq_debug_t *) _res;
	pr_ptr_t    handle = P_INT (pr, 0);
	qwaq_target_t *target = get_target (debug, __FUNCTION__, handle);

	pthread_mutex_lock (&target->run_cond.mut);
	target->run_command = qdbc_quit;
	pthread_cond_signal (&target->run_cond.rcond);
	pthread_mutex_unlock (&target->run_cond.mut);
}

static void
qdb_delete_target (progs_t *pr, void *_res)
{
	qfZoneScoped (true);
	__auto_type debug = (qwaq_debug_t *) _res;
	pr_ptr_t    handle = P_INT (pr, 0);
	qwaq_target_t *target = get_target (debug, __FUNCTION__, handle);

	if (target->thread->thread_index) {
		int index = target->thread->thread_index;
		auto thread = debug->target_threads.a[index];
		debug->target_threads.a[index] = nullptr;
		qdb_continue (pr, debug);
		pthread_join (thread->thread_id, 0);

		Sys_Free (thread->hunk, thread->hunk_size);
	}
	target_free (target->debugger, target);
}

static void
qdb_get_state (progs_t *pr, void *_res)
{
	qfZoneScoped (true);
	__auto_type debug = (qwaq_debug_t *) _res;
	pr_ptr_t    handle = P_INT (pr, 0);
	qwaq_target_t *target = get_target (debug, __FUNCTION__, handle);
	progs_t    *tpr = target->pr;

	if (!tpr->progs) {
		R_PACKED (pr, qdb_state_t) = (qdb_state_t) {
			.staddr = ~0,
			.func = ~0,
			.line = ~0,
		};
		return;
	}

	auto state = get_state (tpr);
	//FIXME file is a permanent string. dynamic would be better
	//but they're not merged (and would need refcounting)
	state.file = PR_SetString (pr, PR_GetString (tpr, state.file));
	R_PACKED (pr, qdb_state_t) = state;
}

static void
qdb_get_stack_depth (progs_t *pr, void *_res)
{
	qfZoneScoped (true);
	__auto_type debug = (qwaq_debug_t *) _res;
	pr_ptr_t    handle = P_INT (pr, 0);
	qwaq_target_t *target = get_target (debug, __FUNCTION__, handle);
	progs_t    *tpr = target->pr;

	R_INT (pr) = tpr->pr_depth;
}

static void
qdb_get_stack (progs_t *pr, void *_res)
{
	qfZoneScoped (true);
	__auto_type debug = (qwaq_debug_t *) _res;
	pr_ptr_t    handle = P_INT (pr, 0);
	qwaq_target_t *target = get_target (debug, __FUNCTION__, handle);
	progs_t    *tpr = target->pr;
	int         count = tpr->pr_depth;

	R_POINTER (pr) = 0;
	if (count > 0) {
		size_t      size = count * sizeof (qdb_stack_t);
		pr_string_t stack_block = PR_AllocTempBlock (pr, size);
		__auto_type stack = (qdb_stack_t *) PR_GetString (pr, stack_block);

		for (int i = 0; i < count; i++) {
			stack[i].staddr = tpr->pr_stack[i].staddr;
			stack[i].func = tpr->pr_stack[i].func - tpr->pr_xfunction;
			//XXX temp strings (need access somehow)
		}
		R_POINTER (pr) = PR_SetPointer (pr, stack);
	}
}

static void
qdb_get_event (progs_t *pr, void *_res)
{
	qfZoneScoped (true);
	__auto_type debug = (qwaq_debug_t *) _res;
	pr_ptr_t    handle = P_INT (pr, 0);
	qwaq_target_t *target = get_target (debug, __FUNCTION__, handle);
	__auto_type event = &P_STRUCT (pr, qdb_event_t, 1);

	memset (event, 0, sizeof (*event));
	event->what = target->event;
	switch (event->what) {
		case prd_sub_enter:
		case prd_func_enter:
		case prd_func_exit:
			event->function = *(pr_func_t *) target->param;
			break;
		case prd_run_error:
		case prd_error:
			event->message = PR_SetReturnString (pr, (char *) target->param);
			break;
		case prd_begin:
			event->function = *(pr_func_t *) target->param;
			break;
		case prd_terminate:
			event->exit_code = *(int *) target->param;
			break;
		case prd_trace:
		case prd_break_point:
		case prd_watch_point:
		case prd_sub_exit:
		case prd_none:
			break;
	}
	R_INT (pr) = target->event != prd_none;
}

static void
qdb_get_data (progs_t *pr, void *_res)
{
	qfZoneScoped (true);
	__auto_type debug = (qwaq_debug_t *) _res;
	pr_ptr_t    handle = P_INT (pr, 0);
	qwaq_target_t *target = get_target (debug, __FUNCTION__, handle);
	progs_t    *tpr = target->pr;
	pr_ptr_t    srcoff = P_POINTER (pr, 1);
	unsigned    length = P_UINT (pr, 2);
	pr_ptr_t    dstoff = P_POINTER(pr, 3);

	pr_type_t  *src = PR_GetPointer(tpr, srcoff);
	pr_type_t  *dst = PR_GetPointer(pr, dstoff);

	if (srcoff >= tpr->globals_size || srcoff + length > tpr->globals_size) {
		R_INT (pr) = -1;
		return;
	}
	if (dstoff >= pr->globals_size || dstoff + length > pr->globals_size) {
		R_INT (pr) = -1;
		return;
	}
	memcpy (dst, src, length * sizeof (pr_type_t));
	R_INT (pr) = 0;
}

static void
qdb_get_string (progs_t *pr, void *_res)
{
	qfZoneScoped (true);
	__auto_type debug = (qwaq_debug_t *) _res;
	pr_ptr_t    handle = P_INT (pr, 0);
	qwaq_target_t *target = get_target (debug, __FUNCTION__, handle);
	progs_t    *tpr = target->pr;
	pr_string_t string = P_STRING (pr, 1);

	R_STRING (pr) = 0;
	if (PR_StringValid (tpr, string)) {
		RETURN_STRING (pr, PR_GetString (tpr, string));
	}
}

static void
qdb_get_file_path (progs_t *pr, void *_res)
{
	qfZoneScoped (true);
	__auto_type debug = (qwaq_debug_t *) _res;
	pr_ptr_t    handle = P_INT (pr, 0);
	qwaq_target_t *target = get_target (debug, __FUNCTION__, handle);
	progs_t    *tpr = target->pr;
	const char *file = P_GSTRING (pr, 1);
	const char *basedir = PR_Debug_GetBaseDirectory (tpr, file);

	if (basedir) {
		size_t      baselen = strlen (basedir);
		size_t      filelen = strlen (file);
		char       *path = alloca (baselen + filelen + 2);
		strcpy (path, basedir);
		path[baselen] = '/';
		strcpy (path + baselen + 1, file);
		path = QFS_CompressPath (path);
		RETURN_STRING (pr, path);
		free (path);
	} else {
		R_STRING (pr) = P_STRING (pr, 1);
	}
}

static void
qdb_find_string (progs_t *pr, void *_res)
{
	qfZoneScoped (true);
	__auto_type debug = (qwaq_debug_t *) _res;
	pr_ptr_t    handle = P_INT (pr, 0);
	qwaq_target_t *target = get_target (debug, __FUNCTION__, handle);
	progs_t    *tpr = target->pr;
	const char *str = P_GSTRING (pr, 1);

	R_INT (pr) = PR_FindString (tpr, str);
}

static void
qdb_find_global (progs_t *pr, void *_res)
{
	qfZoneScoped (true);
	__auto_type debug = (qwaq_debug_t *) _res;
	pr_ptr_t    handle = P_INT (pr, 0);
	qwaq_target_t *target = get_target (debug, __FUNCTION__, handle);
	progs_t    *tpr = target->pr;
	const char *name = P_GSTRING (pr, 1);
	pr_def_t   *def = PR_FindGlobal (tpr, name);

	if (def) {
		R_PACKED (pr, qdb_def_t).type_size = (def->size << 16) | def->type;
		R_PACKED (pr, qdb_def_t).offset = def->ofs;
		R_PACKED (pr, qdb_def_t).name = def->name;
		R_PACKED (pr, qdb_def_t).type_encoding = def->type_encoding;
	} else {
		memset (&R_PACKED (pr, qdb_def_t), 0, sizeof (qdb_def_t));
	}
}

static void
qdb_find_field (progs_t *pr, void *_res)
{
	qfZoneScoped (true);
	__auto_type debug = (qwaq_debug_t *) _res;
	pr_ptr_t    handle = P_INT (pr, 0);
	qwaq_target_t *target = get_target (debug, __FUNCTION__, handle);
	progs_t    *tpr = target->pr;
	const char *name = P_GSTRING (pr, 1);
	pr_def_t   *def = PR_FindField (tpr, name);

	if (def) {
		R_PACKED (pr, qdb_def_t).type_size = (def->size << 16) | def->type;
		R_PACKED (pr, qdb_def_t).offset = def->ofs;
		R_PACKED (pr, qdb_def_t).name = def->name;
		R_PACKED (pr, qdb_def_t).type_encoding = def->type_encoding;
	} else {
		memset (&R_PACKED (pr, qdb_def_t), 0, sizeof (qdb_def_t));
	}
}

static void
return_function (progs_t *pr, dfunction_t *func)
{
	qfZoneScoped (true);
	R_POINTER (pr) = 0;
	if (func) {
		__auto_type f
			= (qdb_function_t *) PR_Zone_Malloc (pr, sizeof (qdb_function_t));
		f->staddr = func->first_statement;
		f->local_data = func->params_start;
		f->local_size = func->locals;
		f->profile = func->profile;
		f->name = func->name;
		f->file = func->file;
		f->num_params = func->numparams;
		R_POINTER (pr) = PR_SetPointer (pr, f);
	}
}

static void
qdb_find_function (progs_t *pr, void *_res)
{
	qfZoneScoped (true);
	__auto_type debug = (qwaq_debug_t *) _res;
	pr_ptr_t    handle = P_INT (pr, 0);
	qwaq_target_t *target = get_target (debug, __FUNCTION__, handle);
	progs_t    *tpr = target->pr;
	const char *name = P_GSTRING (pr, 1);
	dfunction_t *func = PR_FindFunction (tpr, name);

	return_function (pr, func);
}

static void
qdb_get_function (progs_t *pr, void *_res)
{
	qfZoneScoped (true);
	__auto_type debug = (qwaq_debug_t *) _res;
	pr_ptr_t    handle = P_INT (pr, 0);
	qwaq_target_t *target = get_target (debug, __FUNCTION__, handle);
	progs_t    *tpr = target->pr;
	pr_uint_t   fnum = P_INT (pr, 1);
	dfunction_t *func = tpr->pr_functions + fnum;

	if (fnum >= tpr->progs->functions.count) {
		func = 0;
	}
	return_function (pr, func);
}

static void
return_auxfunction (progs_t *pr, pr_auxfunction_t *auxfunc)
{
	qfZoneScoped (true);
	R_POINTER (pr) = 0;
	if (auxfunc) {
		__auto_type f
			= (qdb_auxfunction_t *) PR_Zone_Malloc (pr,
												sizeof (qdb_auxfunction_t));
		f->function = auxfunc->function;
		f->source_line = auxfunc->source_line;
		f->line_info = auxfunc->line_info;
		f->local_defs = auxfunc->local_defs;
		f->num_locals = auxfunc->num_locals;
		f->return_type = auxfunc->return_type;
		R_POINTER (pr) = PR_SetPointer (pr, f);
	}
}

static void
qdb_find_auxfunction (progs_t *pr, void *_res)
{
	qfZoneScoped (true);
	__auto_type debug = (qwaq_debug_t *) _res;
	pr_ptr_t    handle = P_INT (pr, 0);
	qwaq_target_t *target = get_target (debug, __FUNCTION__, handle);
	progs_t    *tpr = target->pr;
	const char *name = P_GSTRING (pr, 1);
	dfunction_t *func = PR_FindFunction (tpr, name);
	pr_uint_t   fnum = func - tpr->pr_functions;
	pr_auxfunction_t *auxfunc = PR_Debug_MappedAuxFunction (tpr, fnum);

	if (fnum >= tpr->progs->functions.count) {
		func = 0;
	}
	return_auxfunction (pr, auxfunc);
}

static void
qdb_get_auxfunction (progs_t *pr, void *_res)
{
	qfZoneScoped (true);
	__auto_type debug = (qwaq_debug_t *) _res;
	pr_ptr_t    handle = P_INT (pr, 0);
	qwaq_target_t *target = get_target (debug, __FUNCTION__, handle);
	progs_t    *tpr = target->pr;
	pr_uint_t   fnum = P_UINT (pr, 1);
	pr_auxfunction_t *auxfunc = PR_Debug_MappedAuxFunction (tpr, fnum);

	return_auxfunction (pr, auxfunc);
}

static void
qdb_get_local_defs (progs_t *pr, void *_res)
{
	qfZoneScoped (true);
	__auto_type debug = (qwaq_debug_t *) _res;
	pr_ptr_t    handle = P_INT (pr, 0);
	qwaq_target_t *target = get_target (debug, __FUNCTION__, handle);
	progs_t    *tpr = target->pr;
	pr_uint_t   fnum = P_UINT (pr, 1);
	pr_auxfunction_t *auxfunc = PR_Debug_MappedAuxFunction (tpr, fnum);

	R_POINTER (pr) = 0;
	if (auxfunc && auxfunc->num_locals) {
		pr_def_t   *defs = PR_Debug_LocalDefs (tpr, auxfunc);
		__auto_type qdefs
			= (qdb_def_t *) PR_Zone_Malloc (pr,
								auxfunc->num_locals * sizeof (qdb_def_t));
		for (unsigned i = 0; i < auxfunc->num_locals; i++) {
			qdefs[i].type_size = (defs[i].size << 16) | defs[i].type;
			qdefs[i].offset = defs[i].ofs;
			qdefs[i].name = defs[i].name;
			qdefs[i].type_encoding = defs[i].type_encoding;
		}
		R_POINTER (pr) = PR_SetPointer (pr, qdefs);
	}
}

static void
qdb_get_source_line_addr (progs_t *pr, void *_res)
{
	qfZoneScoped (true);
	__auto_type debug = (qwaq_debug_t *) _res;
	pr_ptr_t    handle = P_INT (pr, 0);
	qwaq_target_t *target = get_target (debug, __FUNCTION__, handle);
	progs_t    *tpr = target->pr;
	const char *file = P_GSTRING (pr, 1);
	pr_uint_t   line = P_UINT (pr, 2);

	R_UINT (pr) = PR_FindSourceLineAddr (tpr, file, line);
}

static void
qdb_has_data_stack (progs_t *pr, void *_res)
{
	qfZoneScoped (true);
	__auto_type debug = (qwaq_debug_t *) _res;
	pr_ptr_t    handle = P_INT (pr, 0);
	qwaq_target_t *target = get_target (debug, __FUNCTION__, handle);
	progs_t    *tpr = target->pr;

	R_INT (pr) = tpr->progs->version == PROG_VERSION;
}

static void
qdb_get_frame_addr (progs_t *pr, void *_res)
{
	qfZoneScoped (true);
	__auto_type debug = (qwaq_debug_t *) _res;
	pr_ptr_t    handle = P_INT (pr, 0);
	qwaq_target_t *target = get_target (debug, __FUNCTION__, handle);
	progs_t    *tpr = target->pr;

	R_UINT (pr) = 0;

	if (tpr->progs->version == PROG_VERSION) {
		if (tpr->pr_depth) {
			prstack_t  *frame = tpr->pr_stack + tpr->pr_depth - 1;
			R_UINT (pr) = frame->stack_ptr;
		}
	}
}

#define bi(x,np,params...) {#x, x, -1, np, {params}}
#define p(type) PR_PARAM(type)
static builtin_t builtins[] = {
	bi(qdb_event_name,           1, p(int)),
	bi(qdb_load_progs,           1, p(string)),
	bi(qdb_set_trace,            2, p(int), p(int)),
	bi(qdb_set_stepping,         2, p(int), p(int)),
	bi(qdb_set_breakpoint,       2, p(int), p(uint)),
	bi(qdb_clear_breakpoint,     2, p(int), p(uint)),
	bi(qdb_set_watchpoint,       2, p(int), p(uint)),
	bi(qdb_clear_watchpoint,     1, p(int)),
	bi(qdb_continue,             1, p(int)),
	bi(qdb_until_new_line,       1, p(int)),
	bi(qdb_until_function,       1, p(int), p(uint)),
	bi(qdb_until_depth,          1, p(int), p(int)),
	bi(qdb_terminate,            1, p(int)),
	bi(qdb_delete_target,        1, p(int)),
	bi(qdb_get_state,            1, p(int)),
	bi(qdb_get_stack_depth,      1, p(int)),
	bi(qdb_get_stack,            1, p(int)),
	bi(qdb_get_event,            2, p(int), p(ptr)),
	bi(qdb_get_data,             4, p(int), p(uint), p(uint), p(ptr)),
	{"qdb_get_string|{tag qdb_target_s$}I",	qdb_get_string,	-1, 1, {p(uint)}},
	{"qdb_get_string|{tag qdb_target_s$}*",	qdb_get_string,	-1, 1, {p(string)}},
	bi(qdb_get_file_path,        2, p(int), p(string)),
	bi(qdb_find_string,          2, p(int), p(string)),
	bi(qdb_find_global,          2, p(int), p(string)),
	bi(qdb_find_field,           2, p(int), p(string)),
	bi(qdb_find_function,        2, p(int), p(string)),
	bi(qdb_get_function,         2, p(int), p(uint)),
	bi(qdb_find_auxfunction,     2, p(int), p(string)),
	bi(qdb_get_auxfunction,      2, p(int), p(uint)),
	bi(qdb_get_local_defs,       2, p(int), p(uint)),
	bi(qdb_get_source_line_addr, 3, p(int), p(string), p(uint)),
	bi(qdb_has_data_stack,       1, p(int)),
	bi(qdb_get_frame_addr,       1, p(int)),
	{}
};

void
QWAQ_Debug_SetFuncs (progs_t *pr, progsinit_f *funcs)
{
	qfZoneScoped (true);
	auto debug = (qwaq_debug_t *) PR_Resources_Find (pr, "qwaq-debug");
	int count = 0;
	for (auto f = funcs; *f; f++, count++) continue;
	debug->init_funcs = malloc (sizeof (progsinit_f[count + 2]));
	for (int i = 0; i < count; i++) {
		debug->init_funcs[i] = funcs[i];
	}
	debug->init_funcs[count] = QWAQ_DebugTarget_Init;
	debug->init_funcs[count + 1] = nullptr;
}

void
QWAQ_Debug_SetEvent (progs_t *pr, qwaq_debug_handler_f send, void *data)
{
	qfZoneScoped (true);
	auto debug = (qwaq_debug_t *) PR_Resources_Find (pr, "qwaq-debug");
	debug->event_handler = send;
	debug->event_data = data;
}

void
QWAQ_Debug_Init (progs_t *pr)
{
	qfZoneScoped (true);
	qwaq_debug_t *debug = malloc (sizeof (*debug));

	*debug = (qwaq_debug_t) {
		.pr = pr,
		.target_threads = DARRAY_STATIC_INIT (4),
	};
	DARRAY_APPEND (&debug->target_threads, nullptr);

	PR_AddLoadFunc (pr, qwaq_debug_load);
	PR_Resources_Register (pr, "qwaq-debug", debug, qwaq_debug_clear,
						   qwaq_debug_destroy);
	PR_RegisterBuiltins (pr, builtins, debug);
}

void
QWAQ_DebugTarget_Init (progs_t *pr)
{
	qfZoneScoped (true);
	PR_AddLoadFunc (pr, qwaq_target_load);
	PR_Resources_Register (pr, "qwaq-target", 0, qwaq_target_clear,
						   qwaq_target_destroy);
}
