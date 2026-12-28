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
#include "QF/msg.h"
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

typedef struct shapenode_s {
	struct shapenode_s *next;
	shaping_t   shaping;
	uint32_t    offset;
	uint32_t    count;
} shapenode_t;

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

typedef struct shapectrl_s {
	shaping_t   shaping;
	fontset_t  *fontset;
} shapectrl_t;

typedef struct shapectx_s {
	const void *str;
	psg_text_t *text_obj;
	uint32_t   *text_ent;
	uint32_t    num_text;
	uint32_t    c_glyphs;
	bool        is_32;
	bool        is_vertical;
	shapenode_t *shape_nodes;
	text_shaper_t *shaper;
	ecs_system_t viewsys;
	glyphset_t  glyphset;
	int         mins[2];
	int         maxs[2];
	int         mono_advance;
} shapectx_t;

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
			   unsigned glyphCount, uint32_t cluster_base,
			   const hb_glyph_info_t *glyphInfo,
			   const hb_glyph_position_t *glyphPos, view_pos_t pen,
			   int mono_advance)
{
	qfZoneScoped (true);
	auto metrics = &shaping->font->face->size->metrics;
	auto start = pen;

	// Seed vertical bounds from the font's line metrics (already 26.6!)
	// Note: in FreeType, descender is negative, ascender is positive.
	if (glyphCount > 0) {
		node->mins[1] = metrics->descender;
		node->maxs[1] = metrics->ascender;
	}
	for (unsigned k = 0; k < glyphCount; k++) {
		uint32_t    glyphid = glyphInfo[k].codepoint;
		uint32_t    cluster = glyphInfo[k].cluster + cluster_base;

		int         xp = glyphPos[k].x_offset;
		int         yp = glyphPos[k].y_offset;
		int         xa = glyphPos[k].x_advance;
		int         ya = glyphPos[k].y_advance;

		if (mono_advance && xa) {
			int cells = max (1, (xa + mono_advance / 2) / mono_advance);
			int advance = cells * mono_advance;
			xp += (advance - xa) / 2;
			xa = advance;
		}

		node->mins[0] = min (node->mins[0], min (pen.x, pen.x + xa));
		node->maxs[0] = max (node->maxs[0], max (pen.x, pen.x + xa));

		if (ya) {
			node->mins[1] = min (node->mins[1], min (pen.y, pen.y + ya));
			node->maxs[1] = max (node->maxs[1], max (pen.y, pen.y + ya));
		}

		view_pos_t  gp = { pen.x + xp, pen.y - yp };
		node->glyphs[k] = (glyphobj_t) {
			.key = glyphcache_make_key (glyphid, shaping, VP_exp (gp), 0),
			.x = gp.x,
			.y = gp.y,
		};
		node->pens[k] = pen;
		node->clusters[k] = cluster;
		pen.x += xa;
		pen.y += ya;
	}
	node->advance = VP_sub (pen, start);
	return pen;
}

static glyphnode_t *
configure_textview (view_t textview, glyphset_t *glyphset, glyphnode_t *node,
					uint32_t *glyphref_base, uint32_t c_glyphs,
					bool vertical)
{
	qfZoneScoped (true);
	auto glyphs = glyphset->glyphs;
	auto clusters = glyphset->clusters;
	auto pens = glyphset->pens;
	glyphref_t  glyph_ref = { .start = *glyphref_base };
	int         mins[2] = { VEC2_EXP (node->mins) };
	int         maxs[2] = { VEC2_EXP (node->maxs) };
	view_pos_t  advance = {};
	while (node) {
		for (uint32_t k = 0; k < node->count; k++) {
			glyphobj_t *go = node->glyphs + k;
			glyphs[*glyphref_base + k] = (glyphobj_t) {
				.key = go->key,
				.cacheind = go->cacheind,
				.x = vertical ? go->x + node->mins[0] : go->x,
				.y = vertical ? go->y : go->y + node->maxs[1],
			};
			clusters[*glyphref_base + k] = node->clusters[k];
			pens[*glyphref_base + k] = vertical ? node->pens[k].y
											   : node->pens[k].x;
		}
		for (int i = 0; i < 2; i++) {
			mins[i] = min (mins[i], node->mins[i]);
			maxs[i] = max (maxs[i], node->maxs[i]);
		}
		*glyphref_base += node->count;
		advance = VP_add (advance, node->advance);

		uint32_t ent = node->ent;
		node = node->next;
		if (node && node->ent != ent) {
			break;
		}
	}
	glyph_ref.count = *glyphref_base - glyph_ref.start;
	view_pos_t size = {
		.x = (maxs[0] - mins[0]),
		.y = (maxs[1] - mins[1]),
	};
	Ent_SetComponent (textview.id, c_glyphs, textview.reg, &glyph_ref);
	View_SetPos (textview, vertical ? mins[0] : 0,
						   vertical ? 0 : -mins[1]);
	View_SetLen (textview, vertical ? size.x : advance.x,
						   vertical ? advance.y : size.y);
	View_Control (textview)->free_x = 1;
	View_Control (textview)->free_y = 1;
	return node;
}

