/*
	text.c

	Font text management

	Copyright (C) 2022 Bill Currie <bill@taniwha.org>

	Author: Bill Currie <bill@taniwha.org>
	Date: 2022/8/26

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
#include <math.h>

#include "QF/mathlib.h"
#include "QF/quakefs.h"
#include "QF/sys.h"

#include "QF/ui/font.h"
#include "QF/ui/glyphcache.h"
#include "QF/ui/passage.h"
#include "QF/ui/shaper.h"
#include "QF/ui/text.h"
#include "QF/ui/view.h"

#include "compat.h"

static void
text_passage_glyphs_destroy (void *_glyphset, ecs_registry_t *reg,
							 uint32_t ent, const component_t *component)
{
	qfZoneScoped (true);
	glyphset_t *glyphset = _glyphset;
	free (glyphset->glyphs);
}

static void
text_features_create (void *_features, ecs_registry_t *reg, uint32_t ent,
					  const component_t *component)
{
	qfZoneScoped (true);
	featureset_t *features = _features;
	*features = (featureset_t) DARRAY_STATIC_INIT (4);
}

static void
text_features_destroy (void *_features, ecs_registry_t *reg, uint32_t ent,
					   const component_t *component)
{
	qfZoneScoped (true);
	featureset_t *features = _features;
	DARRAY_CLEAR (features);
}

const component_t text_components[text_comp_count] = {
	[text_passage_glyphs] = {
		.size = sizeof (glyphset_t),
		.name = "passage glyphs",
		.destroy = text_passage_glyphs_destroy,
	},
	[text_glyphs] = {
		.size = sizeof (glyphref_t),
		.name = "glyphs",
	},
	[text_color] = {
		.size = sizeof (uint32_t),
		.name = "color",
	},
	[text_ptsize] = {
		.size = sizeof (int16_t),
		.name = "ptsize",
	},
	[text_script] = {
		.size = sizeof (script_component_t),
		.name = "script",
	},
	[text_fontset] = {
		.size = sizeof (fontset_t *),
		.name = "fontset",
	},
	[text_features] = {
		.size = sizeof (featureset_t),
		.name = "features",
		.create = text_features_create,
		.destroy = text_features_destroy,
	},
};

typedef struct glyphnode_s {
	struct glyphnode_s *next;
	uint32_t    ent;
	uint32_t    count;
	glyphobj_t *glyphs;
	view_pos_t *pens;
	uint32_t   *clusters;
	int         mins[2];
	int         maxs[2];
	view_pos_t  advance;
} glyphnode_t;

static view_resize_f para_flow_funcs[] = {
	[text_right_down]   = view_flow_right_down,
	[text_left_down]    = view_flow_left_down,
	[text_down_right]   = view_flow_down_right,
	[text_up_right]     = view_flow_up_right,
	[text_right_up]     = view_flow_right_up,
	[text_left_up]      = view_flow_left_up,
	[text_down_left]    = view_flow_down_left,
	[text_up_left]      = view_flow_up_left,
};

static void
text_flow_vertical (view_t view, view_pos_t len)
{
	qfZoneScoped (true);
	auto ref = View_GetRef (view);
	hierarchy_t *h = Ent_GetComponent (ref.id, ecs_hierarchy, view.reg);
	view_pos_t *vlen = h->components[view_len];
	vlen[ref.index].y = 0;
}

static void
text_flow_horizontal (view_t view, view_pos_t len)
{
	qfZoneScoped (true);
	auto ref = View_GetRef (view);
	hierarchy_t *h = Ent_GetComponent (ref.id, ecs_hierarchy, view.reg);
	view_pos_t *vlen = h->components[view_len];
	vlen[ref.index].x = 0;
}

static view_resize_f text_flow_funcs[] = {
	[text_right_down]   = text_flow_vertical,
	[text_left_down]    = text_flow_vertical,
	[text_down_right]   = text_flow_horizontal,
	[text_up_right]     = text_flow_horizontal,
	[text_right_up]     = text_flow_vertical,
	[text_left_up]      = text_flow_vertical,
	[text_down_left]    = text_flow_horizontal,
	[text_up_left]      = text_flow_horizontal,
};

static glyphkey_t
glyphcache_make_key (uint16_t glyphid, const shaping_t *shaping,
					 int x, int y, uint16_t render_mode)
{
	qfZoneScoped (true);
	return (glyphkey_t) {
		.glyphid = glyphid,
		.fontid = shaping->font->fontid,
		.ptsize = shaping->ptsize,
		.subpixel_x = (x & 0x3f) >> 4,
		.subpixel_y = (y & 0x3f) >> 4,
		.render_mode = render_mode,
	};
};

static view_pos_t
layout_glyphs (glyphnode_t *node, const shaping_t *shaping,
			   unsigned glyphCount, const hb_glyph_info_t *glyphInfo,
			   const hb_glyph_position_t *glyphPos)
{
	qfZoneScoped (true);
	int         x = 0, y = 0;
	auto metrics = &shaping->font->face->size->metrics;

	// Seed vertical bounds from the font's line metrics (already 26.6!)
	// Note: in FreeType, descender is negative, ascender is positive.
	if (glyphCount > 0) {
		node->mins[1] = metrics->descender;
		node->maxs[1] = metrics->ascender;
	}
	for (unsigned k = 0; k < glyphCount; k++) {
		uint32_t    glyphid = glyphInfo[k].codepoint;
		uint32_t    cluster = glyphInfo[k].cluster;

		int         xp = glyphPos[k].x_offset;
		int         yp = glyphPos[k].y_offset;
		int         xa = glyphPos[k].x_advance;
		int         ya = glyphPos[k].y_advance;

		node->mins[0] = min (node->mins[0], min (x, x + xa));
		node->maxs[0] = max (node->maxs[0], max (x, x + xa));

		if (ya) {
			node->mins[1] = min (node->mins[1], min (y, y + ya));
			node->maxs[1] = max (node->maxs[1], max (y, y + ya));
		}

		node->glyphs[k] = (glyphobj_t) {
			.key = glyphcache_make_key (glyphid, shaping, x + xp, y - yp, 0),
			.x = x + xp,
			.y = y - yp,
		};
		node->pens[k] = (view_pos_t) { .x = x, .y = y };
		node->clusters[k] = cluster;
		x += xa;
		y += ya;
	}
	node->advance = (view_pos_t) { .x = x, .y = y };
	return node->advance;
}

static void
configure_textview (view_t textview, glyphset_t *glyphset, glyphnode_t *node,
					uint32_t glyphref_base, uint32_t c_glyphs,
					bool vertical)
{
	qfZoneScoped (true);
	auto glyphs = glyphset->glyphs;
	auto clusters = glyphset->clusters;
	auto pens = glyphset->pens;
	glyphref_t  glyph_ref = {
		.start = glyphref_base,
		.count = node->count,
	};
	for (uint32_t k = 0; k < node->count; k++) {
		glyphobj_t *go = node->glyphs + k;
		glyphs[glyphref_base + k] = (glyphobj_t) {
			.key = go->key,
			.cacheind = go->cacheind,
			.x = vertical ? go->x + node->mins[0] : go->x,
			.y = vertical ? go->y : go->y + node->maxs[1],
		};
		clusters[glyphref_base + k] = node->clusters[k];
		pens[glyphref_base + k] = vertical ? node->pens[k].y : node->pens[k].x;
	}
	view_pos_t size = {
		.x = (node->maxs[0] - node->mins[0]),
		.y = (node->maxs[1] - node->mins[1]),
	};
	Ent_SetComponent (textview.id, c_glyphs, textview.reg, &glyph_ref);
	View_SetPos (textview, vertical ? node->mins[0] : 0,
						   vertical ? 0 : -node->mins[1]);
	View_SetLen (textview, vertical ? size.x : node->advance.x,
						   vertical ? node->advance.y : size.y);
	View_Control (textview)->free_x = 1;
	View_Control (textview)->free_y = 1;
}

static bool
set_shaping (shaping_t *shaping, uint32_t ent, text_system_t textsys,
			 shaping_t *def_shaping)
{
	qfZoneScoped (true);
	auto reg = textsys.reg;
	uint32_t c_ptsize = textsys.text_base + text_ptsize;
	uint32_t c_script = textsys.text_base + text_script;
	uint32_t c_features = textsys.text_base + text_features;
	bool changed = false;

	if (Ent_HasComponent (ent, c_ptsize, reg)) {
		auto ptsize = *(int16_t *) Ent_GetComponent (ent, c_ptsize, reg);
		changed |= shaping->ptsize != ptsize;
		shaping->ptsize = ptsize;
	} else if (def_shaping) {
		auto ptsize = def_shaping->ptsize;;
		changed |= shaping->ptsize != ptsize;
		shaping->ptsize = ptsize;
	}
	if (Ent_HasComponent (ent, c_script, reg)) {
		auto script = Ent_GetComponent (ent, c_script, reg);
		changed |= shaping->script != script;
		shaping->script = script;
	} else if (def_shaping) {
		auto script = def_shaping->script;
		changed |= shaping->script != script;
		shaping->script = script;
	}
	if (Ent_HasComponent (ent, c_features, reg)) {
		auto features = Ent_GetComponent(ent, c_features, reg);
		changed |= shaping->features != features;
		shaping->features = features;
	} else if (def_shaping) {
		auto features = def_shaping->features;
		changed |= shaping->features != features;
		shaping->features = features;
	}
	return changed;
}

view_t
Text_PassageView (text_system_t textsys, view_t parent, fontset_t *fontset,
				  int16_t ptsize, passage_t *passage, text_shaper_t *shaper)
{
	qfZoneScoped (true);
	auto reg = textsys.reg;
	uint32_t c_script = textsys.text_base + text_script;
	uint32_t c_glyphs = textsys.text_base + text_glyphs;
	uint32_t c_passage_glyphs = textsys.text_base + text_passage_glyphs;
	uint32_t psg_ent = passage->hierarchy;
	hierarchy_t *h = Ent_GetComponent (psg_ent, ecs_hierarchy, reg);
	psg_text_t *text_objects = h->components[passage_type_text_obj];
	glyphnode_t *glyph_nodes = nullptr;
	glyphnode_t **head = &glyph_nodes;

	script_component_t psg_script = {
		.script = HB_SCRIPT_LATIN,
		.direction = text_right_down,
		.language = hb_language_from_string ("en", 2),
	};
	featureset_t psg_features = DARRAY_STATIC_INIT (0);
	shaping_t   psg_shaping = {
		.script = &psg_script,
		.ptsize = ptsize,
		.features = &psg_features,
		.font = fontset->fonts[0],
	};
	set_shaping (&psg_shaping, psg_ent, textsys, nullptr);

	uint32_t    glyph_count = 0;

	// passages have only the root, paragraphs, and text objects in their
	// hierarchies
	for (uint32_t i = 0; i < h->childCount[0]; i++) {
		uint32_t    paragraph = h->childIndex[0] + i;
		uint32_t    para_ent = h->ent[paragraph];

		shaping_t   para_shaping = psg_shaping;
		set_shaping (&para_shaping, para_ent, textsys, nullptr);

		shaping_t   txt_shaping = para_shaping;
		const char *str = nullptr;
		uint32_t    len = 0;
		uint32_t    base_ind = 0;
		for (uint32_t j = 0; j < h->childCount[paragraph]; j++) {
			uint32_t    textind = h->childIndex[paragraph] + j;
			uint32_t    text_ent = h->ent[textind];
			psg_text_t *textobj = &text_objects[textind];
			if (!str) {
				str = passage->text + textobj->text;
			}
			len += textobj->size;

			uint32_t next = j + 1;
			if (set_shaping (&txt_shaping, text_ent, textsys, &para_shaping)
				|| next == h->childCount[paragraph]) {

				auto shaped_glyphs = Shaper_ShapeText (shaper, &txt_shaping,
													   str, len);
				auto glyphInfo = shaped_glyphs.glyphInfo;
				auto glyphPos = shaped_glyphs.glyphPos;

				uint32_t gind = 0;
				uint32_t tind = 0;
				for (uint32_t ind = base_ind; ind < next; ind++) {
					auto to = &text_objects[h->childIndex[paragraph] + ind];
					uint32_t end_cluster = tind + to->size;
					uint32_t start_gind = gind;
					while (gind < shaped_glyphs.count
						   && glyphInfo[gind].cluster < end_cluster) {
						gind++;
					}
					uint32_t c = gind - start_gind;
					tind = end_cluster;

					*head = alloca (sizeof (glyphnode_t));
					**head = (glyphnode_t) {
						.ent = h->ent[textind],
						.count = c,
						.glyphs = alloca (sizeof (glyphobj_t[c])),
						.pens = alloca (sizeof (view_pos_t[c])),
						.clusters = alloca (sizeof (uint32_t[c])),
						.mins = { 0, 0 },
						.maxs = { INT32_MIN, INT32_MIN },
					};
					glyph_count += c;
					layout_glyphs (*head, &txt_shaping, c,
								   glyphInfo + start_gind,
								   glyphPos + start_gind);

					head = &(*head)->next;
				}

				str = nullptr;
				len = 0;
				base_ind = next;
			}
		}
	}
	ecs_system_t viewsys = { reg, textsys.view_base };
	if (Ent_HasComponent (h->ent[0], viewsys.base + view_href, viewsys.reg)) {
		Ent_RemoveComponent (h->ent[0], viewsys.base + view_href, viewsys.reg);
		h = Ent_GetComponent (passage->hierarchy, ecs_hierarchy, reg);
	}
	view_t      passage_view = View_AddToEntity (h->ent[0], viewsys, parent,
												 false);
	View_SetOnResize (passage_view, text_flow_funcs[psg_script.direction]);
	h = Ent_GetComponent (passage->hierarchy, ecs_hierarchy, reg);
	glyphref_t  passage_ref = {};
	glyphobj_t *glyphs = malloc (sizeof (glyphobj_t[glyph_count])
								+sizeof (uint32_t[glyph_count])
								+sizeof (uint32_t[glyph_count]));
	uint32_t   *clusters = (uint32_t *) &glyphs[glyph_count];
	uint32_t   *pens = &clusters[glyph_count];
	glyphset_t glyphset = {
		.glyphs = glyphs,
		.clusters = clusters,
		.pens = pens,
		.count = glyph_count,
	};
	glyphnode_t *g = glyph_nodes;
	// paragraph flow
	for (uint32_t i = 0; i < h->childCount[0]; i++) {
		uint32_t    paragraph = h->childIndex[0] + i;
		uint32_t    para_ent = h->ent[paragraph];
		text_dir_e  para_direction = psg_script.direction;
		if (Ent_HasComponent (para_ent, c_script, reg)) {
			script_component_t *s = Ent_GetComponent (para_ent, c_script,
													  reg);
			para_direction = s->direction;
		}
		bool        para_vertical = !!(para_direction & 2);

		view_t      paraview = View_AddToEntity (h->ent[paragraph], viewsys,
												 passage_view, false);
		View_Control (paraview)->free_x = 1;
		View_Control (paraview)->free_y = 1;
		glyphref_t  pararef = { .start = passage_ref.count };
		for (uint32_t j = 0; j < h->childCount[paragraph]; j++, g = g->next) {
			uint32_t    to = h->childIndex[paragraph] + j;
			view_t      textview = View_AddToEntity (h->ent[to], viewsys,
													 paraview, false);
			configure_textview (textview, &glyphset, g, passage_ref.count,
								c_glyphs, para_vertical);
			View_SetGravity (textview, grav_flow);
			passage_ref.count += g->count;
		}
		pararef.count = passage_ref.count - pararef.start;
		Ent_SetComponent (paraview.id, c_glyphs, reg, &pararef);

		View_SetOnResize (paraview, para_flow_funcs[para_direction]);
		View_SetResize (paraview, !para_vertical, para_vertical);
		View_SetGravity (paraview, grav_northwest);
		View_Control (paraview)->flow_size = 1;
		View_Control (paraview)->flow_parent = 1;
	}
	Ent_SetComponent (passage_view.id, c_glyphs, reg, &passage_ref);
	if (Ent_HasComponent (passage_view.id, c_passage_glyphs, reg)) {
		// free the glyphs directly to avoid unnecessary motion in the
		// component pool (more for order preservation than it being overly
		// expensive);
		glyphset_t *gs = Ent_GetComponent (passage_view.id, c_passage_glyphs,
										   reg);
		free (gs->glyphs);
	}
	Ent_SetComponent (passage_view.id, c_passage_glyphs, reg, &glyphset);
	return passage_view;
}

view_pos_t
Text_Size (fontset_t *fontset, int16_t ptsize, const char *str, uint32_t len,
		   script_component_t *sc, featureset_t *fs,
		   text_shaper_t *shaper)
{
	qfZoneScoped (true);
	glyphnode_t *glyph_nodes = nullptr;
	glyphnode_t **head = &glyph_nodes;

	script_component_t script = {
		.script = sc ? sc->script : HB_SCRIPT_LATIN,
		.direction = sc ? sc->direction : text_right_down,
		.language = sc ? sc->language : hb_language_from_string ("en", 2),
	};
	bool string_vertical = !!(script.direction & 2);
	featureset_t text_features = DARRAY_STATIC_INIT (0);
	auto font = fontset->fonts[0];
	shaping_t   shaping = {
		.script = &script,
		.ptsize = ptsize,
		.features = fs ? fs : &text_features,
		.font = font,
	};

	auto shaped_glyphs = Shaper_ShapeText (shaper, &shaping, str, len);
	unsigned    c = shaped_glyphs.count;
	auto glyphInfo = shaped_glyphs.glyphInfo;
	auto glyphPos = shaped_glyphs.glyphPos;

	*head = alloca (sizeof (glyphnode_t));
	**head = (glyphnode_t) {
		.ent = nullent,
		.count = c,
		.glyphs = alloca (sizeof (glyphobj_t[c])),
		.pens = alloca (sizeof (view_pos_t[c])),
		.clusters = alloca (sizeof (uint32_t[c])),
		.mins = { 0, 0 },
		.maxs = { INT32_MIN, INT32_MIN },
	};
	auto size = layout_glyphs (*head, &shaping, c, glyphInfo, glyphPos);
	if (!size.x) {
		size.x = (*head)->maxs[0] - (*head)->mins[0];
	}
	if (!size.y) {
		size.y = (*head)->maxs[1] - (*head)->mins[1];
	}
	if (!string_vertical) {
		int ascender = font->face->size->metrics.ascender;
		int descender = font->face->size->metrics.descender;
		size.y = ascender - descender;
	}
	return size;
}

static view_t
text_stringview (text_system_t textsys, view_t parent, shaping_t *shaping,
				 shaped_glyphs_t shaped_glyphs, bool string_vertical)
{
	qfZoneScoped (true);

	auto reg = textsys.reg;
	uint32_t c_glyphs = textsys.text_base + text_glyphs;
	uint32_t c_passage_glyphs = textsys.text_base + text_passage_glyphs;
	glyphnode_t *glyph_nodes = nullptr;
	glyphnode_t **head = &glyph_nodes;

	uint32_t    glyph_count = 0;
	unsigned    c = shaped_glyphs.count;
	auto glyphInfo = shaped_glyphs.glyphInfo;
	auto glyphPos = shaped_glyphs.glyphPos;

	*head = alloca (sizeof (glyphnode_t));
	**head = (glyphnode_t) {
		.ent = nullent,
		.count = c,
		.glyphs = alloca (sizeof (glyphobj_t[c])),
		.pens = alloca (sizeof (view_pos_t[c])),
		.clusters = alloca (sizeof (uint32_t[c])),
		.mins = { 0, 0 },
		.maxs = { INT32_MIN, INT32_MIN },
	};
	glyph_count += c;
	layout_glyphs (*head, shaping, c, glyphInfo, glyphPos);

	head = &(*head)->next;

	ecs_system_t viewsys = { reg, textsys.view_base };
	view_t      stringview = View_New (viewsys, parent);
	glyphref_t  passage_ref = {};
	glyphobj_t *glyphs = malloc (sizeof (glyphobj_t[glyph_count])
								+sizeof (uint32_t[glyph_count])
								+sizeof (uint32_t[glyph_count]));
	uint32_t   *clusters = (uint32_t *) &glyphs[glyph_count];
	uint32_t   *pens = &clusters[glyph_count];
	glyphset_t glyphset = {
		.glyphs = glyphs,
		.clusters = clusters,
		.pens = pens,
		.count = glyph_count,
	};
	glyphnode_t *g = glyph_nodes;
	configure_textview (stringview, &glyphset, g, passage_ref.count, c_glyphs,
						string_vertical);
	passage_ref.count += g->count;

	Ent_SetComponent (stringview.id, c_passage_glyphs, reg, &glyphset);
	return stringview;
}

view_t
Text_StringView (text_system_t textsys, view_t parent,
				 fontset_t *fontset, int16_t ptsize,
				 const char *str, uint32_t len,
				 script_component_t *sc, featureset_t *fs,
				 text_shaper_t *shaper)
{
	qfZoneScoped (true);
	script_component_t script = {
		.script = sc ? sc->script : HB_SCRIPT_LATIN,
		.direction = sc ? sc->direction : text_right_down,
		.language = sc ? sc->language : hb_language_from_string ("en", 2),
	};
	bool string_vertical = !!(script.direction & 2);
	featureset_t text_features = DARRAY_STATIC_INIT (0);
	shaping_t   shaping = {
		.script = &script,
		.ptsize = ptsize,
		.features = fs ? fs : &text_features,
		.font = fontset->fonts[0],
	};

	auto shaped_glyphs = Shaper_ShapeText (shaper, &shaping, str, len);
	return text_stringview (textsys, parent, &shaping, shaped_glyphs,
							string_vertical);
}

view_t
Text_String32View (text_system_t textsys, view_t parent,
				   fontset_t *fontset, int16_t ptsize,
				   const uint32_t *str, uint32_t len,
				   script_component_t *sc, featureset_t *fs,
				   text_shaper_t *shaper)
{
	qfZoneScoped (true);

	script_component_t script = {
		.script = sc ? sc->script : HB_SCRIPT_LATIN,
		.direction = sc ? sc->direction : text_right_down,
		.language = sc ? sc->language : hb_language_from_string ("en", 2),
	};
	bool string_vertical = !!(script.direction & 2);
	featureset_t text_features = DARRAY_STATIC_INIT (0);
	shaping_t   shaping = {
		.script = &script,
		.ptsize = ptsize,
		.features = fs ? fs : &text_features,
		.font = fontset->fonts[0],
	};

	auto shaped_glyphs = Shaper_ShapeText32 (shaper, &shaping, str, len);
	return text_stringview (textsys, parent, &shaping, shaped_glyphs,
							string_vertical);
}

void
Text_SetScript (text_system_t textsys, uint32_t textid, const char *lang,
				hb_script_t script, text_dir_e dir)
{
	qfZoneScoped (true);
	script_component_t scr = {
		.language = hb_language_from_string (lang, strlen (lang)),
		.script = script,
		.direction = dir,
	};
	Ent_SetComponent (textid, textsys.text_base + text_script, textsys.reg,
					  &scr);
}

void
Text_SetFont (text_system_t textsys, uint32_t textid, fontset_t *fontset)
{
	qfZoneScoped (true);
	Ent_SetComponent (textid, textsys.text_base + text_fontset, textsys.reg,
					  &fontset);
}

void
Text_SetPtSize (text_system_t textsys, uint32_t textid, int16_t ptsize)
{
	qfZoneScoped (true);
	Ent_SetComponent (textid, textsys.text_base + text_ptsize, textsys.reg,
					  &ptsize);
}

void
Text_SetFeatures (text_system_t textsys, uint32_t textid,
				  featureset_t *features)
{
	qfZoneScoped (true);
	uint32_t    features_comp = textsys.text_base + text_features;
	if (Ent_HasComponent (textid, features_comp, textsys.reg)) {
		Ent_RemoveComponent (textid, features_comp, textsys.reg);
	}
	featureset_t *f = Ent_SetComponent (textid, features_comp, textsys.reg, 0);
	DARRAY_RESIZE (f, features->size);
	memcpy (f->a, features->a, features->size * sizeof (hb_feature_t));
}

void
Text_AddFeature (text_system_t textsys, uint32_t textid, hb_feature_t feature)
{
	qfZoneScoped (true);
	uint32_t    features_comp = textsys.text_base + text_features;
	if (!Ent_HasComponent (textid, features_comp, textsys.reg)) {
		Ent_SetComponent (textid, features_comp, textsys.reg, 0);
	}
	featureset_t *f = Ent_GetComponent (textid, features_comp, textsys.reg);
	DARRAY_APPEND (f, feature);
}
