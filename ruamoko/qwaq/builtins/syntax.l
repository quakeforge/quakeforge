/*
	syntax.l

	lexer for qwaq syntax highlight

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
%option bison-locations
%option bison-bridge
%option reentrant
%option prefix="qwaq"
%option noyywrap
%option debug
%option stack

%top{
#ifdef HAVE_CONFIG_H
# include "config.h"
#endif

#include "QF/heapsort.h"
#include "QF/qtypes.h"
#include "QF/ui/txtbuffer.h"
#include "ruamoko/qwaq/builtins/syntax.h"
}

%{
#ifndef YY_PROTO
# define YY_PROTO(x) x
#else
# define YY_FLEX_REALLOC_HACK
#endif

#define YY_NO_INPUT	// debian flex
#define YY_NO_UNPUT	// debian flex
#define YY_NO_YYINPUT
#define YY_NO_YYUNPUT

#define YYSTYPE int
#define YYLTYPE qwaq_loc_t
#define YY_EXTRA_TYPE void *

YY_EXTRA_TYPE yyget_extra  (yyscan_t yyscanner) __attribute__((pure));
int yyget_lineno (yyscan_t yyscanner) __attribute__((pure));
int yyget_column (yyscan_t yyscanner) __attribute__((pure));
YYSTYPE *yyget_lval (yyscan_t yyscanner) __attribute__((pure));
YYLTYPE *yyget_lloc (yyscan_t yyscanner) __attribute__((pure));
int yyget_leng (yyscan_t yyscanner) __attribute__((pure));
char *yyget_text (yyscan_t yyscanner) __attribute__((pure));
int yyget_debug (yyscan_t yyscanner) __attribute__((pure));
FILE *yyget_in (yyscan_t yyscanner) __attribute__((pure));
FILE *yyget_out (yyscan_t yyscanner) __attribute__((pure));

static bool directive (const char *token, yyscan_t scanner);
static rua_term keyword_or_id (const char *token);
static void update_loc (qwaq_loc_t *loc, size_t textlen);
static void next_line (qwaq_loc_t *loc);
static void dump_state_stack (yyscan_t scanner);

// for debian flex
#ifndef yystart
#define yystart() YY_START
#define yybuffer YY_BUFFER_STATE
#endif

#define YY_USER_ACTION \
    update_loc (yylloc, yyleng); \
	if (0) dump_state_stack (yyscanner);

%}

s			[ \t]
m			[\-+]
D			[0-9]
IDs			[a-zA-Z_]
IDc			[a-zA-Z_0-9]
ID			{IDs}{IDc}*
FD			[fFdD]
UL			([uU]?([lL][lL]?)?)
ULFD		({UL}|{FD})
RANGE		\.\.
ELLIPSIS	\.\.\.
FRAMEID		{ID}(\.{ID})*
PRAGMAID	{ID}(-{ID})*
s_string	\"(\\.|[^"\\])*\"
c_string	'(\\.|[^'\\])*'
h_string    <[^>]*>
q_string    \"[^\"]*\"

pp_number	\.?{D}({IDc}|'{IDc}|[eEpP]{m}|\.)*
pp_vnumber	'({s}*{m}?{pp_number}){2,4}{s}*'{ULFD}?

%x		GRAB_FRAME GRAB_OTHER GRAB_WRITE
%x		COMMENT LCOMMENT
%x		DIRECTIVE TEXT
%x		PRAGMA VECTOR
%s		PREPROC PREEXPR EMBED
%s		MACRO
%x		CONT

%%
						yyset_debug (0, yyscanner);
						(void)yy_top_state;

<COMMENT>"/*"			{ return rua_error; }
<COMMENT>\*+"/"			{ yy_pop_state (yyscanner); return rua_comment; }
<COMMENT>\r*\n			{ next_line (yylloc); return rua_comment; }
<COMMENT>[^*/\n]*		{ return rua_comment; }/* munch on anything but possible end of comment */
<COMMENT>\/+[^*\n]*		{ return rua_comment; }/* handle /s not followed by * */
<COMMENT>\*+/[^/]		{ return rua_comment; }/* handle *s not followed by / */
<COMMENT><<EOF>>		{ return rua_comment; }
<*>"/*"					{
							yy_push_state (COMMENT, yyscanner);
							return rua_comment;
						}