static bool
set_shaping (shapectrl_t *shaping, uint32_t ent, text_system_t textsys,
			 shapectrl_t *def_shaping)
{
	qfZoneScoped (true);
	auto reg = textsys.reg;
	uint32_t c_ptsize = textsys.text_base + text_ptsize;
	uint32_t c_script = textsys.text_base + text_script;
	uint32_t c_features = textsys.text_base + text_features;
	uint32_t c_fontset = textsys.text_base + text_fontset;
	bool changed = false;

	if (Ent_HasComponent (ent, c_ptsize, reg)) {
		auto ptsize = *(int16_t *) Ent_GetComponent (ent, c_ptsize, reg);
		changed |= shaping->shaping.ptsize != ptsize;
		shaping->shaping.ptsize = ptsize;
	} else if (def_shaping) {
		auto ptsize = def_shaping->shaping.ptsize;;
		changed |= shaping->shaping.ptsize != ptsize;
		shaping->shaping.ptsize = ptsize;
	}
	if (Ent_HasComponent (ent, c_script, reg)) {
		auto script = Ent_GetComponent (ent, c_script, reg);
		changed |= shaping->shaping.script != script;
		shaping->shaping.script = script;
	} else if (def_shaping) {
		auto script = def_shaping->shaping.script;
		changed |= shaping->shaping.script != script;
		shaping->shaping.script = script;
	}
	if (Ent_HasComponent (ent, c_features, reg)) {
		auto features = Ent_GetComponent(ent, c_features, reg);
		changed |= shaping->shaping.features != features;
		shaping->shaping.features = features;
	} else if (def_shaping) {
		auto features = def_shaping->shaping.features;
		changed |= shaping->shaping.features != features;
		shaping->shaping.features = features;
	}
	if (Ent_HasComponent (ent, c_fontset, reg)) {
		auto fontset = *(fontset_t **) Ent_GetComponent(ent, c_fontset, reg);
		changed |= shaping->fontset != fontset;
		if (shaping->fontset != fontset) {
			shaping->shaping.font = fontset->fonts[0];
		}
		shaping->fontset = fontset;
	} else if (def_shaping) {
		auto fontset = def_shaping->fontset;
		changed |= shaping->fontset != fontset;
		if (shaping->fontset != fontset) {
			shaping->shaping.font = fontset->fonts[0];
		}
		shaping->fontset = fontset;
	}
	return changed;
}

static bool pick_font (shapectrl_t *ctrl, uint32_t codepoint)
{
	auto fontset = ctrl->fontset;
	auto picked = fontset->fonts[0];
	for (uint32_t i = 0; i < fontset->num_fonts; i++) {
		auto font = fontset->fonts[i];
		if (FT_Get_Char_Index (font->face, codepoint)) {
			picked = font;
			break;
		}
	}
	bool changed = ctrl->shaping.font != picked;
	ctrl->shaping.font = picked;
	return changed;
}

