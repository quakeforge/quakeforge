/*  Copyright (C) 1996-1997  Id Software, Inc.

    This program is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program; if not, write to the Free Software
    Foundation, Inc., 59 Temple Place, Suite 330, Boston, MA 02111-1307 USA

    See file, 'COPYING', for details.
*/

// this file is shared by QuakeForge and qfcc
#ifndef __QF_pr_comp_h
#define __QF_pr_comp_h

#include "QF/qtypes.h"

typedef int32_t   pr_string_t        __attribute__((aligned(4)));
typedef float     pr_float_t         __attribute__((aligned(4)));
typedef float     pr_vector_t[3]     __attribute__((aligned(4)));
typedef uint32_t  pr_entity_t        __attribute__((aligned(4)));
typedef uint32_t  pr_field_t         __attribute__((aligned(4)));
typedef uint32_t  pr_func_t          __attribute__((aligned(4)));
typedef uint32_t  pr_ptr_t           __attribute__((aligned(4)));
typedef float     pr_quaternion_t[4] __attribute__((aligned(4)));
typedef int32_t   pr_int_t           __attribute__((aligned(4)));
typedef uint32_t  pr_uint_t          __attribute__((aligned(4)));
typedef int16_t   pr_short_t         __attribute__((aligned(2)));
typedef double    pr_double_t        __attribute__((aligned(8)));
typedef int64_t   pr_long_t          __attribute__((aligned(8)));
typedef uint64_t  pr_ulong_t         __attribute__((aligned(8)));
typedef uint16_t  pr_ushort_t        __attribute__((aligned(2)));;
typedef int8_t    pr_sbyte_t         __attribute__((aligned(1)));;
typedef uint8_t   pr_ubyte_t         __attribute__((aligned(1)));;
typedef _Float16  pr_half_t          __attribute__((aligned(2)));;

#define PR_PTR(t, p)	(*(pr_##t##_t *) (p))

#define PR_VEC_TYPE(t,n,s) \
	typedef t n __attribute__ ((vector_size (s*sizeof (t))))

PR_VEC_TYPE (pr_int_t, pr_ivec2_t, 2);
typedef pr_int_t pr_ivec3_t[3];
PR_VEC_TYPE (pr_int_t, pr_ivec4_t, 4);

PR_VEC_TYPE (pr_uint_t, pr_uvec2_t, 2);
typedef pr_uint_t pr_uvec3_t[3];
PR_VEC_TYPE (pr_uint_t, pr_uvec4_t, 4);

PR_VEC_TYPE (float, pr_vec2_t, 2);
typedef pr_float_t pr_vec3_t[3];
PR_VEC_TYPE (float, pr_vec4_t, 4);

PR_VEC_TYPE (pr_long_t, pr_lvec2_t, 2);
typedef pr_long_t pr_lvec3_t[3];
PR_VEC_TYPE (pr_long_t, pr_lvec4_t, 4);

PR_VEC_TYPE (pr_ulong_t, pr_ulvec2_t, 2);
typedef pr_ulong_t pr_ulvec3_t[3];
PR_VEC_TYPE (pr_ulong_t, pr_ulvec4_t, 4);

PR_VEC_TYPE (double, pr_dvec2_t, 2);
typedef pr_double_t pr_dvec3_t[3];
PR_VEC_TYPE (double, pr_dvec4_t, 4);

PR_VEC_TYPE (pr_sbyte_t, pr_sbvec2_t, 2);
typedef pr_sbyte_t pr_sbvec3_t[3];
PR_VEC_TYPE (pr_sbyte_t, pr_sbvec4_t, 4);

PR_VEC_TYPE (pr_ubyte_t, pr_ubvec2_t, 2);
typedef pr_ubyte_t pr_ubvec3_t[3];
PR_VEC_TYPE (pr_ubyte_t, pr_ubvec4_t, 4);

PR_VEC_TYPE (pr_short_t, pr_svec2_t, 2);
typedef pr_short_t pr_svec3_t[3];
PR_VEC_TYPE (pr_short_t, pr_svec4_t, 4);

PR_VEC_TYPE (pr_ushort_t, pr_usvec2_t, 2);
typedef pr_ushort_t pr_usvec3_t[3];
PR_VEC_TYPE (pr_ushort_t, pr_usvec4_t, 4);

PR_VEC_TYPE (pr_half_t, pr_hvec2_t, 2);
typedef pr_half_t pr_hvec3_t[3];
PR_VEC_TYPE (pr_half_t, pr_hvec4_t, 4);