<*>"//"					{
							yy_push_state (LCOMMENT, yyscanner);
							return rua_comment;
						}
<LCOMMENT>\\\r*\n		{
							// Valid continuation, but likely undesirable
							next_line (yylloc);
							return rua_error;
						}
<LCOMMENT>\\{s}+\r*\n	{
							// Trailing whitespace after \: not a continuation
							// and almost definitely wrong
							yy_pop_state (yyscanner);
							next_line (yylloc);
							return rua_error;
						}
<LCOMMENT>[^\\\r\n]+	{	return rua_comment; }
<LCOMMENT>[\\]+/[^\r\n]	{	return rua_comment; } /* consume \ */
<LCOMMENT>\r*\n			{
							yy_pop_state (yyscanner);
							next_line (yylloc);
							return rua_comment;
						}
<LCOMMENT><<EOF>>		{
							yy_pop_state (yyscanner);
							return rua_comment;
						}

^#{s}+/{D}				{
							yy_push_state (PREPROC, yyscanner);
							return pre_line;
						}
<CONT>^.				{ yyless (yyleng - 1); yy_pop_state (yyscanner); }
<*>^{s}*#{s}*			{
							yy_push_state (DIRECTIVE, yyscanner);
							return pre_id;
						}

<DIRECTIVE>{ID}			{ {
							if (directive (yytext, yyscanner)) {
								return pre_id;
							}
							return rua_error;
						} }