static view_pos_t
shape_text (shapectx_t *ctx)
{
	auto shaper = ctx->shaper;
	glyphnode_t *glyph_nodes = nullptr;
	glyphnode_t **head = &glyph_nodes;

	uint32_t glyph_count = 0;
	uint32_t ind = 0;
	view_pos_t pen = {};
	for (auto sn = ctx->shape_nodes; sn; sn = sn->next) {
		shaped_glyphs_t shaped_glyphs;
		if (ctx->is_32) {
			auto str = (const uint32_t *) ctx->str + sn->offset;
			uint32_t len = sn->count;
			shaped_glyphs = Shaper_ShapeText32 (shaper, &sn->shaping, str, len);
		} else {
			auto str = (const char *) ctx->str + sn->offset;
			uint32_t len = sn->count;
			shaped_glyphs = Shaper_ShapeText (shaper, &sn->shaping, str, len);
		}
		auto glyphInfo = shaped_glyphs.glyphInfo;
		auto glyphPos = shaped_glyphs.glyphPos;

		uint32_t gind = 0;
		for (; ind < ctx->num_text; ind++) {
			auto to = &ctx->text_obj[ind];
			uint32_t end_cluster = to->text + to->size;
			uint32_t start_gind = gind;
			while (gind < shaped_glyphs.count
				   && glyphInfo[gind].cluster + sn->offset < end_cluster) {
				gind++;
			}
			uint32_t c = gind - start_gind;

			*head = alloca (sizeof (glyphnode_t));
			**head = (glyphnode_t) {
				.ent = ctx->text_ent[ind],
				.count = c,
				.glyphs = alloca (sizeof (glyphobj_t[c])),
				.pens = alloca (sizeof (view_pos_t[c])),
				.clusters = alloca (sizeof (uint32_t[c])),
				.mins = { 0, 0 },
				.maxs = { INT32_MIN, INT32_MIN },
			};
			glyph_count += c;
			pen = layout_glyphs (*head, &sn->shaping, c, sn->offset,
								 glyphInfo + start_gind,
								 glyphPos + start_gind, pen,
								 ctx->mono_advance);
			for (int i = 0; i < 2; i++) {
				ctx->mins[i] = min (ctx->mins[i], (*head)->mins[i]);
				ctx->maxs[i] = max (ctx->maxs[i], (*head)->maxs[i]);
			}
			head = &(*head)->next;

			if (to->text + to->size <= sn->offset + sn->count) {
				pen = (view_pos_t) {};
			}
			if (gind == shaped_glyphs.count) {
				break;
			}
		}
	}
	if (ctx->text_ent[0] == nullent) {
		return pen;
	}

	glyphobj_t *glyphs = malloc (sizeof (glyphobj_t[glyph_count])
								+sizeof (uint32_t[glyph_count])
								+sizeof (uint32_t[glyph_count]));
	uint32_t   *clusters = (uint32_t *) &glyphs[glyph_count];
	uint32_t   *pens = &clusters[glyph_count];
	ctx->glyphset = (glyphset_t) {
		.glyphs = glyphs,
		.clusters = clusters,
		.pens = pens,
		.count = glyph_count,
	};

	auto gn = glyph_nodes;
	uint32_t glyphref_base = 0;
	for (uint32_t i = 0; i < ctx->num_text; i++) {
		auto view = View_FromEntity (ctx->viewsys, ctx->text_ent[i]);
		gn = configure_textview (view, &ctx->glyphset, gn, &glyphref_base,
								 ctx->c_glyphs, ctx->is_vertical);
	}
	return pen;
}

static int
get_mono_advance (shapectrl_t *shaping)
{
	auto primary = shaping->fontset->fonts[0]->face;
	int  ptsize = shaping->shaping.ptsize;
	if (FT_IS_FIXED_WIDTH (primary)) {
		int64_t max_advance = primary->max_advance_width;
		int em_units = primary->units_per_EM;
		return (max_advance * ptsize + em_units / 2) / em_units;
	}
	return 0;
}

static view_pos_t
shape_text_utf8 (shapectx_t *ctx, uint32_t len, shapectrl_t *shaping)
{
	ctx->mono_advance = get_mono_advance (shaping);
	sizebuf_t utf8_sz = {
		.data = (byte *) ctx->str,
		.cursize = len,
	};
	qmsg_t utf8_msg = {
		.message = &utf8_sz,
	};

	shapenode_t **head = &ctx->shape_nodes;
	uint32_t start = 0;
	while (utf8_msg.readcount < len) {
		uint32_t i = utf8_msg.readcount;
		uint32_t codepoint = MSG_ReadUTF8 (&utf8_msg);
		if (utf8_msg.badread) {
			codepoint = 0xfffd;
			utf8_msg.readcount++;
			utf8_msg.badread = false;
		}
		auto prev_font = shaping->shaping.font;
		if (pick_font (shaping, codepoint) && i) {
			*head = alloca (sizeof (shapenode_t));
			**head = (shapenode_t) {
				.shaping = shaping->shaping,
				.offset = start,
				.count = i - start,
			};
			(*head)->shaping.font = prev_font;
			head = &(*head)->next;
			start = i;
		}
	}
	if (len > start) {
		*head = alloca (sizeof (shapenode_t));
		**head = (shapenode_t) {
			.shaping = shaping->shaping,
			.offset = start,
			.count = len - start,
		};
	}
	return shape_text (ctx);
}