#define EV_TYPE(type) ev_##type,
typedef enum {
#include "QF/progs/pr_type_names.h"
	ev_invalid,			// invalid type. used for instruction checking
	ev_type_count		// not a type, gives number of types
} etype_t;

#define PR_SIZEOF(type) (sizeof (pr_##type##_t))
#define PR_ALIGNOF(type) (__alignof__ (pr_##type##_t))

extern const pr_ushort_t pr_type_size[ev_type_count];
extern const pr_ushort_t pr_type_alignment[ev_type_count];
extern const char * const pr_type_name[ev_type_count];

#define	OFS_NULL		0
#define	OFS_RETURN		1
#define	OFS_PARM0		4		// leave 3 ofs for each parm to hold vectors
#define	OFS_PARM1		7
#define	OFS_PARM2		10
#define	OFS_PARM3		13
#define	OFS_PARM4		16
#define	OFS_PARM5		19
#define	OFS_PARM6		22
#define	OFS_PARM7		25
#define	RESERVED_OFS	28


typedef enum : pr_ushort_t {
	OP_DONE_v6,
	OP_MUL_F_v6,
	OP_MUL_V_v6,
	OP_MUL_FV_v6,
	OP_MUL_VF_v6,
	OP_DIV_F_v6,
	OP_ADD_F_v6,
	OP_ADD_V_v6,
	OP_SUB_F_v6,
	OP_SUB_V_v6,

	OP_EQ_F_v6,
	OP_EQ_V_v6,
	OP_EQ_S_v6,
	OP_EQ_E_v6,
	OP_EQ_FN_v6,

	OP_NE_F_v6,
	OP_NE_V_v6,
	OP_NE_S_v6,
	OP_NE_E_v6,
	OP_NE_FN_v6,

	OP_LE_F_v6,
	OP_GE_F_v6,
	OP_LT_F_v6,
	OP_GT_F_v6,

	OP_LOAD_F_v6,
	OP_LOAD_V_v6,
	OP_LOAD_S_v6,
	OP_LOAD_ENT_v6,
	OP_LOAD_FLD_v6,
	OP_LOAD_FN_v6,

	OP_ADDRESS_v6,

	OP_STORE_F_v6,
	OP_STORE_V_v6,
	OP_STORE_S_v6,
	OP_STORE_ENT_v6,
	OP_STORE_FLD_v6,
	OP_STORE_FN_v6,

	OP_STOREP_F_v6,
	OP_STOREP_V_v6,
	OP_STOREP_S_v6,
	OP_STOREP_ENT_v6,
	OP_STOREP_FLD_v6,
	OP_STOREP_FN_v6,

	OP_RETURN_v6,
	OP_NOT_F_v6,
	OP_NOT_V_v6,
	OP_NOT_S_v6,
	OP_NOT_ENT_v6,
	OP_NOT_FN_v6,
	OP_IF_v6,
	OP_IFNOT_v6,
	OP_CALL0_v6,
	OP_CALL1_v6,
	OP_CALL2_v6,
	OP_CALL3_v6,
	OP_CALL4_v6,
	OP_CALL5_v6,
	OP_CALL6_v6,
	OP_CALL7_v6,
	OP_CALL8_v6,
	OP_STATE_v6,
	OP_GOTO_v6,
	OP_AND_v6,
	OP_OR_v6,

	OP_BITAND_v6,
	OP_BITOR_v6,

	OP_v6_count
} pr_opcode_v6_e;
#define OP_BREAK 0x0200

typedef enum : pr_ushort_t {
#ifndef IN_DOXYGEN
#include "QF/progs/pr_opcode.hinc"
#endif
} pr_opcode_e;

// Used for both branch and comparison, with jump and call being ignored for
// comparison. For branches, the test is against zero, while for comparison,
// it's a cmp b (where cmp takes the place of "branch" in the enum names).
typedef enum {
	pr_branch_eq,
	pr_branch_lt,
	pr_branch_gt,
	pr_branch_jump,
	pr_branch_ne,
	pr_branch_ge,
	pr_branch_le,
	pr_branch_call,
} pr_branch_e;

#define OP_a_SHIFT (10)
#define OP_b_SHIFT (12)
#define OP_c_SHIFT (14)
#define OP_a_BASE (3 << OP_a_SHIFT)
#define OP_b_BASE (3 << OP_b_SHIFT)
#define OP_c_BASE (3 << OP_c_SHIFT)
#define OP_MASK (~(OP_a_BASE|OP_b_BASE|OP_c_BASE))

