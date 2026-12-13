/*
	pr_v6_opcodes.c

	Opcode table and checking for v6+ progs.

	Copyright (C) 1996-1997  Id Software, Inc.
	Copyright (C) 2001 Bill Currie <bill@taniwha.org>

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

#ifdef HAVE_STRING_H
# include "string.h"
#endif
#ifdef HAVE_STRINGS_H
# include "strings.h"
#endif

#include "QF/cvar.h"
#include "QF/progs.h"
#include "QF/sys.h"

#include "QF/progs/pr_comp.h"

#include "compat.h"

// default format is "%Ga, %Gb, %gc"
// V  global_string, contents, void
// G  global_string, contents
// g  global_string, no contents
// s  as short
// O  address + short
// P  function parameter
// F  function (must come before any P)
// R  return value
// E  entity + field (%Eab)
// M  addressing mode, contents
// m  addressing mode, no contents
//      takes operand (a,b,c,o (opcode)) and right shift(hex). always masked
//        by 3
//      %Mc5 -> contents, operand c, shift right 5 bits
//      %mo2 -> no contents, opcode, shift right 2 bits
//      %mo0 -> no contents, opcode, no shift
//      always uses a and b for the address calculation (Ruamoko convention))
//
// a  operand a
// b  operand b
// c  operand c
// o  opcode
// x  place holder for P (padding)
// 0-7 parameter index (for P)
VISIBLE const v6_opcode_t pr_v6_opcodes[] = {
	// OP_DONE_v6 is actually the same as OP_RETURN_v6, the types are bogus
	[OP_DONE_v6] = {"done", "done",
	 ev_entity, ev_field, ev_void,
	 PROG_ID_VERSION,
	 "%Va",
	},

	[OP_MUL_F_v6] = {"mul", "mul.f",
	 ev_float, ev_float, ev_float,
	 PROG_ID_VERSION,
	},
	[OP_MUL_V_v6] = {"vdot", "mul.v",
	 ev_vector, ev_vector, ev_float,
	 PROG_ID_VERSION,
	},
	[OP_MUL_FV_v6] = {"scale", "mul.fv",
	 ev_float, ev_vector, ev_vector,
	 PROG_ID_VERSION,
	},
	[OP_MUL_VF_v6] = {"scale", "mul.vf",
	 ev_vector, ev_float, ev_vector,
	 PROG_ID_VERSION,
	},

	[OP_DIV_F_v6] = {"div", "div.f",
	 ev_float, ev_float, ev_float,
	 PROG_ID_VERSION,
	},

	[OP_ADD_F_v6] = {"add", "add.f",
	 ev_float, ev_float, ev_float,
	 PROG_ID_VERSION,
	},
	[OP_ADD_V_v6] = {"add", "add.v",
	 ev_vector, ev_vector, ev_vector,
	 PROG_ID_VERSION,
	},

	[OP_SUB_F_v6] = {"sub", "sub.f",
	 ev_float, ev_float, ev_float,
	 PROG_ID_VERSION,
	},
	[OP_SUB_V_v6] = {"sub", "sub.v",
	 ev_vector, ev_vector, ev_vector,
	 PROG_ID_VERSION,
	},

	[OP_EQ_F_v6] = {"eq", "eq.f",
	 ev_float, ev_float, ev_int,
	 PROG_ID_VERSION,
	},
	[OP_EQ_V_v6] = {"eq", "eq.v",
	 ev_vector, ev_vector, ev_int,
	 PROG_ID_VERSION,
	},
	[OP_EQ_S_v6] = {"eq", "eq.s",
	 ev_string, ev_string, ev_int,
	 PROG_ID_VERSION,
	},
	[OP_EQ_E_v6] = {"eq", "eq.e",
	 ev_entity, ev_entity, ev_int,
	 PROG_ID_VERSION,
	},
	[OP_EQ_FN_v6] = {"eq", "eq.fn",
	 ev_func, ev_func, ev_int,
	 PROG_ID_VERSION,
	},

	[OP_NE_F_v6] = {"ne", "ne.f",
	 ev_float, ev_float, ev_int,
	 PROG_ID_VERSION,
	},
	[OP_NE_V_v6] = {"ne", "ne.v",
	 ev_vector, ev_vector, ev_int,
	 PROG_ID_VERSION,
	},
	[OP_NE_S_v6] = {"cmp", "ne.s",
	 ev_string, ev_string, ev_int,
	 PROG_ID_VERSION,
	},
	[OP_NE_E_v6] = {"ne", "ne.e",
	 ev_entity, ev_entity, ev_int,
	 PROG_ID_VERSION,
	},
	[OP_NE_FN_v6] = {"ne", "ne.fn",
	 ev_func, ev_func, ev_int,
	 PROG_ID_VERSION,
	},

	[OP_LE_F_v6] = {"le", "le.f",
	 ev_float, ev_float, ev_int,
	 PROG_ID_VERSION,
	},
	[OP_GE_F_v6] = {"ge", "ge.f",
	 ev_float, ev_float, ev_int,
	 PROG_ID_VERSION,
	},
	[OP_LT_F_v6] = {"lt", "lt.f",
	 ev_float, ev_float, ev_int,
	 PROG_ID_VERSION,
	},
	[OP_GT_F_v6] = {"gt", "gt.f",
	 ev_float, ev_float, ev_int,
	 PROG_ID_VERSION,
	},

	[OP_LOAD_F_v6] = {"load", "load.f",
	 ev_entity, ev_field, ev_float,
	 PROG_ID_VERSION,
	 "%Ga.%Gb(%Ec), %gc",//FIXME %E more flexible?
	},
	[OP_LOAD_V_v6] = {"load", "load.v",
	 ev_entity, ev_field, ev_vector,
	 PROG_ID_VERSION,
	 "%Ga.%Gb(%Ec), %gc",
	},
	[OP_LOAD_S_v6] = {"load", "load.s",
	 ev_entity, ev_field, ev_string,
	 PROG_ID_VERSION,
	 "%Ga.%Gb(%Ec), %gc",
	},
	[OP_LOAD_ENT_v6] = {"load", "load.ent",
	 ev_entity, ev_field, ev_entity,
	 PROG_ID_VERSION,
	 "%Ga.%Gb(%Ec), %gc",
	},
	[OP_LOAD_FLD_v6] = {"load", "load.fld",
	 ev_entity, ev_field, ev_field,
	 PROG_ID_VERSION,
	 "%Ga.%Gb(%Ec), %gc",
	},
	[OP_LOAD_FN_v6] = {"load", "load.fn",
	 ev_entity, ev_field, ev_func,
	 PROG_ID_VERSION,
	 "%Ga.%Gb(%Ec), %gc",
	},

	[OP_ADDRESS_v6] = {"lea", "address",
	 ev_entity, ev_field, ev_ptr,
	 PROG_ID_VERSION,
	 "%Ga.%Gb(%Ec), %gc",
	},

	[OP_STORE_F_v6] = {"assign", "store.f",
	 ev_float, ev_float, ev_invalid,
	 PROG_ID_VERSION,
	 "%Ga, %gb",
	},
	[OP_STORE_V_v6] = {"assign", "store.v",
	 ev_vector, ev_vector, ev_invalid,
	 PROG_ID_VERSION,
	 "%Ga, %gb",
	},
	[OP_STORE_S_v6] = {"assign", "store.s",
	 ev_string, ev_string, ev_invalid,
	 PROG_ID_VERSION,
	 "%Ga, %gb",
	},
	[OP_STORE_ENT_v6] = {"assign", "store.ent",
	 ev_entity, ev_entity, ev_invalid,
	 PROG_ID_VERSION,
	 "%Ga, %gb",
	},
	[OP_STORE_FLD_v6] = {"assign", "store.fld",
	 ev_field, ev_field, ev_invalid,
	 PROG_ID_VERSION,
	 "%Ga, %gb",
	},
	[OP_STORE_FN_v6] = {"assign", "store.fn",
	 ev_func, ev_func, ev_invalid,
	 PROG_ID_VERSION,
	 "%Ga, %gb",
	},

	[OP_STOREP_F_v6] = {"store", "storep.f",
	 ev_float, ev_ptr, ev_invalid,
	 PROG_ID_VERSION,
	 "%Ga, *%Gb",
	},
	[OP_STOREP_V_v6] = {"store", "storep.v",
	 ev_vector, ev_ptr, ev_invalid,
	 PROG_ID_VERSION,
	 "%Ga, *%Gb",
	},
	[OP_STOREP_S_v6] = {"store", "storep.s",
	 ev_string, ev_ptr, ev_invalid,
	 PROG_ID_VERSION,
	 "%Ga, *%Gb",
	},
	[OP_STOREP_ENT_v6] = {"store", "storep.ent",
	 ev_entity, ev_ptr, ev_invalid,
	 PROG_ID_VERSION,
	 "%Ga, *%Gb",
	},
	[OP_STOREP_FLD_v6] = {"store", "storep.fld",
	 ev_field, ev_ptr, ev_invalid,
	 PROG_ID_VERSION,
	 "%Ga, *%Gb",
	},
	[OP_STOREP_FN_v6] = {"store", "storep.fn",
	 ev_func, ev_ptr, ev_invalid,
	 PROG_ID_VERSION,
	 "%Ga, *%Gb",
	},

	[OP_RETURN_v6] = {"return", "return",
	 ev_void, ev_invalid, ev_invalid,
	 PROG_ID_VERSION,
	 "%Ra",
	},

	[OP_NOT_F_v6] = {"not", "not.f",
	 ev_float, ev_invalid, ev_int,
	 PROG_ID_VERSION,
	 "%Ga, %gc",
	},
	[OP_NOT_V_v6] = {"not", "not.v",
	 ev_vector, ev_invalid, ev_int,
	 PROG_ID_VERSION,
	 "%Ga, %gc",
	},
	[OP_NOT_S_v6] = {"not", "not.s",
	 ev_string, ev_invalid, ev_int,
	 PROG_ID_VERSION,
	 "%Ga, %gc",
	},
	[OP_NOT_ENT_v6] = {"not", "not.ent",
	 ev_entity, ev_invalid, ev_int,
	 PROG_ID_VERSION,
	 "%Ga, %gc",
	},
	[OP_NOT_FN_v6] = {"not", "not.fn",
	 ev_func, ev_invalid, ev_int,
	 PROG_ID_VERSION,
	 "%Ga, %gc",
	},

	[OP_IF_v6] = {"ifnz", "if",
	 ev_int, ev_short, ev_invalid,
	 PROG_ID_VERSION,
	 "%Ga branch %sb (%Ob)",
	},
	[OP_IFNOT_v6] = {"ifz", "ifnot",
	 ev_int, ev_short, ev_invalid,
	 PROG_ID_VERSION,
	 "%Ga branch %sb (%Ob)",
	},

// calls returns REG_RETURN
	[OP_CALL0_v6] = {"call0", "call0",
	 ev_func, ev_invalid, ev_invalid,
	 PROG_ID_VERSION,
	 "%Fa ()",
	},
	[OP_CALL1_v6] = {"call1", "call1",
	 ev_func, ev_invalid, ev_invalid,
	 PROG_ID_VERSION,
	 "%Fa (%P0x)",
	},
	[OP_CALL2_v6] = {"call2", "call2",
	 ev_func, ev_invalid, ev_invalid,
	 PROG_ID_VERSION,
	 "%Fa (%P0x, %P1x)",
	},
	[OP_CALL3_v6] = {"call3", "call3",
	 ev_func, ev_invalid, ev_invalid,
	 PROG_ID_VERSION,
	 "%Fa (%P0x, %P1x, %P2x)",
	},
	[OP_CALL4_v6] = {"call4", "call4",
	 ev_func, ev_invalid, ev_invalid,
	 PROG_ID_VERSION,
	 "%Fa (%P0x, %P1x, %P2x, %P3x)",
	},
	[OP_CALL5_v6] = {"call5", "call5",
	 ev_func, ev_invalid, ev_invalid,
	 PROG_ID_VERSION,
	 "%Fa (%P0x, %P1x, %P2x, %P3x, %P4x)",
	},
	[OP_CALL6_v6] = {"call6", "call6",
	 ev_func, ev_invalid, ev_invalid,
	 PROG_ID_VERSION,
	 "%Fa (%P0x, %P1x, %P2x, %P3x, %P4x, %P5x)",
	},
	[OP_CALL7_v6] = {"call7", "call7",
	 ev_func, ev_invalid, ev_invalid,
	 PROG_ID_VERSION,
	 "%Fa (%P0x, %P1x, %P2x, %P3x, %P4x, %P5x, %P6x)",
	},
	[OP_CALL8_v6] = {"call8", "call8",
	 ev_func, ev_invalid, ev_invalid,
	 PROG_ID_VERSION,
	 "%Fa (%P0x, %P1x, %P2x, %P3x, %P4x, %P5x, %P6x, %P7x)",
	},

	[OP_STATE_v6] = {"state", "state",
	 ev_float, ev_func, ev_invalid,
	 PROG_ID_VERSION,
	 "%Ga, %Gb",
	},

	[OP_GOTO_v6] = {"jump", "goto",
	 ev_short, ev_invalid, ev_invalid,
	 PROG_ID_VERSION,
	 "branch %sa (%Oa)",
	},

	[OP_AND_v6] = {"and", "and.f",
	 ev_float, ev_float, ev_int,
	 PROG_ID_VERSION,
	},
	[OP_OR_v6] = {"or", "or.f",
	 ev_float, ev_float, ev_int,
	 PROG_ID_VERSION,
	},

	[OP_BITAND_v6] = {"bitand", "bitand.f",
	 ev_float, ev_float, ev_float,
	 PROG_ID_VERSION,
	},
	[OP_BITOR_v6] = {"bitor", "bitor.f",
	 ev_float, ev_float, ev_float,
	 PROG_ID_VERSION,
	},

	// end of table
	[OP_v6_count] = {0}
};

const v6_opcode_t *
PR_v6_Opcode (pr_ushort_t opcode)
{
	size_t opcode_count = sizeof (pr_v6_opcodes) / sizeof (pr_v6_opcodes[0]);
	if (opcode >= opcode_count - 1) {
		return 0;
	}
	return &pr_v6_opcodes[opcode];
}

static inline void
check_branch (progs_t *pr, dstatement_t *st, const v6_opcode_t *op, short offset)
{
	pr_int_t    address = st - pr->pr_statements;

	address += offset;
	if (address < 0 || (pr_uint_t) address >= pr->progs->statements.count)
		PR_Error (pr, "PR_Check_Opcodes: invalid branch (statement %ld: %s)",
				  (long)(st - pr->pr_statements), op->opname);
}

static int
is_vector_parameter_store (progs_t *pr, dstatement_t *st,
						   unsigned short operand)
{
	int         i;

	if ((pr_opcode_v6_e) st->op != OP_STORE_V_v6)
		return 0;
	if (operand != st->a)
		return 0;
	for (i = 0; i < PR_MAX_PARAMS; i++)
		if (st->b == pr->pr_params[i] - pr->pr_globals)
			return 1;
	return 0;
}

#define ISDENORM(x) ((x) && !((x) & 0x7f800000))

static inline void
check_global (progs_t *pr, dstatement_t *st, const v6_opcode_t *op, etype_t type,
			  unsigned short operand, int check_denorm)
{
	const char *msg;
	pr_def_t   *def;

	switch (type) {
		case ev_short:
			break;
		case ev_invalid:
			if (operand) {
				msg = "non-zero global index in invalid operand";
				goto error;
			}
			break;
		default:
			if (operand + pr_type_size[type] / sizeof (pr_type_t)
				> pr->progs->globals.count) {
				if (operand >= pr->progs->globals.count
					|| !is_vector_parameter_store (pr, st, operand)) {
					msg = "out of bounds global index";
					goto error;
				}
			}
			if (type != ev_float || !check_denorm)
				break;
			if (!ISDENORM (G_INT (pr, operand))
				|| G_UINT(pr, operand) == 0x80000000)
				break;
			if ((def = PR_GlobalAtOfs (pr, operand))
				&& (def->type & ~DEF_SAVEGLOBAL) != ev_float) {
				// FTEqcc uses store.f parameters of most types :/
				break;
			}
			if (!pr->denorm_found) {
				pr->denorm_found = 1;
				if (pr_boundscheck) {
					Sys_Printf ("DENORMAL floats detected, these progs might "
								"not work. Good luck.\n");
					return;
				}
				msg = "DENORMAL float detected. These progs are probably "
					"using qccx arrays and integers. If just simple arrays "
					"are being used, then they should work, but if "
					"internal.qc is used, they most definitely will NOT. To "
					"allow these progs to be used, set pr_boundscheck to 1.";
				goto error;
			}
			break;
	}
	return;
error:
	PR_PrintStatement (pr, st, 0);
	PR_Error (pr, "PR_Check_Opcodes: %s (statement %ld: %s)", msg,
			  (long)(st - pr->pr_statements), op->opname);
}

int
PR_Check_v6_Opcodes (progs_t *pr)
{
	qfZoneScoped (true);
	const v6_opcode_t *op;
	dstatement_t *st;
	int         state_ok = 0;
	int         pushpop_ok = 0;
	pr_uint_t   i;

	if (pr->globals.ftime && pr->globals.self && pr->fields.nextthink != -1
		&& pr->fields.think != -1 && pr->fields.frame != -1) {
		state_ok = 1;
	}
	if (pr->globals.stack) {
		pushpop_ok = 1;
	}

	//FIXME need to decide if I really want to always do static bounds checking
	// the only problem is that it slows progs load a little, but it's the only
	// way to check for qccx' evil
	if (0 && !pr_boundscheck) {
		for (i = 0, st = pr->pr_statements; i < pr->progs->statements.count;
			 st++, i++) {
			pr_opcode_v6_e st_op = (pr_opcode_v6_e) st->op;
			op = PR_v6_Opcode (st_op);
			if (!op) {
				PR_Error (pr, "PR_Check_Opcodes: unknown opcode %d at "
						  "statement %ld", st_op,
						  (long)(st - pr->pr_statements));
			}
			if (st_op == OP_STATE_v6 && !state_ok) {
				PR_Error (pr, "PR_Check_Opcodes: %s used with missing fields "
						  "or globals", op->opname);
			}
			if ((strequal(op->name, "push") || strequal(op->name, "pop"))
				&& !pushpop_ok) {
				PR_Error (pr, "PR_Check_Opcodes: %s used with missing .stack "
						  "globals", op->opname);
			}
		}
	} else {
		for (i = 0, st = pr->pr_statements; i < pr->progs->statements.count;
			 st++, i++) {
			pr_opcode_v6_e st_op = (pr_opcode_v6_e) st->op;
			op = PR_v6_Opcode (st_op);
			if (!op) {
				PR_Error (pr, "PR_Check_Opcodes: unknown opcode %d at "
						  "statement %ld", st_op,
						  (long)(st - pr->pr_statements));
			}
			switch (st_op) {
				case OP_IF_v6:
				case OP_IFNOT_v6:
					check_global (pr, st, op, op->type_a, st->a, 1);
					check_branch (pr, st, op, st->b);
					break;
				case OP_GOTO_v6:
					check_branch (pr, st, op, st->a);
					break;
				case OP_DONE_v6:
				case OP_RETURN_v6:
					check_global (pr, st, op, ev_int, st->a, 1);
					check_global (pr, st, op, ev_void, st->b, 0);
					check_global (pr, st, op, ev_void, st->c, 0);
					break;
				case OP_STATE_v6:
					if (!state_ok) {
						PR_Error (pr, "PR_Check_Opcodes: %s used with missing "
								  "fields or globals", op->opname);
					}
					check_global (pr, st, op, op->type_a, st->a, 1);
					check_global (pr, st, op, op->type_b, st->b, 1);
					check_global (pr, st, op, op->type_c, st->c, 1);
					break;
				default:
					check_global (pr, st, op, op->type_a, st->a, 1);
					check_global (pr, st, op, op->type_b, st->b,
								  (op - pr_v6_opcodes) != OP_STORE_F_v6);
					check_global (pr, st, op, op->type_c, st->c, 0);
					break;
			}
		}
	}
	return 1;
}