static view_pos_t
shape_text_utf32 (shapectx_t *ctx, uint32_t len, shapectrl_t *shaping)
{
	ctx->mono_advance = get_mono_advance (shaping);
	shapenode_t **head = &ctx->shape_nodes;
	const uint32_t *str = ctx->str;
	uint32_t start = 0;
	for (uint32_t i = 0; i < len; i++) {
		uint32_t codepoint = str[i];
		auto prev_font = shaping->shaping.font;
		if (pick_font (shaping, codepoint) && i) {
			*head = alloca (sizeof (shapenode_t));
			**head = (shapenode_t) {
				.shaping = shaping->shaping,
				.offset = start,
				.count = i - start,
			};
			(*head)->shaping.font = prev_font;
			head = &(*head)->next;
			start = i;
		}
	}
	if (len > start) {
		*head = alloca (sizeof (shapenode_t));
		**head = (shapenode_t) {
			.shaping = shaping->shaping,
			.offset = start,
			.count = len - start,
		};
	}
	return shape_text (ctx);
}

static script_component_t
setup_script (script_component_t *sc)
{
	script_component_t script = {
		.script = sc ? sc->script : HB_SCRIPT_LATIN,
		.direction = sc ? sc->direction : text_right_down,
		.language = sc ? sc->language : hb_language_from_string ("en", 2),
	};
	return script;
}

static shapectrl_t
setup_shaping (script_component_t *script, featureset_t *fs,
			   featureset_t *text_features,
			   fontset_t *fontset, uint16_t ptsize)
{
	shapectrl_t shaping = {
		.shaping = {
			.script = script,
			.ptsize = ptsize,
			.features = fs ? fs : text_features,
			.font = fontset->fonts[0],
		},
		.fontset = fontset,
	};
	return shaping;
}

static shapectx_t
setup_shapectx (const void *str, psg_text_t *text_obj, uint32_t *text_ent,
				uint32_t num_text, bool is_32, bool is_vertical,
				text_shaper_t *shaper, text_system_t textsys)
{
	shapectx_t ctx = {
		.str = str,
		.text_obj = text_obj,
		.text_ent = text_ent,
		.num_text = num_text,
		.c_glyphs = textsys.text_base + text_glyphs,
		.is_32 = is_32,
		.is_vertical = is_vertical,
		.shaper = shaper,
		.viewsys = { textsys.reg, textsys.view_base },
	};
	return ctx;
}

