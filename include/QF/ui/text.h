/*
	text.h

	Text management

	Copyright (C) 2022 Bill Currie <bill@taniwha.org>

	Author: Bill Currie <bill@taniwha.org>
	Date: 2022/9/4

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

#ifndef __QF_ui_text_h
#define __QF_ui_text_h

#include <hb.h>
#include <hb-ft.h>

#include "QF/darray.h"

#include "QF/ecs.h"

typedef struct glyphobj_s glyphobj_t;

// These can be converted to hb_direction_t simply by oring with 4
typedef enum {
	text_right_down,	// left to right, then down horizontal text
	text_left_down,		// right to left, then down horizontal text
	text_down_right,	// top to bottom, then right vertical text
	text_up_right,		// bottom to top, then right vertical text
	text_right_up,		// left to right, then up horizontal text
	text_left_up,		// right to left, then up horizontal text
	text_down_left,		// top to bottom, then left vertical text
	text_up_left,		// bottom to top, then left vertical text
} text_dir_e;

typedef struct script_component_s {
	hb_language_t language;
	hb_script_t script;
	text_dir_e  direction;
} script_component_t;

typedef struct glyphref_s {
	uint32_t    start;
	uint32_t    count;
} glyphref_t;

typedef struct glyphset_s {
	glyphobj_t *glyphs;
	uint32_t   *clusters;
	uint32_t   *pens;
	uint32_t    count;
} glyphset_t;

enum {
	// all the glyphs in a passage. Always on only the root view of the passage.
	text_passage_glyphs,
	// glyphs for a single text object
	text_glyphs,
	// tint color for glyphs
	text_color,
	// 26.6 point size of text
	text_ptsize,
	// text_script, text_font and text_features on the passage root object set
	// the defaults for all text objects in the passage. The settings can be
	// overridden at the paragraph level or individual text object level by
	// adding the appropriate component to that text object.
	// script settings for the text object
	text_script,
	// fontset id for the text object
	text_fontset,
	// harfbuzz font features for the text object
	text_features,

	text_comp_count
};

extern const component_t text_components[text_comp_count];

typedef struct featureset_s DARRAY_TYPE (hb_feature_t) featureset_t;

extern hb_feature_t LigatureOff;
extern hb_feature_t LigatureOn;
extern hb_feature_t KerningOff;
extern hb_feature_t KerningOn;
extern hb_feature_t CligOff;
extern hb_feature_t CligOn;

typedef struct fontset_s fontset_t;
typedef struct passage_s passage_t;
typedef struct text_shaper_s text_shaper_t;
typedef struct view_s view_t;
typedef struct view_pos_s view_pos_t;

typedef struct text_system_s {
	ecs_registry_t *reg;
	uint32_t    view_base;
	uint32_t    text_base;
} text_system_t;

view_t Text_PassageView (text_system_t textsys, view_t parent,
						 fontset_t *fontset, int16_t ptsize,
						 passage_t *passage,
						 text_shaper_t *shaper);
view_t Text_StringView (text_system_t textsys, view_t parent,
						fontset_t *fontset, int16_t ptsize,
						const char *str, uint32_t len,
						script_component_t *sc, featureset_t *fs,
						text_shaper_t *shaper);
view_t Text_String32View (text_system_t textsys, view_t parent,
						  fontset_t *fontset, int16_t ptsize,
						  const uint32_t *str, uint32_t len,
						  script_component_t *sc, featureset_t *fs,
						  text_shaper_t *shaper);
view_pos_t Text_Size (fontset_t *fontset, int16_t ptsize,
					  const char *str, uint32_t len,
					  script_component_t *sc, featureset_t *fs,
					  text_shaper_t *shaper);
void Text_SetScript (text_system_t textsys, uint32_t textid,
					 const char *lang, hb_script_t script, text_dir_e dir);
void Text_SetFont (text_system_t textsys, uint32_t textid, fontset_t *fontset);
void Text_SetPtSize (text_system_t textsys, uint32_t textid, int16_t ptsize);
void Text_SetFeatures (text_system_t textsys, uint32_t textid,
					   featureset_t *features);
void Text_AddFeature (text_system_t textsys, uint32_t textid,
					  hb_feature_t feature);

#endif//__QF_ui_text_h
