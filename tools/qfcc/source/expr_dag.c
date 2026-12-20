/*
	expr_dag.c

	Expression dag support code

	Copyright (C) 2023 Bill Currie <bill@taniwha.org>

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
#include <string.h>

#include "QF/darray.h"
#include "QF/dstring.h"
#include "QF/va.h"

#include "tools/qfcc/include/diagnostic.h"
#include "tools/qfcc/include/expr.h"
#include "tools/qfcc/include/symtab.h"
#include "tools/qfcc/include/type.h"

typedef struct DARRAY_TYPE (const expr_t *) exprset_t;
typedef struct DARRAY_TYPE (exprset_t) dagstack_t;

static exprset_t expr_dag = DARRAY_STATIC_INIT(32);
static dagstack_t expr_dag_stack = DARRAY_STATIC_INIT(4);

void
edag_push_state (void)
{
	DARRAY_APPEND (&expr_dag_stack, expr_dag);
	expr_dag = (exprset_t) DARRAY_STATIC_INIT(32);
}

void
edag_pop_state (void)
{
	if (!expr_dag_stack.size) {
		internal_error (0, "popped too many dag states");
	}
	expr_dag = DARRAY_REMOVE (&expr_dag_stack);
}

void
edag_flush (void)
{
	expr_dag.size = 0;
}

static size_t
edag_find_expr (const expr_t *expr)
{
	for (size_t i = 0; i < expr_dag.size; i++) {
		auto e = expr_dag.a[i];
		if (!e) {
			// the expression was removed
			continue;
		}
		if (e->type != expr->type || e->paren != expr->paren) {
			continue;
		}
		switch (expr->type) {
			case ex_count:
				internal_error (expr, "invalid expression type");
			case ex_error:
			case ex_label:
			case ex_labelref:
			case ex_state:
			case ex_bool:
			case ex_compound:
			case ex_memset:
			case ex_branch:
			case ex_message:
			case ex_functor:
			case ex_inout:
			case ex_return:
			case ex_adjstk:
			case ex_with:
			case ex_args:
			case ex_type:
			case ex_incop:
			case ex_decl:
			case ex_visibility:
			case ex_loop:
			case ex_select:
			case ex_switch:
			case ex_caselabel:
			case ex_process:
			case ex_range:
				// these are never put in the dag
				return -2;
			case ex_intrinsic:
				if (expr->intrinsic.is_pure) {
					int a, b;
					if (e->intrinsic.opcode != expr->intrinsic.opcode
						|| e->intrinsic.res_type != expr->intrinsic.res_type
						|| (a = list_count (&e->intrinsic.operands))
							!= (b = list_count (&expr->intrinsic.operands))
						|| e->intrinsic.extra != expr->intrinsic.extra) {
						break;
					}
					if (!a) {
						break;
					}
					const expr_t *la[a];
					const expr_t *lb[b];
					list_scatter (&e->intrinsic.operands, la);
					list_scatter (&expr->intrinsic.operands, lb);
					int j;
					for (j = 0; j < a; j++) {
						if (la[j] != lb[j]) {
							break;
						}
					}
					if (j < a) {
						continue;
					}
					return i;
				}
				break;
			case ex_list:
			case ex_block:
				if (has_function_call (expr)) {
					// FIXME const functions can be dagged (and pure if known to be safe)
					return -2;
				}
				return -2;	//FIXME
			case ex_expr:
				if (e->expr.type == expr->expr.type
					&& e->expr.op == expr->expr.op
					&& e->expr.commutative == expr->expr.commutative
					&& ((e->expr.e1 == expr->expr.e1
						 && e->expr.e2 == expr->expr.e2)
						|| (e->expr.commutative
							&& e->expr.e1 == expr->expr.e2
							&& e->expr.e2 == expr->expr.e1))) {
					return i;
				}
				break;
			case ex_uexpr:
				if (e->expr.type == expr->expr.type
					&& e->expr.op == expr->expr.op
					&& e->expr.e1 == expr->expr.e1) {
					return i;
				}
				break;
			case ex_def:
				if (e->def == expr->def) {
					return i;
				}
				break;
			case ex_symbol:
				if (e->symbol == expr->symbol) {
					return i;
				}
				break;
			case ex_temp:
				return -2; //FIXME
			case ex_vector:
				return -2; //FIXME
			case ex_selector:
				if (e->selector.sel_ref == expr->selector.sel_ref
					&& e->selector.sel == expr->selector.sel) {
					return i;
				}
				break;
			case ex_nil:
				if (e->nil == expr->nil) {
					return i;
				}
				break;
			case ex_value:
				if (e->value == expr->value && e->implicit == expr->implicit) {
					return i;
				}
				break;
			case ex_alias:
				if (e->alias.type == expr->alias.type
					&& e->alias.expr == expr->alias.expr
					&& e->alias.offset == expr->alias.offset) {
					return i;
				}
				break;
			case ex_address:
				if (e->address.type == expr->address.type
					&& e->address.lvalue == expr->address.lvalue
					&& e->address.offset == expr->address.offset) {
					return i;
				}
				break;
			case ex_offset:
				if (e->offset.member == expr->offset.member) {
					return i;
				}
				break;
			case ex_assign:
				return -2;	// FIXME?
			case ex_horizontal:
				if (e->hop.type == expr->hop.type
					&& e->hop.vec == expr->hop.vec
					&& e->hop.op == expr->hop.op) {
					return i;
				}
				break;
			case ex_swizzle:
				if (e->swizzle.type == expr->swizzle.type
					&& e->swizzle.src == expr->swizzle.src
					&& e->swizzle.source[0] == expr->swizzle.source[0]
					&& e->swizzle.source[1] == expr->swizzle.source[1]
					&& e->swizzle.source[2] == expr->swizzle.source[2]
					&& e->swizzle.source[3] == expr->swizzle.source[3]
					&& e->swizzle.neg == expr->swizzle.neg
					&& e->swizzle.zero == expr->swizzle.zero) {
					return i;
				}
				break;
			case ex_extend:
				if (e->extend.type == expr->extend.type
					&& e->extend.src == expr->extend.src
					&& e->extend.extend == expr->extend.extend
					&& e->extend.reverse == expr->extend.reverse) {
					return i;
				}
				break;
			case ex_multivec:
				return -2;	//FIXME ?
			case ex_cond:
				if (e->cond.test == expr->cond.test
					&& e->cond.true_expr == expr->cond.true_expr
					&& e->cond.false_expr == expr->cond.false_expr) {
					return i;
				}
				break;
			case ex_field:
				if (e->field.type == expr->field.type
					&& e->field.object == expr->field.object
					&& e->field.member == expr->field.member) {
					return i;
				}
				break;
			case ex_array:
				if (e->array.type == expr->array.type
					&& e->array.base == expr->array.base
					&& e->array.index == expr->array.index) {
					return i;
				}
				break;
			case ex_xvalue:
				if (e->xvalue.expr == expr->xvalue.expr
					&& e->xvalue.assign == expr->xvalue.assign
					&& e->xvalue.lvalue == expr->xvalue.lvalue) {
					// never dag an lvalue
					if (!e->xvalue.lvalue) {
						return i;
					}
				}
				break;
			case ex_bitfield:
				if (e->bitfield.src == expr->bitfield.src
					&& e->bitfield.start == expr->bitfield.start
					&& e->bitfield.length == expr->bitfield.length
					&& e->bitfield.insert == expr->bitfield.insert) {
					return i;
				}
				break;
			case ex_ptroffset:
				if (e->ptroffset.ptr == expr->ptroffset.ptr
					&& e->ptroffset.offset == expr->ptroffset.offset
					&& e->ptroffset.type == expr->ptroffset.type) {
					return i;
				}
				break;
		}
	}
	return -1;
}

const expr_t *
edag_add_expr (const expr_t *expr)
{
	if (!expr || expr->nodag) {
		return expr;
	}

	ssize_t ind = edag_find_expr (expr);
	if (ind == -2) {
		return expr;
	}
	if (ind != -1) {
		return expr_dag.a[ind];
	}

	DARRAY_APPEND (&expr_dag, expr);
	return expr;
}

void
edag_remove_expr (const expr_t *expr)
{
	const expr_t *e;
	do {
		e = nullptr;
		ssize_t ind = edag_find_expr (expr);
		if (ind != -1 && ind != -2) {
			e = expr_dag.a[ind];
			expr_dag.a[ind] = nullptr;
		}
		if (e && e->type == ex_alias) {
			expr = e->alias.expr;
		}
	} while (e && e->type == ex_alias);
}