view_t
Text_PassageView (text_system_t textsys, view_t parent, fontset_t *fontset,
				  int16_t ptsize, passage_t *passage, text_shaper_t *shaper)
{
	qfZoneScoped (true);
	auto reg = textsys.reg;
	uint32_t c_glyphs = textsys.text_base + text_glyphs;
	uint32_t c_passage_glyphs = textsys.text_base + text_passage_glyphs;
	uint32_t psg_ent = passage->hierarchy;
	hierarchy_t *h = Ent_GetComponent (psg_ent, ecs_hierarchy, reg);
	psg_text_t *text_objects = h->components[passage_type_text_obj];

	auto psg_script = setup_script (nullptr);
	featureset_t psg_features = DARRAY_STATIC_INIT (0);
	auto psg_shaping = setup_shaping (&psg_script, nullptr, &psg_features,
									  fontset, ptsize);
	bool psg_vertical = !!(psg_script.direction & 2);

	// passages have only the root, paragraphs, and text objects in their
	// hierarchies, and the tree is stored breadth-first, so the first
	// paragraph's child is the beginning of all flowable text objects and
	// entites
	auto text_obj = text_objects + h->childIndex[1];
	auto text_ent = h->ent + h->childIndex[1];
	auto num_text = h->num_objects - h->childIndex[1];
	auto ctx = setup_shapectx (passage->text, text_obj, text_ent, num_text,
							   false, psg_vertical, shaper, textsys);

	set_shaping (&psg_shaping, psg_ent, textsys, nullptr);
	ctx.mono_advance = get_mono_advance (&psg_shaping);

	auto viewsys = ctx.viewsys;
	// Attach a view hierarchy to the root passage entity, taking care to
	// not lose track of the passage hierarchy due to realloc hazards
	if (Ent_HasComponent (h->ent[0], viewsys.base + view_href, viewsys.reg)) {
		Ent_RemoveComponent (h->ent[0], viewsys.base + view_href, viewsys.reg);
	}
	h = Ent_GetComponent (psg_ent, ecs_hierarchy, reg);
	auto passage_view = View_AddToEntity (h->ent[0], viewsys, parent, false);
	View_SetOnResize (passage_view, text_flow_funcs[psg_script.direction]);
	h = Ent_GetComponent (psg_ent, ecs_hierarchy, reg);


	shapenode_t **head = &ctx.shape_nodes;


	for (uint32_t i = 0; i < h->childCount[0]; i++) {
		uint32_t    paragraph = h->childIndex[0] + i;
		uint32_t    para_ent = h->ent[paragraph];

		shapectrl_t para_shaping = psg_shaping;
		set_shaping (&para_shaping, para_ent, textsys, nullptr);
		ctx.mono_advance = get_mono_advance (&para_shaping);
		text_dir_e  para_direction = para_shaping.shaping.script->direction;
		bool        para_vertical = !!(para_direction & 2);

		view_t      paraview = View_AddToEntity (para_ent, viewsys,
												 passage_view, false);
		View_Control (paraview)->free_x = 1;
		View_Control (paraview)->free_y = 1;

		View_SetOnResize (paraview, para_flow_funcs[para_direction]);
		View_SetResize (paraview, !para_vertical, para_vertical);
		View_SetGravity (paraview, grav_northwest);
		View_Control (paraview)->flow_size = 1;
		View_Control (paraview)->flow_parent = 1;

		shapectrl_t txt_shaping = para_shaping;
		psg_text_t  txt_span = {
			.text = text_objects[h->childIndex[paragraph]].text,
		};
		for (uint32_t j = 0; j < h->childCount[paragraph]; j++) {
			uint32_t    textind = h->childIndex[paragraph] + j;
			uint32_t    text_ent = h->ent[textind];
			view_t      textview = View_AddToEntity (text_ent, viewsys,
													 paraview, false);
			View_SetGravity (textview, grav_flow);

			psg_text_t *textobj = &text_objects[textind];

			auto prev_shaping = txt_shaping;
			if (!set_shaping (&txt_shaping, text_ent, textsys, &para_shaping)
				|| !j) {
				txt_span.size += textobj->size;
				continue;
			}
			ctx.mono_advance = get_mono_advance (&prev_shaping);

			sizebuf_t utf8_sz = {
				.data = (byte *) ctx.str + txt_span.text,
				.cursize = txt_span.size,
			};
			qmsg_t utf8_msg = {
				.message = &utf8_sz,
			};
			uint32_t start = 0;
			while (utf8_msg.readcount < txt_span.size) {
				uint32_t i = utf8_msg.readcount;
				uint32_t codepoint = MSG_ReadUTF8 (&utf8_msg);
				if (utf8_msg.badread) {
					codepoint = 0xfffd;
					utf8_msg.readcount++;
					utf8_msg.badread = false;
				}
				auto prev_font = prev_shaping.shaping.font;
				if (pick_font (&prev_shaping, codepoint) && i) {
					*head = alloca (sizeof (shapenode_t));
					**head = (shapenode_t) {
						.shaping = prev_shaping.shaping,
						.offset = start + txt_span.text,
						.count = i - start,
					};
					(*head)->shaping.font = prev_font;
					head = &(*head)->next;
					start = i;
				}
			}
			if (txt_span.size > start) {
				*head = alloca (sizeof (shapenode_t));
				**head = (shapenode_t) {
					.shaping = prev_shaping.shaping,
					.offset = start + txt_span.text,
					.count = txt_span.size - start,
				};
				head = &(*head)->next;
			}

			txt_span = *textobj;
		}
		if (txt_span.size) {
			sizebuf_t utf8_sz = {
				.data = (byte *) ctx.str + txt_span.text,
				.cursize = txt_span.size,
			};
			qmsg_t utf8_msg = {
				.message = &utf8_sz,
			};
			uint32_t start = 0;
			while (utf8_msg.readcount < txt_span.size) {
				uint32_t i = utf8_msg.readcount;
				uint32_t codepoint = MSG_ReadUTF8 (&utf8_msg);
				if (utf8_msg.badread) {
					codepoint = 0xfffd;
					utf8_msg.readcount++;
					utf8_msg.badread = false;
				}
				auto prev_font = txt_shaping.shaping.font;
				if (pick_font (&txt_shaping, codepoint) && i) {
					*head = alloca (sizeof (shapenode_t));
					**head = (shapenode_t) {
						.shaping = txt_shaping.shaping,
						.offset = start + txt_span.text,
						.count = i - start,
					};
					(*head)->shaping.font = prev_font;
					head = &(*head)->next;
					start = i;
				}
			}
			if (txt_span.size > start) {
				*head = alloca (sizeof (shapenode_t));
				**head = (shapenode_t) {
					.shaping = txt_shaping.shaping,
					.offset = start + txt_span.text,
					.count = txt_span.size - start,
				};
				head = &(*head)->next;
			}
		}
	}

	shape_text (&ctx);

	glyphref_t  passage_ref = {};

	// paragraph flow
	for (uint32_t i = 0; i < h->childCount[0]; i++) {
		uint32_t    paragraph = h->childIndex[0] + i;
		uint32_t    para_ent = h->ent[paragraph];

		glyphref_t  pararef = { .start = passage_ref.count };

		pararef.count = passage_ref.count - pararef.start;
		Ent_SetComponent (para_ent, c_glyphs, reg, &pararef);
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
	Ent_SetComponent (passage_view.id, c_passage_glyphs, reg, &ctx.glyphset);
	return passage_view;
}

view_pos_t
Text_Size (fontset_t *fontset, int16_t ptsize, const char *str, uint32_t len,
		   script_component_t *sc, featureset_t *fs,
		   text_shaper_t *shaper)
{
	qfZoneScoped (true);
	auto script = setup_script (sc);
	bool string_vertical = !!(script.direction & 2);
	featureset_t text_features = DARRAY_STATIC_INIT (0);
	auto shaping = setup_shaping (&script, fs, &text_features, fontset, ptsize);

	psg_text_t  text_obj = { .size = len };
	uint32_t    text_ent = nullent;
	auto ctx = setup_shapectx (str, &text_obj, &text_ent, 1,
							   false, string_vertical, shaper,
							   (text_system_t) {});

	auto size = shape_text_utf8 (&ctx, len, &shaping);
	if (!size.x) {
		size.x = ctx.maxs[0] - ctx.mins[0];
	}
	if (!size.y) {
		size.y = ctx.maxs[1] - ctx.mins[1];
	}
	auto font = fontset->fonts[0];
	if (!string_vertical) {
		int ascender = font->face->size->metrics.ascender;
		int descender = font->face->size->metrics.descender;
		size.y = ascender - descender;
	}
	return size;
}

view_t
Text_StringView (text_system_t textsys, view_t parent,
				 fontset_t *fontset, int16_t ptsize,
				 const char *str, uint32_t len,
				 script_component_t *sc, featureset_t *fs,
				 text_shaper_t *shaper)
{
	qfZoneScoped (true);
	auto script = setup_script (sc);
	bool string_vertical = !!(script.direction & 2);
	featureset_t text_features = DARRAY_STATIC_INIT (0);
	auto shaping = setup_shaping (&script, fs, &text_features, fontset, ptsize);

	ecs_system_t viewsys = { textsys.reg, textsys.view_base };
	view_t      stringview = View_New (viewsys, parent);

	psg_text_t  text_obj = { .size = len };
	uint32_t    text_ent = stringview.id;
	auto ctx = setup_shapectx (str, &text_obj, &text_ent, 1,
							   false, string_vertical, shaper, textsys);

	shape_text_utf8 (&ctx, len, &shaping);

	uint32_t c_passage_glyphs = textsys.text_base + text_passage_glyphs;
	Ent_SetComponent (stringview.id, c_passage_glyphs, stringview.reg,
					  &ctx.glyphset);
	return stringview;
}

view_t
Text_String32View (text_system_t textsys, view_t parent,
				   fontset_t *fontset, int16_t ptsize,
				   const uint32_t *str, uint32_t len,
				   script_component_t *sc, featureset_t *fs,
				   text_shaper_t *shaper)
{
	qfZoneScoped (true);

	auto script = setup_script (sc);
	bool string_vertical = !!(script.direction & 2);
	featureset_t text_features = DARRAY_STATIC_INIT (0);
	auto shaping = setup_shaping (&script, fs, &text_features, fontset, ptsize);

	ecs_system_t viewsys = { textsys.reg, textsys.view_base };
	view_t      stringview = View_New (viewsys, parent);

	psg_text_t  text_obj = { .size = len };
	uint32_t    text_ent = stringview.id;
	auto ctx = setup_shapectx (str, &text_obj, &text_ent, 1,
							   true, string_vertical, shaper, textsys);

	shape_text_utf32 (&ctx, len, &shaping);

	uint32_t c_passage_glyphs = textsys.text_base + text_passage_glyphs;
	Ent_SetComponent (stringview.id, c_passage_glyphs, stringview.reg,
					  &ctx.glyphset);
	return stringview;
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
