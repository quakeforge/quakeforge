/*
	expr_compound.c

	compound intializer expression construction and manipulations

	Copyright (C) 2020 Bill Currie <bill@taniwha.org>

	Author: Bill Currie <bill@taniwha.org>
	Date: 2020/03/11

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
# include <string.h>
#endif
#ifdef HAVE_STRINGS_H
# include <strings.h>
#endif
#include <stdlib.h>

#include "QF/alloc.h"
#include "QF/dstring.h"
#include "QF/mathlib.h"
#include "QF/set.h"
#include "QF/sys.h"
#include "QF/va.h"

#include "tools/qfcc/include/algebra.h"
#include "tools/qfcc/include/diagnostic.h"
#include "tools/qfcc/include/expr.h"
#include "tools/qfcc/include/options.h"
#include "tools/qfcc/include/symtab.h"
#include "tools/qfcc/include/target.h"
#include "tools/qfcc/include/type.h"

ALLOC_STATE (element_t, elements);
ALLOC_STATE (designator_t, designators);

designator_t *
new_designator (symbol_t *field, const expr_t *index)
{
	if ((!field && !index) || (field && index)) {
		internal_error (0, "exactly one of field or index is required");
	}
	designator_t *des;
	ALLOC (256, designator_t, designators, des);
	if (field) {
		des->field = new_symbol_expr (field);
	}
	des->index = index;
	return des;
}

element_t *
new_element (const expr_t *expr, designator_t *designator)
{
	element_t  *element;
	ALLOC (256, element_t, elements, element);
	element->expr = expr;
	element->designator = designator;
	return element;
}

element_t *
append_init_element (element_chain_t *element_chain, element_t *element)
{
	element->next = 0;
	*element_chain->tail = element;
	element_chain->tail = &element->next;
	return element;
}

expr_t *
new_compound_init (void)
{
	expr_t     *c = new_expr ();
	c->type = ex_compound;
	c->compound = (element_chain_t) {
		.tail = &c->compound.head,
	};
	return c;
}

static symbol_t *
designator_field (const designator_t *des, const type_t *type)
{
	if (des->index) {
		error (des->index, "designator index in non-array");
		return 0;
	}
	symtab_t   *symtab = type_symtab (type);
	symbol_t   *sym = des->field->symbol;
	symbol_t   *field = symtab_lookup (symtab, sym->name);
	if (!field) {
		const char *name = type->name;
		if (!strncmp (name, "tag ", 4)) {
			name += 4;
		}
		error (des->field, "'%s' has no member named '%s'", name, sym->name);
		return 0;
	}
	return field;
}

typedef struct index_pair_s {
	int         offset;
	int         count;
} index_pair_t;

static bool
check_index (const expr_t *ind, int array_count)
{
	if (!is_constant (ind)) {
		error (ind, "non-constant designator index");
		return false;
	}
	if (!is_integral (get_type (ind))) {
		error (ind, "invalid designator index type");
		return false;
	}
	int         index = expr_integral (ind);
	if (index < 0 || index >= array_count) {
		error (ind, "designator index out of bounds");
		return false;
	}
	return true;
}

static index_pair_t
designator_index (const designator_t *des, int ele_size, int array_count)
{
	const expr_t *beg = des->index;
	const expr_t *end = nullptr;
	if (des->field) {
		error (des->field, "field designator in array initializer");
		return (index_pair_t) { -1, 1 };
	} else if (des->index->type == ex_range) {
		beg = des->index->range.beg;
		end = des->index->range.end;
	}
	if (!check_index (beg, array_count)
		|| (end && !check_index (end, array_count))) {
		return (index_pair_t) { -1, 1 };
	}
	int         index = expr_integral (beg);
	int         count = end ? expr_integral (end) - index + 1 : 1;
	if (count < 1) {
		warning (end, "empty range specified");
		count = 0;
	}
	return (index_pair_t) { index * ele_size, count };
}

static initstate_t
get_designated_offset (const type_t *type, const designator_t *des)
{
	int         offset = -1;
	int         id = -1;
	int         count = 1;
	const type_t *ele_type = nullptr;
	symbol_t   *field = 0;

	if (is_struct (type) || is_union (type)) {
		field = designator_field (des, type);
		if (field) {
			offset = field->offset;
			id = field->id;
			ele_type = field->type;
			if (field->sy_type != sy_offset
				&& field->sy_type == sy_convert
				&& !field->convert.init_element) {
				error (0, "cannot initialize element %s", field->name);
			}
		}
	} else if (is_array (type)) {
		int         array_count = type->array.count;
		ele_type = dereference_type (type);
		auto pair = designator_index (des, type_size (ele_type), array_count);
		offset = pair.offset;
		count = pair.count;
		id++;
	} else if (is_algebra (type)) {
		field = designator_field (des, type);
		if (field) {
			offset = field->offset;
			ele_type = field->type;
		}
	} else if (is_nonscalar (type)) {
		ele_type = ev_types[type->type];
		if (type_symtab (type) && des->field) {
			field = designator_field (des, type);
			if (field) {
				offset = field->offset;
			} else {
				ele_type = nullptr;
			}
		} else {
			int         vec_width = type_width (type);
			auto pair = designator_index (des, type_size (ele_type), vec_width);
			offset = pair.offset;
			count = pair.count;
		}
		id++;
	} else if (is_matrix (type)) {
		int         array_count = type->columns;
		ele_type = column_type (type);
		auto pair = designator_index (des, type_size (ele_type), array_count);
		offset = pair.offset;
		count = pair.count;
		id++;
	} else {
		error (0, "invalid initializer");
	}
	if (ele_type && des->next) {
		// handle inline designators, eg .foo.bar = init
		auto state = get_designated_offset (ele_type, des->next);
		ele_type = state.type;
		offset += state.offset;
	}
	return (initstate_t) {
		.type = ele_type,
		.field = field,
		.offset = offset,
		.count = count,
		.id = id,
	};
}

static bool
skip_field (symbol_t *field)
{
	if (field->sy_type == sy_offset) {
		if (field->no_auto_init) {
			return true;
		}
		return false;
	}
	if (field->sy_type == sy_convert) {
		if (!field->convert.init_element) {
			return true;
		}
		return false;
	}
	return true;
}

initstate_t
next_field (initstate_t state)
{
	state.offset += type_aligned_size (state.type);
	state.id += 1;
	if (state.field) {
		state.field = state.field->next;
		while (state.field && skip_field (state.field)) {
			state.field = state.field->next;
		}
		if (state.field) {
			state.type = state.field->type;
			state.offset = state.field->offset;
		}
	}
	return state;
}

static void
add_element (element_chain_t *element_chain, int base_offset,
			 initstate_t state, const expr_t *expr)
{
	element_t  *element = new_element (0, 0);
	element->type = state.type;
	element->offset = base_offset + state.offset;
	element->id = state.id;
	element->expr = expr;	// null -> nil
	append_init_element (element_chain, element);
}

bool
build_element_chain (element_chain_t *element_chain, const type_t *type,
					 const expr_t *eles, int base_offset)
{
	element_t  *ele = eles->compound.head;

	type = unalias_type (type);

	initstate_t state = {};
	if (is_algebra (type)) {
		for (auto e = ele; e; e = e->next) {
			if (!e->designator && !is_mono_group (type)) {
				error (eles, "block initializer of multi-vector type requires "
					   "designators for all initializer elements");
				return false;
			}
		}
		auto t = algebra_struct_type (type);
		if (!t) {
			error (eles, "block initializer on simple multi-vector type");
			return false;
		}
		type = t;
	} else if (is_struct (type) || is_union (type)
			   || (is_nonscalar (type) && type_symtab (type))) {
		state.field = type_symtab (type)->symbols;
		// find first initializable field
		while (state.field && skip_field (state.field)) {
			state.field = state.field->next;
		}
		if (state.field) {
			state.type = state.field->type;
			state.offset = state.field->offset;
		}
	} else if (is_matrix (type)) {
		state.type = vector_type (base_type (type), type->width);
	} else if (is_nonscalar (type)) {
		state.type = base_type (type);
	} else if (is_array (type)) {
		state.type = dereference_type (type);
	} else {
		error (eles, "invalid initialization");
		return false;
	}
	while (ele) {
		if (ele->designator) {
			state = get_designated_offset (type, ele->designator);
		} else if (ele->type) {
			// The element's type and offset were set internally
			state.type = ele->type;
			state.offset = ele->offset;
			state.count = 1;
		} else {
			state.count = 1;
		}
		if (!state.type) {
			break;
		}

		if (state.offset >= type_size (type) * current_target.pointer_scale) {
			if (options.warnings.initializer) {
				warning (eles, "excessive elements in initializer");
			}
			break;
		}

		while (state.count-- > 0) {
			if (ele->expr && ele->expr->type == ex_compound) {
				auto ec = element_chain;
				expr_t *nested = nullptr;
				if (ec->nested) {
					nested = new_compound_init ();
					nested->compound.nested = true;
					nested->compound.type = state.type;
					ec = &nested->compound;
				}
				build_element_chain (ec, state.type, ele->expr,
									 base_offset + state.offset);
				if (nested) {
					add_element (element_chain, base_offset, state, nested);
				}
				state = next_field (state);
			} else {
				if (state.field && state.field->sy_type == sy_convert) {
					auto init_element = state.field->convert.init_element;
					state = init_element (element_chain, state, base_offset,
										  ele->expr);
				} else {
					add_element (element_chain, base_offset, state, ele->expr);
					state = next_field (state);
				}
			}
		}

		ele = ele->next;
	}
	return true;
}

void
free_element_chain (element_chain_t *element_chain)
{
	*element_chain->tail = elements_freelist;
	elements_freelist = element_chain->head;
	element_chain->head = 0;
	element_chain->tail = &element_chain->head;
}

expr_t *
append_element (expr_t *compound, element_t *element)
{
	if (compound->type != ex_compound) {
		internal_error (compound, "not a compound expression");
	}

	if (!element || (element->expr && element->expr->type == ex_error)) {
		return compound;
	}

	if (element->next) {
		internal_error (compound, "append_element: element loop detected");
	}
	append_init_element (&compound->compound, element);
	return compound;
}

void
assign_elements (expr_t *local_expr, const expr_t *init,
				 element_chain_t *element_chain)
{
	element_t  *element;
	auto init_type = get_type (init);
	set_t      *initialized = set_new_size (type_size (init_type));

	for (element = element_chain->head; element; element = element->next) {
		scoped_src_loc (element->expr);
		int         offset = element->offset;
		auto type = element->type;
		const expr_t *alias = _new_offset_alias_expr (type, init, offset);

		const expr_t *c;

		if (type_size (type) == 0)
			internal_error (init, "wtw");
		if (element->expr) {
			c = constant_expr (element->expr);
		} else {
			c = new_nil_expr ();
		}
		if (c->type == ex_nil) {
			c = convert_nil (c, type);
		}
		append_expr (local_expr, assign_expr (alias, c));
		set_add_range (initialized, offset, type_size (type));
	}

	unsigned    start = 0;
	for (set_iter_t *in = set_first (initialized); in; in = set_next (in)) {
		unsigned    end = in->element;
		if (end > start) {
			auto dst = new_offset_alias_expr (&type_int, init, start);
			auto zero = new_int_expr (0, false);
			auto count = new_int_expr (end - start, false);
			append_expr (local_expr, new_memset_expr (dst, zero, count));
		}
		// skip over all the initialized locations
		in = set_while (in);
		if (in) {
			start = in->element;
		}
	}
	if (start < (unsigned) type_size (init_type)) {
		auto dst = new_offset_alias_expr (&type_int, init, start);
		auto zero = new_int_expr (0, false);
		auto count = new_int_expr (type_size (init_type) - start, false);
		append_expr (local_expr, new_memset_expr (dst, zero, count));
	}
	set_delete (initialized);
}

static const expr_t *
initialize_temp (const expr_t *temp, const type_t *type, const expr_t *expr)
{
	expr_t     *block = new_block_expr (0);
	block->block.result = temp;

	element_chain_t element_chain = {
		.tail = &element_chain.head,
	};

	build_element_chain (&element_chain, type, expr, 0);
	assign_elements (block, temp, &element_chain);
	free_element_chain (&element_chain);
	return block;
}

const expr_t *
initialized_temp_expr (const type_t *type, const expr_t *expr)
{
	if (expr->type == ex_compound && expr->compound.type) {
		type = expr->compound.type;
	}

	if (expr->type == ex_compound) {
		expr_t     *temp = new_temp_def_expr (type);
		return initialize_temp (temp, type, expr);
	} else if (is_algebra (type)) {
		if (is_reference (get_type (expr))) {
			expr = pointer_deref (expr);
		}
		expr = algebra_compound_expr (type, expr);
		if (expr->type != ex_compound) {
			return expr;
		}
		expr_t     *temp = new_temp_def_expr (type);
		return initialize_temp (temp, type, expr);
	} else {
		debug (expr, "unexpected expression type: %s", expr_names[expr->type]);
		return expr;
	}
}

int
num_elements (const expr_t *e)
{
	int         count = 0;
	for (auto ele = e->compound.head; ele; ele = ele->next) {
		auto des = ele->designator;
		if (des && des->index && is_integral_val (des->index)) {
			count = expr_integral (des->index);
		}
		count++;
	}
	return count;
}
