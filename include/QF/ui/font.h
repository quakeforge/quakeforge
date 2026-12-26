/*
	font.h

	Font management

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

#ifndef __QF_ui_font_h
#define __QF_ui_font_h

#include <ft2build.h>
#include FT_FREETYPE_H

#include "QF/ui/vrect.h"
#include "QF/simd/types.h"

#include "r_scrap.h"//FIXME

typedef struct QFile_s QFile;
typedef struct wssched_s wssched_t;
typedef struct glyphcache_s glyphcache_t;
typedef struct glyphobj_s glyphobj_t;
typedef struct plitem_s plitem_t;

typedef struct fontent_s {
	uint32_t    id;
} fontent_t;

typedef struct font_s {
	void       *font_data;
	size_t      font_size;
	FT_Face     face;
	rscrap_t    scrap;
	byte       *scrap_bitmap;
	FT_Long     num_glyphs;
	scrapbox_t *glyph_rects;
	vec2i_t    *glyph_bearings;
	uint32_t    fontid;
} font_t;

typedef struct fontset_s {
	font_t    **fonts;
	uint32_t    num_fonts;
} fontset_t;

void Font_Init (void);
void Font_Free (font_t *font);
font_t *Font_Load (QFile *font_file, int index);

fontset_t *Fontset_Create (const char **font_names, uint32_t num_fonts);
fontset_t *Fontset_CreatePlist (plitem_t *fonts);
void Fontset_Free (fontset_t *set);

typedef struct fontspec_s {
	char       *path; // free the string. null if no font found
	int         index;
} fontspec_t;

fontspec_t Font_SystemFont (const char *font_pattern);

void Font_LoadGlyphs (glyphcache_t *cache, glyphobj_t *objs, int count,
					  wssched_t *sched);


#endif//__QF_ui_font_h
