/*
	r_gui.c

	Ruamoko GUI support functions

	Copyright (C) 2022       Bill Currie <bill@taniwha.org>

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

#include "QF/draw.h"
#include "QF/progs.h"
#include "QF/quakefs.h"
#include "QF/render.h"

#include "QF/ui/canvas.h"
#include "QF/ui/font.h"
#include "QF/ui/glyphcache.h"
#include "QF/ui/passage.h"
#include "QF/ui/shaper.h"
#include "QF/ui/text.h"
#include "QF/ui/view.h"

#include "QF/plugin/vid_render.h"

#include "rua_internal.h"

typedef struct rua_passage_s {
	struct rua_passage_s *next;
	struct rua_passage_s **prev;
	passage_t  *passage;
} rua_passage_t;

typedef struct rua_fontset_s {
	struct rua_fontset_s *next;
	struct rua_fontset_s **prev;
	fontset_t  *fontset;
} rua_fontset_t;

typedef struct {
	progs_t    *pr;
	PR_RESMAP (rua_passage_t) passage_map;
	rua_passage_t *passages;

	PR_RESMAP (rua_fontset_t) fontset_map;
	rua_fontset_t *fontsets;

	text_shaper_t  *shaper;
	ecs_registry_t *reg;
	canvas_system_t csys;
	text_system_t   tsys;
	ecs_system_t    vsys;
	ecs_system_t    psys;
} gui_resources_t;

#define RESMAP_OBJ_TYPE rua_passage_t
#define RESMAP_PREFIX rua_passage_handle
#define RESMAP_MAP_PARAM gui_resources_t *res
#define RESMAP_MAP res->passage_map
#define RESMAP_ERROR(msg, ...) \
	    PR_RunError (res->pr, msg __VA_OPT__(,) __VA_ARGS__)
#include "resmap_template.cinc"
#define rua_passage_handle_get(reg,index) \
	    _rua_passage_handle_get(reg,index,__FUNCTION__)

#define RESMAP_OBJ_TYPE rua_fontset_t
#define RESMAP_PREFIX rua_fontset_handle
#define RESMAP_MAP_PARAM gui_resources_t *res
#define RESMAP_MAP res->fontset_map
#define RESMAP_ERROR(msg, ...) \
	    PR_RunError (res->pr, msg __VA_OPT__(,) __VA_ARGS__)
#include "resmap_template.cinc"
#define rua_fontset_handle_get(reg,index) \
	    _rua_fontset_handle_get(reg,index,__FUNCTION__)

static int
alloc_passage (gui_resources_t *res, passage_t *passage)
{
	qfZoneScoped (true);
	rua_passage_t *handle = rua_passage_handle_new (res);

	if (!handle) {
		return 0;
	}
	handle->next = res->passages;
	handle->prev = &res->passages;
	if (res->passages) {
		res->passages->prev = &handle->next;
	}
	res->passages = handle;
	handle->passage = passage;
	return rua_passage_handle_index (res, handle);
}

static int
alloc_fontset (gui_resources_t *res, fontset_t *fontset)
{
	qfZoneScoped (true);
	rua_fontset_t *handle = rua_fontset_handle_new (res);

	if (!handle) {
		return 0;
	}
	handle->next = res->fontsets;
	handle->prev = &res->fontsets;
	if (res->fontsets) {
		res->fontsets->prev = &handle->next;
	}
	res->fontsets = handle;
	handle->fontset = fontset;
	return rua_fontset_handle_index (res, handle);
}

static void
bi_gui_clear (progs_t *pr, void *_res)
{
	qfZoneScoped (true);
	gui_resources_t *res = _res;

	for (rua_passage_t *psg = res->passages; psg; psg = psg->next) {
		Passage_Delete (psg->passage);
	}
	res->passages = nullptr;
	rua_passage_handle_reset (res);

	for (rua_fontset_t *set = res->fontsets; set; set = set->next) {
		Fontset_Free (set->fontset);
	}
	res->fontsets = nullptr;
	rua_fontset_handle_reset (res);
}

static void
bi_gui_destroy (progs_t *pr, void *_res)
{
	qfZoneScoped (true);
	gui_resources_t *res = _res;
	Shaper_Delete (res->shaper);
	ECS_DelRegistry (res->reg);
	PR_RESDELMAP (res->passage_map);
	PR_RESDELMAP (res->fontset_map);
	free (res);
}

#define bi(x) static void bi_##x (progs_t *pr, void *_res)

bi (Passage_New)
{
	qfZoneScoped (true);
	gui_resources_t *res = _res;
	passage_t  *passage = Passage_New (res->psys);
	R_INT (pr) = alloc_passage (res, passage);
}

bi (Passage_ParseText)
{
	qfZoneScoped (true);
	gui_resources_t *res = _res;
	int         handle = P_INT (pr, 0);
	rua_passage_t *psg = rua_passage_handle_get (res, handle);
	const char *text = P_GSTRING (pr, 1);
	Passage_ParseText (psg->passage, text);
}

bi (Passage_Delete)
{
	qfZoneScoped (true);
	gui_resources_t *res = _res;
	int         handle = P_INT (pr, 0);
	rua_passage_t *psg = rua_passage_handle_get (res, handle);
	Passage_Delete (psg->passage);
	*psg->prev = psg->next;
	if (psg->next) {
		psg->next->prev = psg->prev;
	}
	rua_passage_handle_free (res, psg);
}

bi (Passage_ChildCount)
{
	qfZoneScoped (true);
	gui_resources_t *res = _res;
	rua_passage_t *psg = rua_passage_handle_get (res, P_INT (pr, 0));

	uint32_t    par = P_UINT (pr, 1);
	auto p = psg->passage;
	hierarchy_t *h = Ent_GetComponent (p->hierarchy, ecs_hierarchy, p->reg);
	R_UINT (pr) = h->childCount[par];
}

bi (Passage_GetChild)
{
	qfZoneScoped (true);
	gui_resources_t *res = _res;
	rua_passage_t *psg = rua_passage_handle_get (res, P_INT (pr, 0));

	auto p = psg->passage;
	hierarchy_t *h = Ent_GetComponent (p->hierarchy, ecs_hierarchy, p->reg);
	uint32_t    par = P_UINT (pr, 1);
	uint32_t    index = P_UINT (pr, 2);
	// root, paragraphs, words in each paragraph
	R_UINT (pr) = h->ent[h->childIndex[1 + par] + index];
}

bi (Fontset_Create)
{
	qfZoneScoped (true);
	gui_resources_t *res = _res;
	auto font_strs = &P_STRUCT (pr, pr_string_t, 0);
	pr_uint_t num_fonts = P_UINT (pr, 1);

	R_INT (pr) = 0;
	if (!font_strs || !num_fonts) {
		return;
	}
	const char *font_names[num_fonts];
	for (pr_uint_t i = 0; i < num_fonts; i++) {
		font_names[i] = PR_GetString (pr, font_strs[i]);
	}

	auto set = Fontset_Create (font_names, num_fonts);
	if (!set) {
		return;
	}
	R_INT (pr) = alloc_fontset (res, set);
}

bi (Fontset_Free)
{
	qfZoneScoped (true);
	gui_resources_t *res = _res;
	int         handle = P_INT (pr, 0);
	rua_fontset_t *set = rua_fontset_handle_get (res, handle);
	Fontset_Free (set->fontset);
	*set->prev = set->next;
	if (set->next) {
		set->next->prev = set->prev;
	}
	rua_fontset_handle_free (res, set);
}

static void
draw_glyphs (view_pos_t *abs, glyphset_t *glyphset, glyphref_t *gref)
{
	qfZoneScoped (true);
	uint32_t    count = gref->count;
	glyphobj_t *glyph = glyphset->glyphs + gref->start;

	while (count-- > 0) {
		glyphobj_t *g = glyph++;
		r_funcs->draw.Glyph (abs->x + g->x, abs->y + g->y,
							 g->key.fontid, g->key.glyphid, 254);
	}
}

static void
draw_box (view_pos_t *abs, view_pos_t *len, uint32_t ind, int c)
{
	qfZoneScoped (true);
	int x = abs[ind].x;
	int y = abs[ind].y;
	int w = len[ind].x;
	int h = len[ind].y;
	r_funcs->draw.Line (x, y, x + w, y, c);
	r_funcs->draw.Line (x, y + h, x + w, y + h, c);
	r_funcs->draw.Line (x, y, x, y + h, c);
	r_funcs->draw.Line (x + w, y, x + w, y + h, c);
}

bi (Text_Draw)
{
	qfZoneScoped (true);
	gui_resources_t *res = _res;
	uint32_t    passage_glyphs = res->tsys.text_base + text_passage_glyphs;
	uint32_t    glyphs = res->tsys.text_base + text_glyphs;
	uint32_t    vhref = res->tsys.view_base + view_href;
	ecs_pool_t *pool = &res->reg->comp_pools[passage_glyphs];
	uint32_t    count = pool->count;
	uint32_t   *ent = pool->dense;
	glyphset_t *glyphset = pool->data;

	while (count-- > 0) {
		view_t      psg_view = { .id = *ent++, .reg = res->reg, .comp = vhref};
		// first child is always a paragraph view, and all views after the
		// first paragraph's first child are all text views
		view_t      para_view = View_GetChild (psg_view, 0);
		view_t      text_view = View_GetChild (para_view, 0);
		glyphset_t *gs = glyphset++;
		hierref_t   href = View_GetRef (text_view);
		hierarchy_t *h = Ent_GetComponent (href.id, ecs_hierarchy, res->reg);
		view_pos_t *abs = h->components[view_abs];
		view_pos_t *len = h->components[view_len];

		for (uint32_t i = href.index; i < h->num_objects; i++) {
			glyphref_t *gref = Ent_GetComponent (h->ent[i], glyphs, res->reg);
			draw_glyphs (&abs[i], gs, gref);

			if (0) draw_box (abs, len, i, 253);
		}
		if (0) {
			for (uint32_t i = 1; i < href.index; i++) {
				draw_box (abs, len, i, 251);
			}
		}
	}
	Shaper_FlushUnused (res->shaper);
}

bi (Text_SetFont)
{
	qfZoneScoped (true);
	gui_resources_t *res = _res;
	uint32_t    id = P_UINT (pr, 0);
	int         handle = P_INT (pr, 1);
	rua_fontset_t *set = rua_fontset_handle_get (res, handle);
	Text_SetFont (res->tsys, id, set->fontset);
}

bi (View_Delete)
{
	qfZoneScoped (true);
	gui_resources_t *res = _res;
	uint32_t    viewid = P_UINT (pr, 0);
	view_t      view = View_FromEntity (res->vsys, viewid);
	View_Delete (view);
}

bi (View_ChildCount)
{
	qfZoneScoped (true);
	gui_resources_t *res = _res;
	uint32_t    viewid = P_UINT (pr, 0);
	view_t      view = View_FromEntity (res->vsys, viewid);
	R_UINT (pr) = View_ChildCount (view);
}

bi (View_GetChild)
{
	qfZoneScoped (true);
	gui_resources_t *res = _res;
	uint32_t    viewid = P_UINT (pr, 0);
	uint32_t    index = P_UINT (pr, 1);
	view_t      view = View_FromEntity (res->vsys, viewid);
	R_UINT (pr) = View_GetChild (view, index).id;
}

bi (View_SetPos)
{
	qfZoneScoped (true);
	gui_resources_t *res = _res;
	uint32_t    viewid = P_UINT (pr, 0);
	int         x = P_INT (pr, 1);
	int         y = P_INT (pr, 2);
	view_t      view = View_FromEntity (res->vsys, viewid);
	View_SetPos (view, x, y);
}

bi (View_SetLen)
{
	qfZoneScoped (true);
	gui_resources_t *res = _res;
	uint32_t    viewid = P_UINT (pr, 0);
	int         x = P_INT (pr, 1);
	int         y = P_INT (pr, 2);
	view_t      view = View_FromEntity (res->vsys, viewid);
	View_SetLen (view, x, y);
}

bi (View_GetLen)
{
	qfZoneScoped (true);
	gui_resources_t *res = _res;
	uint32_t    viewid = P_UINT (pr, 0);
	view_t      view = View_FromEntity (res->vsys, viewid);
	view_pos_t  l = View_GetLen (view);
	R_var (pr, ivec2) = (pr_ivec2_t) { l.x, l.y };
}

bi (View_UpdateHierarchy)
{
	qfZoneScoped (true);
	gui_resources_t *res = _res;
	uint32_t    viewid = P_UINT (pr, 0);
	view_t      view = View_FromEntity (res->vsys, viewid);
	View_UpdateHierarchy (view);
}

#undef bi
#define bi(x,np,params...) {#x, bi_##x, -1, np, {params}}
#define p(type) PR_PARAM(type)
#define P(a, s) { .size = (s), .alignment = BITOP_LOG2 (a), }
static builtin_t builtins[] = {
	bi(Passage_New,         0),
	bi(Passage_ParseText,   2, p(ptr), p(string)),
	bi(Passage_Delete,      1, p(ptr)),
	bi(Passage_ChildCount,  2, p(ptr), p(uint)),
	bi(Passage_GetChild,    3, p(ptr), p(uint), p(uint)),

	bi(Fontset_Create,      2, p(ptr), p(uint)),
	bi(Fontset_Free,        2, p(uint)),

	bi(View_Delete,         1, p(uint)),
	bi(View_ChildCount,     1, p(uint)),
	bi(View_GetChild,       2, p(uint), p(uint)),
	bi(View_SetPos,         3, p(uint), p(int), p(int)),
	bi(View_SetLen,         3, p(uint), p(int), p(int)),
	bi(View_GetLen,         1, p(uint)),
	bi(View_UpdateHierarchy,1, p(uint)),

	bi(Text_Draw,           0),

	bi(Text_SetFont,        2, p(uint), p(uint)),

	{0}
};

void
RUA_GUI_Init (progs_t *pr, int secure)
{
	qfZoneScoped (true);
	gui_resources_t *res = calloc (1, sizeof (gui_resources_t));
	res->pr = pr;

	PR_Resources_Register (pr, "GUI", res, bi_gui_clear, bi_gui_destroy);
	PR_RegisterBuiltins (pr, builtins, res);

	res->reg = ECS_NewRegistry ("rua gui");

	Canvas_InitSys (&res->csys, res->reg);
	res->csys.sched = RUA_GetSched (pr);

	res->tsys = (text_system_t) {
		.reg = res->reg,
		.view_base = res->csys.view_base,
		.text_base = res->csys.text_base,
	};
	res->vsys = (ecs_system_t) {
		.reg = res->reg,
		.base = res->csys.view_base,
	};
	res->psys = (ecs_system_t) {
		.reg = res->reg,
		.base = ECS_RegisterComponents (res->reg, passage_components,
										passage_comp_count),
	};
	ECS_CreateComponentPools (res->reg);
	res->shaper = Shaper_New ();
}

canvas_system_t *
RUA_GUI_GetCanvasSystem (progs_t *pr)
{
	qfZoneScoped (true);
	gui_resources_t *res = PR_Resources_Find (pr, "GUI");
	return &res->csys;
}

passage_t *
RUA_GUI_GetPassage (progs_t *pr, int handle)
{
	qfZoneScoped (true);
	gui_resources_t *res = PR_Resources_Find (pr, "GUI");
	auto psg = rua_passage_handle_get (res, handle);
	return psg->passage;
}

fontset_t *
RUA_GUI_GetFontset (progs_t *pr, int handle)
{
	qfZoneScoped (true);
	gui_resources_t *res = PR_Resources_Find (pr, "GUI");
	auto set = rua_fontset_handle_get (res, handle);
	return set->fontset;
}
