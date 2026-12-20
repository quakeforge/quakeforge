/*
	syntax.h

	tokens for qwaq syntax highlight

	Copyright (C) 2001,2026 Bill Currie <bill@taniwha.org>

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
#ifndef __qwaq_syntax_h
#define __qwaq_syntax_h

typedef enum {
	rua_eof = 1,
	rua_ignore,
	rua_error,
	rua_comment,
	rua_id,
	rua_keyword,
	rua_type,
	rua_at,
	rua_number,
	rua_vector,
	rua_string,
	rua_buffer,
	rua_char,
	rua_space,
	rua_ellipsis,
	rua_op,
	rua_asx,
	rua_incop,
	rua_grab,
	rua_va_opt,

	pre_id,
	pre_idp,
	pre_eod,
	pre_text,
	pre_concat,
	pre_stringif,
	pre_hstring,
	pre_qstring,
	pre_defined,
	pre_limit,
	pre_prefix,
	pre_suffix,
	pre_if_empty,
	pre_if,
	pre_ifdef,
	pre_ifndef,
	pre_else,
	pre_elif,
	pre_elifdef,
	pre_elifndef,
	pre_endif,
	pre_bug,
	pre_embed,
	pre_error,
	pre_define,
	pre_include,
	pre_line,
	pre_notice,
	pre_pragma,
	pre_undef,
	pre_warning,

	rua_num_term
} rua_term;

#ifndef __QFCC__
#include "QF/dstring.h"

typedef struct txtbuffer_s txtbuffer_t;

typedef struct qwaq_loc_s {
	int         line, column;
	int         last_line, last_column;
	size_t      ptr, last_ptr;
} qwaq_loc_t;

typedef struct synstate_s {
	dstring_t   buffer;
	txtbuffer_t *attrs;
	txtbuffer_t *text;
	void       *scanner;
	qwaq_loc_t  loc;
} synstate_t;

void qwaq_parse (synstate_t *state);

#endif

#endif//__qwaq_syntax_h