<PREPROC>{ID}			{ return pre_id; }
<PREPROC>{ID}\(			{ return pre_idp; }

<DIRECTIVE>\r*\n		|
<PREEXPR>\r*\n			|
<EMBED>\r*\n			|
<MACRO,TEXT>\r*\n		|
<PREPROC>\r*\n			{
							next_line (yylloc);
							yy_pop_state (yyscanner);
							return pre_eod;
						}

<TEXT>[^\\\r\n]*		{ return pre_text; }
<TEXT>[\\]*				{ return pre_text; }
<MACRO>##				{ return pre_concat; }
<MACRO>#				{ return pre_stringif; }
<PREPROC>{h_string}		{ return pre_hstring; }
<PREPROC>{q_string}		{ return pre_qstring; }
<PREEXPR>{q_string}		{ return pre_qstring; }
<PREEXPR>defined		{ return pre_defined; }
<PREEXPR>{ID}			{ return pre_id; }
<EMBED>limit			{ return pre_limit; }
<EMBED>suffix			{ return pre_suffix; }
<EMBED>prefix			{ return pre_prefix; }
<EMBED>if_empty			{ return pre_if_empty; }

<INITIAL,MACRO>{
	{ID}				|
	@{ID}				{ return keyword_or_id (yytext); }
}
@						{ return rua_at; }

{pp_number}				{ return rua_number; }
{pp_vnumber}			{ return rua_vector; }
<VECTOR>{pp_number}		{ return rua_number; }
<VECTOR>{m}				{ return yytext[0]; }
<VECTOR>'				{ return rua_eof; }

{s_string}				{ return rua_string; };
{c_string}				{ return rua_char; }

[+\-*/&|^%]=			{ return rua_asx; }
"%%="					{ return rua_asx; }
"<<="					{ return rua_asx; }
">>="					{ return rua_asx; }

[!(){}.*/&|^~+\-=\[\];,#%?:] { return rua_op; }

"·"						{ return rua_op; }
"⋀"						{ return rua_op; }
"•"						{ return rua_op; }
"∧"						{ return rua_op; }
"∨"						{ return rua_op; }
"†"						{ return rua_op; }
"∗"						{ return rua_op; }
"×"						{ return rua_op; }
"⋆"						{ return rua_op; }

"%%"					{ return rua_op; }

{ELLIPSIS}				{ return rua_ellipsis; }

"<<"					{ return rua_op; }
">>"					{ return rua_op; }

"&&"					{ return rua_op; }
"||"					{ return rua_op; }
"^^"					{ return rua_op; }
"=="					{ return rua_op; }
"!="					{ return rua_op; }
"<="					{ return rua_op; }
">="					{ return rua_op; }
"<"						{ return rua_op; }
">"						{ return rua_op; }

"++"					{ return rua_incop; }
"--"					{ return rua_incop; }

"$"{s}*{FRAMEID}		{ return rua_grab; }

<GRAB_FRAME>{FRAMEID}	{  }
<GRAB_OTHER>[^\r\n]*	/* skip */
<GRAB_WRITE>{s_string}	{
							BEGIN (GRAB_OTHER);	// ignore rest of line
						}
<PRAGMA>{PRAGMAID}		|
<PRAGMA>@{PRAGMAID}		{ return pre_id; }
<PRAGMA>\r*\n			{ next_line (yylloc); return pre_eod; }

<*>\\\r*\n				{ next_line (yylloc); return rua_space; }
<CONT><<EOF>>			{
							yy_pop_state (yyscanner);
							return 0;
						}
<*>\r*\n				{
							next_line (yylloc);
							if (yyg->yy_start_stack_ptr) {
								yy_pop_state (yyscanner);
							}
							return rua_space;
						}

<*>{s}+					{ return rua_space; }

<*>.					{ return rua_error; }

%%

static void
dump_state_stack (yyscan_t scanner)
{
	auto yyg = (struct yyguts_t *)scanner;
	for (int i = 0; i < yyg->yy_start_stack_ptr; i++) {
		fprintf (stderr, "%d ", yyg->yy_start_stack[i]);
	}
	fprintf (stderr, ": %d\n", yystart ());
}

#define always_inline inline __attribute__((__always_inline__))

static void
qwaq_lex_reset (yyscan_t scanner)
{
	auto yyg = (struct yyguts_t *) scanner;
	yyg->yy_start_stack_ptr = 0;
	BEGIN (INITIAL);
	yyg->yy_more_flag = 0;
	yyg->yy_more_len = 0;
}

static always_inline unsigned
spanGap (txtbuffer_t *buffer, unsigned ptr)
{
	qfZoneScoped (true);
	return ptr < buffer->gapOffset ? ptr : ptr + buffer->gapSize;
}

static bool
qwaq_scan_line (synstate_t *state)
{
	if (!state->scanner) {
		yylex_init (&state->scanner);
		state->loc = (qwaq_loc_t) {
			.line = 1,
			.column = 1,
			.last_line = 1,
			.last_column = 1,
		};
	}
	if (!state->buffer.mem) {
		state->buffer.mem = &dstring_default_mem;
	}
	auto text = state->text;
	auto attrs = state->attrs;
	size_t beg = state->loc.last_ptr;
	size_t end = text->textSize;
	for (size_t p = beg; p < text->textSize; p++) {
		if (text->text[spanGap (text, p)] == '\n') {
			end = p + 1;	// include ending newline
			break;
		}
	}
	if (end <= text->gapOffset || beg >= text->gapOffset) {
		size_t offs = spanGap (text, beg);
		dstring_copy (&state->buffer, text->text + offs, end - beg);
	} else {
		dstring_copy (&state->buffer, text->text + beg, text->gapOffset - beg);
		beg = spanGap (text, text->gapOffset);
		dstring_append (&state->buffer, text->text + beg,
						end - text->gapOffset);
	}
	dstring_append (&state->buffer, "\x00\x00", 2);
	auto buf = yy_scan_buffer (state->buffer.str, state->buffer.size,
							   state->scanner);
	int tok = 0;
	int t;
	//printf ("%zd %zd %zd %zd\n", attrs->textSize, attrs->bufferSize,
	//		attrs->gapOffset, attrs->gapSize);
	//printf ("%zd %zd %zd %zd\n", text->textSize, text->bufferSize,
	//		text->gapOffset, text->gapSize);
	while ((t = yylex (&tok, &state->loc, state->scanner))) {
		//printf ("%d %d [%d %d %d %d %zd-%zd]\n", t, tok,
		//		state->loc.line, state->loc.column,
		//		state->loc.last_line, state->loc.last_column,
		//		state->loc.ptr, state->loc.last_ptr);
		for (unsigned ptr = state->loc.ptr; ptr < state->loc.last_ptr; ptr++) {
			attrs->text[spanGap(attrs, ptr)] = t;
		}
		if (state->loc.last_ptr == end) {
			break;
		}
	}
	yy_delete_buffer (buf, state->scanner);
	if (state->loc.last_ptr == text->textSize) {
		qwaq_lex_reset (state->scanner);
		state->loc = (qwaq_loc_t) {
			.line = 1,
			.column = 1,
			.last_line = 1,
			.last_column = 1,
		};
		return false;
	}
	return true;
}

void
qwaq_parse (synstate_t *state)
{
	for (int count = 64; count-- > 0 && qwaq_scan_line (state); ) continue;
}

static void
next_line (qwaq_loc_t *loc)
{
	loc->line = loc->last_line;
	loc->column = loc->last_column;
	loc->last_column = 1;
	loc->last_line++;
}

static void
update_loc (qwaq_loc_t *loc, size_t textlen)
{
	loc->line = loc->last_line;
	loc->column = loc->last_column;
	loc->ptr = loc->last_ptr;
	// \n handling rules will take care of the column and line
	loc->last_column += textlen;
	loc->last_ptr += textlen;
}

typedef struct keyword_s {
	const char *name;
	int         value;
} keyword_t;

static keyword_t cond_directives[] = {
	{"if",       pre_if},
	{"ifdef",    pre_ifdef},
	{"ifndef",   pre_ifndef},
	{"else",     pre_else},
	{"elif",     pre_elif},
	{"elifdef",  pre_elifdef},
	{"elifndef", pre_elifndef},
	{"endif",    pre_endif},
};

static keyword_t rua_directives[] = {
	{"bug",      pre_bug},
	{"embed",    pre_embed},
	{"error",    pre_error},
	{"define",   pre_define},
	{"include",  pre_include},
	{"line",     pre_line},
	{"notice",   pre_notice},
	{"pragma",   pre_pragma},
	{"undef",    pre_undef},
	{"warning",  pre_warning},
};

static bool rua_keywords_sorted;
static keyword_t rua_keywords[] = {
#define VEC_TYPE(type_name, base_type) { #type_name, rua_type },
#include "tools/qfcc/include/vec_types.h"

	{"bvec2", rua_type },
	{"bvec3", rua_type },
	{"bvec4", rua_type },

#define MAT_TYPE(type_name, base_type, cols, align_as) \
	{ #type_name, rua_type },
#include "tools/qfcc/include/mat_types.h"
	{"mat2", rua_type },
	{"mat3", rua_type },
	{"mat4", rua_type },
	{"dmat2", rua_type },
	{"dmat3", rua_type },
	{"dmat4", rua_type },
	{"id",				rua_keyword },
	{"Class",			rua_type },
	{"Method",			rua_type },
	{"Super",			rua_type },
	{"SEL",				rua_type },
	{"IMP",				rua_type },

	{"@class",			rua_keyword },
	{"@defs",			rua_keyword },
	{"@encode",			rua_keyword },
	{"@end",			rua_keyword },
	{"@implementation",	rua_keyword },
	{"@interface",		rua_keyword },
	{"@private",		rua_keyword },
	{"@protected",		rua_keyword },
	{"@protocol",		rua_keyword },
	{"@public",			rua_keyword },
	{"@reference",		rua_keyword },
	{"@selector",		rua_keyword },
	{"@self",			rua_keyword },
	{"@this",			rua_keyword },
	{"for",			rua_keyword },
	{"goto",		rua_keyword },
	{"break",		rua_keyword },
	{"continue",	rua_keyword },
	{"switch",		rua_keyword },
	{"case",		rua_keyword },
	{"default",		rua_keyword },
	{"nil",			rua_keyword },
	{"struct",		rua_keyword },
	{"union",		rua_keyword },
	{"enum",		rua_keyword },
	{"typedef",		rua_keyword },
	{"extern",		rua_keyword },
	{"static",		rua_keyword },
	{"sizeof",		rua_keyword },
	{"countof",		rua_keyword },
	{"not",			rua_keyword },
	{"auto",		rua_type },
	{"const",		rua_keyword },
	{"volatile",	rua_keyword },
	{"quaternion",	rua_type },
	{"double",		rua_type },
	{"int",			rua_type },
	{"uint",		rua_type },
	{"ulong",		rua_type },
	{"bool",		rua_type },
	{"lbool",		rua_type },
	{"unsigned",	rua_type },
	{"signed",		rua_type },
	{"long",		rua_type },
	{"short",		rua_type },
	{"ushort",		rua_type },
	{"sbyte",		rua_type },
	{"byte",		rua_type },
	{"ubyte",		rua_type },
	{"half",		rua_type },

	{"true",        rua_keyword },
	{"false",       rua_keyword },

	{"@args",		rua_keyword },
	{"@va_list",	rua_type },
	{"@param",		rua_type },
	{"@return",     rua_keyword },
	{"@in",			rua_keyword },
	{"@out",		rua_keyword },
	{"@inout",		rua_keyword },

	{"@hadamard",	rua_keyword },
	{"@cross",		rua_keyword },
	{"@dot",		rua_keyword },
	{"@outer",		rua_keyword },
	{"@wedge",		rua_keyword },
	{"@regressive",	rua_keyword },
	{"@geometric",	rua_keyword },
	{"@algebra",	rua_keyword },
	{"@dual",		rua_keyword },
	{"@undual",		rua_keyword },

	{"@horiz",		rua_keyword },

	{"@bitcast",	rua_keyword },

	{"@image",		rua_keyword },
	{"@sampler",	rua_keyword },
	{"@block",		rua_keyword },

	{"@construct",	rua_keyword },
	{"@generic",	rua_keyword },
	{"@function",	rua_keyword },
	{"@field",		rua_keyword },
	{"@pointer",	rua_keyword },
	{"@array",		rua_keyword },
	{"@base",		rua_keyword },
	{"@width",		rua_keyword },
	{"@vector",		rua_keyword },
	{"@rows",		rua_keyword },
	{"@cols",		rua_keyword },
	{"@matrix",		rua_keyword },
	{"@int",		rua_keyword },
	{"@uint",		rua_keyword },
	{"@bool",		rua_keyword },
	{"@float",		rua_keyword },
	{"@volatile",   rua_keyword },
	{"@const",      rua_keyword },
	{"void",		rua_type },
	{"float",		rua_type },
	{"string",		rua_type },
	{"vector",		rua_type },
	{"entity",		rua_type },
	{"local",		rua_keyword },
	{"return",		rua_keyword },
	{"while",		rua_keyword },
	{"do",			rua_keyword },
	{"if",			rua_keyword },
	{"else",		rua_keyword },
	{"@system",		rua_keyword },
	{"@namespace",	rua_keyword },
	{"@overload",	rua_keyword },
	{"@attribute",  rua_keyword },
	{"@handle",     rua_keyword },
	{"@intrinsic",  rua_keyword },
};

static int
keyword_cmp (const void *k, const void *obj)
{
	auto key = *(const char **)k;
	auto dir = (const keyword_t *)obj;
	return strcmp (key, dir->name);
}

static bool
directive (const char *token, yyscan_t scanner)
{
	yy_pop_state (scanner); // pop DIRECTIVE off the stack
	yy_push_state (PREPROC, scanner);

	keyword_t *dir = bsearch (&token, cond_directives,
							  countof (cond_directives),
							  sizeof (keyword_t), keyword_cmp);
	if (dir) {
		return true;
	}
	dir = bsearch (&token, rua_directives, countof (rua_directives),
				   sizeof (keyword_t), keyword_cmp);
	if (dir) {
		return true;
	}
	return false;
}

static rua_term
keyword_or_id (const char *token)
{
	if (!rua_keywords_sorted) {
		rua_keywords_sorted = true;
		heapsort (rua_keywords, countof (rua_keywords), sizeof (keyword_t),
				  keyword_cmp);
	}
	keyword_t *kw = bsearch (&token, rua_keywords,
							 countof (rua_keywords),
							 sizeof (keyword_t), keyword_cmp);
	if (kw) {
		return kw->value;
	}
	return rua_id;
}