// statement operands are 16 bits, addressing mode needs 3, leaving 1 to
// avoid a clash with (non-existant) mode 7 and max sized return value
// this allows a return value size of 1024
#define OP_ret_SIZE_BITS (16 - 3 - 1)
#define OP_ret_SIZE_MASK ((1 << OP_ret_SIZE_BITS) - 1)
#define OP_ret_SIZE(c) (((c) & OP_ret_SIZE_MASK) + 1)
#define OP_ret_MODE(c) (((pr_ushort_t) (c)) >> OP_ret_SIZE_BITS)
#define OP_ret_VOID(c) (((pr_ushort_t) (c)) == 0xffff)

typedef enum {
	OP_with_zero,
	OP_with_base,
	OP_with_stack,
	OP_with_entity,
} pr_with_e;

typedef struct v6_opcode_s {
	const char *name;
	const char *opname;
	etype_t     type_a, type_b, type_c;
	unsigned int min_version;
	const char *fmt;
} v6_opcode_t;

extern const v6_opcode_t pr_v6_opcodes[];
const v6_opcode_t *PR_v6_Opcode (pr_ushort_t opcode) __attribute__((const));

typedef struct opcode_s {
	const char *opname;
	const char *mnemonic;
	int         widths[3];		///< component count for each argument (1-4)
	int         columns[3];		///< column count for each argument (1-4)
	etype_t     types[3];		///< component type for each argument
	const char *fmt;
} opcode_t;
extern const opcode_t pr_opcodes[512];
const opcode_t *PR_Opcode (pr_ushort_t opcode) __attribute__((const));

typedef struct dstatement_s {
	pr_opcode_e op;			// will be pr_opcode_v6_e for older progs
	pr_short_t  a,b,c;
} GCC_STRUCT dstatement_t;

typedef struct ddef_s {
	pr_ushort_t type;			// if DEF_SAVEGLOBAL bit is set
								// the variable needs to be saved in savegames
	pr_ushort_t ofs;
	pr_string_t name;
} ddef_t;

typedef struct xdef_s {
	pr_ptr_t    type;			///< pointer to type definition
	pr_ptr_t    ofs;			///< 32-bit version of ddef_t.ofs
} xdef_t;

typedef struct pr_xdefs_s {
	pr_ptr_t    xdefs;
	pr_int_t    num_xdefs;
} pr_xdefs_t;

typedef struct pr_def_s {
	pr_ushort_t type;
	pr_ushort_t size;			///< may not be correct
	pr_ptr_t    ofs;
	pr_string_t name;
	pr_ptr_t    type_encoding;
} pr_def_t;

typedef struct dparmsize_s {
	uint8_t     size:5;
	uint8_t     alignment:3;
} dparmsize_t;

#define	DEF_SAVEGLOBAL	(1<<15)

#define	PR_MAX_PARAMS	8
// maximum size of return value
#define PR_MAX_RETURN	(1 << OP_ret_SIZE_BITS)

typedef struct dfunction_s {
	pr_int_t    first_statement;	// negative numbers are builtins
	pr_uint_t   params_start;		// beginning of locals data space
	pr_uint_t   locals;				// total ints of params + locals

	pr_uint_t   profile;			// runtime

	pr_string_t name;				// source function name
	pr_string_t file;				// source file defined in

	pr_int_t    numparams;			// -ve is varargs (1s comp of real count)
	dparmsize_t param_size[PR_MAX_PARAMS];
} dfunction_t;

typedef struct pr_type_s {
	union {
		pr_int_t    value;
		pr_uint_t   uint_value;
		pr_float_t  float_value;
	};
} pr_type_t;

typedef pr_type_t pr_void_t;	// so size of void is 1

typedef struct pr_va_list_s {
	pr_int_t    count;
	pr_ptr_t    list;			// pr_type_t
} pr_va_list_t;

#define PROG_VERSION_ENCODE(a,b,c)	\
	( (((0x##a) & 0x0ff) << 24)		\
	 |(((0x##b) & 0xfff) << 12)		\
	 |(((0x##c) & 0xfff) <<  0) )
#define	PROG_ID_VERSION	6
#define	PROG_VERSION	PROG_VERSION_ENCODE(0,fff,014)

typedef struct pr_chunk_s {
	pr_uint_t   offset;
	pr_uint_t   count;
} pr_chunk_t;

typedef struct dprograms_s {
	pr_uint_t   version;
	pr_uint_t   crc;		// checksum of header file

	pr_chunk_t  statements;	// statement 0 is an error
	pr_chunk_t  globaldefs;
	pr_chunk_t  fielddefs;
	pr_chunk_t  functions;	// function 0 is an empty
	pr_chunk_t  strings;	// first string is a null string, count is bytes
	pr_chunk_t  globals;

	pr_uint_t   entityfields;
} dprograms_t;

#endif//__QF_pr_comp_h
