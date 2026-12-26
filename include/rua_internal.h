/*
	rua_internal.h

	ruamoko internal prototypes

	Copyright (C) 2001 Bill Currie

	Author: Bill Currie
	Date: 2003/1/15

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

#ifndef __rua_internal_h
#define __rua_internal_h

#include "QF/quakeio.h"

typedef struct animstate_s animstate_t;
typedef struct canvas_system_s canvas_system_t;
typedef struct dstring_s dstring_t;
typedef struct fontset_s fontset_t;
typedef struct model_s model_t;
typedef struct passage_s passage_t;
typedef struct plitem_s plitem_t;
typedef struct progs_s progs_t;
typedef struct scene_s scene_t;
typedef struct set_s set_t;
typedef struct sizebuf_s sizebuf_t;
typedef struct wssched_s wssched_t;

wssched_t *RUA_GetSched (progs_t *pr);

void RUA_Secured (progs_t *pr, void *_res)__attribute__((noreturn));
void RUA_Cbuf_Init (progs_t *pr, int secure);
void RUA_Cmd_Init (progs_t *pr, int secure);
void RUA_Cvar_Init (progs_t *pr, int secure);
void RUA_Dirent_Init (progs_t *pr, int secure);
void RUA_Hash_Init (progs_t *pr, int secure);
void RUA_Math_Init (progs_t *pr, int secure);
void RUA_MsgBuf_Init (progs_t *pr, int secure);
void RUA_Obj_Init (progs_t *pr, int secure);
void RUA_Plist_Init (progs_t *pr, int secure);
void RUA_Runtime_Init (progs_t *pr, int secure);
void RUA_Script_Init (progs_t *pr, int secure);
void RUA_Set_Init (progs_t *pr, int secure);

void RUA_Stdlib_Init (progs_t *pr, int secure);
void RUA_String_Init (progs_t *pr, int secure);
void RUA_QFile_Init (progs_t *pr, int secure);
void RUA_QFS_Init (progs_t *pr, int secure);

set_t *Set_GetSet (progs_t *pr, int setid);

int MsgBuf_New (progs_t *pr);
sizebuf_t *MsgBuf_GetSizebuf (progs_t *pr, int msgbuf);

// the variable args are assumed to come immediately after fmt_arg
void RUA_Sprintf (progs_t *pr, dstring_t *dstr, const char *func, int fmt_arg);

int QFile_AllocHandle (progs_t *pr, QFile *file);
QFile *QFile_GetFile (progs_t *pr, int handle);
plitem_t *Plist_GetItem (progs_t *pr, int handle);

void RUA_GUI_Init (progs_t *pr, int secure);
canvas_system_t *RUA_GUI_GetCanvasSystem (progs_t *pr);
passage_t *RUA_GUI_GetPassage (progs_t *pr, int handle);
fontset_t *RUA_GUI_GetFontset (progs_t *pr, int handle);

void RUA_IMUI_Init (progs_t *pr, int secure);
void RUA_Input_Init (progs_t *pr, int secure);
void RUA_Mersenne_Init (progs_t *pr, int secure);
void RUA_Model_Init (progs_t *pr, int secure);
model_t *Model_GetModel (progs_t *pr, int handle);
animstate_t *Model_GetAnimstate (progs_t *pr, pr_int_t handle);
void RUA_Scene_Init (progs_t *pr, int secure);
scene_t *Scene_GetScene (progs_t *pr, pr_ulong_t handle);

#endif//__rua_internal_h
