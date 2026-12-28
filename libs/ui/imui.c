/*
	imui.c

	Immediate mode user inferface

	Copyright (C) 2023 Bill Currie <bill@taniwha.org>

	Author: Bill Currie <bill@taniwha.org>
	Date: 2023/07/01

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
#include <stdlib.h>
#include <string.h>

#include "QF/cvar.h"
#include "QF/darray.h"
#include "QF/dstring.h"
#include "QF/ecs.h"
#include "QF/hash.h"
#include "QF/heapsort.h"
#include "QF/keys.h"
#include "QF/mathlib.h"
#include "QF/msg.h"
#include "QF/progs.h"
#include "QF/quakeio.h"
#include "QF/sys.h"
#include "QF/va.h"

#include "QF/input.h"
#include "QF/input/event.h"

#include "QF/ui/canvas.h"
#include "QF/ui/font.h"
#include "QF/ui/glyphcache.h"
#include "QF/ui/imui.h"
#include "QF/ui/shaper.h"
#include "QF/ui/text.h"

#define IMUI_context ctx

#define c_pixels_x (ctx->csys->imui_base + imui_pixels_x)
#define c_pixels_y (ctx->csys->imui_base + imui_pixels_y)
#define c_weight_x (ctx->csys->imui_base + imui_weight_x)
#define c_weight_y (ctx->csys->imui_base + imui_weight_y)
#define c_fraction_x (ctx->csys->imui_base + imui_fraction_x)
#define c_fraction_y (ctx->csys->imui_base + imui_fraction_y)
#define c_reference (ctx->csys->imui_base + imui_reference)
#define t_passage_glyphs (ctx->csys->text_base + text_passage_glyphs)
#define c_passage_glyphs (ctx->csys->base + canvas_passage_glyphs)
#define c_glyphs (ctx->csys->base + canvas_glyphs)
#define t_glyphs (ctx->csys->text_base + text_glyphs)
#define c_color (ctx->tsys.text_base + text_color)
#define c_fill  (ctx->csys->base + canvas_fill)
#define c_updateonce  (ctx->csys->base + canvas_updateonce)
#define c_outline  (ctx->csys->base + canvas_outline)

#define imui_draw_group ((1 << 30) - 1)
#define imui_draw_order(x) ((x) << 16)
#define imui_ontop imui_draw_order((1 << 15) - 1)
#define imui_onbottom imui_draw_order(-(1 << 15) + 1)

typedef struct imui_state_map_s {
	struct imui_state_map_s *next;
	struct imui_state_map_s **prev;
	imui_state_t state;
} imui_state_map_t;

typedef struct imui_ctx_s {
	canvas_system_t *csys;
	uint32_t    canvas;
	ecs_system_t vsys;
	text_system_t tsys;

	text_shaper_t *shaper;

	hashctx_t  *hashctx;
	hashtab_t  *tab;
	PR_RESMAP (imui_state_map_t) state_map;
	imui_state_map_t *state_wrappers;
	int16_t     ptsize;

	int64_t     frame_start;
	int64_t     frame_draw;
	int64_t     frame_end;
	uint32_t    frame_count;

	view_t      root_view;
	view_t      current_parent;
	struct DARRAY_TYPE(view_t) parent_stack;
	struct DARRAY_TYPE(imui_state_t *) state_stack;
	struct DARRAY_TYPE(imui_state_t *) windows;
	struct DARRAY_TYPE(imui_state_t *) links;
	struct DARRAY_TYPE(imui_state_t *) scrollboxes;
	struct DARRAY_TYPE(imui_state_map_t *) state_map_ptrs;
	struct DARRAY_TYPE(imui_window_t *) registered_windows;
	struct DARRAY_TYPE(imui_window_t *) modal_stack;
	struct DARRAY_TYPE(fontset_t *) fontsets;
	int32_t     draw_order;
	imui_window_t *current_menu;
	imui_state_t *current_state;

	ecs_idpool_t window_ids;
	ecs_idpool_t state_ids;

	dstring_t  *dstr;

	uint32_t    hot;
	uint32_t    active;
	uint32_t    focused;
	uint32_t    scroll;
	view_pos_t  hot_position;
	view_pos_t  active_position;
	view_pos_t  mouse_active;
	view_pos_t  mouse_scroll;
	uint32_t    mouse_pressed;
	uint32_t    mouse_released;
	uint32_t    mouse_buttons;
	view_pos_t  mouse_position;
	uint32_t    shift;
	imui_key_t  key;
	dstring_t  *key_utf8;
	dstring_t  *key_preedit;
	struct DARRAY_TYPE(IE_attr_t) key_attr;
	imui_window_t preedit_window;
	uint32_t    preedit_cursor;

	uint32_t    drag_id;

	imui_style_t style;
	struct DARRAY_TYPE(imui_style_t) style_stack;
	uint32_t    fg_palette[64];
	uint32_t    bg_palette[64];
} imui_ctx_t;

static uint32_t imui_dump_tree;
static cvar_t imui_dump_tree_cvar = {
	.name = "imui_dump_tree",
	.description =
		"Control dumping imui hierary tree",
	.default_value = "0",
	.value = { .type = &cexpr_uint, .value = &imui_dump_tree },
};

static void
imui_reference_destroy (void *_ref, ecs_registry_t *reg, uint32_t ent,
						const component_t *component)
{
	qfZoneScoped (true);
	imui_reference_t *ref = _ref;
	if (ref->ctx) {
		ECS_DelEntity (ref->ctx->csys->reg, ref->ref_id);
	}
}

const component_t imui_components[imui_comp_count] = {
	[imui_pixels_x] = {
		.size = sizeof (int),
		.name = "pixels x",
	},
	[imui_pixels_y] = {
		.size = sizeof (int),
		.name = "pixels y",
	},
	[imui_weight_x] = {
		.size = sizeof (int),
		.name = "weight x",
	},
	[imui_weight_y] = {
		.size = sizeof (int),
		.name = "weight y",
	},
	[imui_fraction_x] = {
		.size = sizeof (imui_frac_t),
		.name = "fraction x",
	},
	[imui_fraction_y] = {
		.size = sizeof (imui_frac_t),
		.name = "fraction y",
	},
	[imui_reference] = {
		.size = sizeof (imui_reference_t),
		.name = "reference",
		.destroy = imui_reference_destroy,
	},
};

static int32_t
imui_next_window (imui_ctx_t *ctx)
{
	qfZoneScoped (true);
	ctx->draw_order &= ~(imui_draw_order (1) - 1);
	ctx->draw_order += imui_draw_order (1);
	return ctx->draw_order;
}

static imui_state_t *
imui_state_new (imui_ctx_t *ctx, uint32_t entity)
{
	qfZoneScoped (true);
	auto state = PR_RESNEW (ctx->state_map);
	uint32_t sid = ECS_NewId (&ctx->state_ids);
	*state = (imui_state_map_t) {
		.next = ctx->state_wrappers,
		.prev = &ctx->state_wrappers,
		.state = {
			.self = sid,
			.old_entity = nullent,
			.entity = entity,
		},
	};
	if (ctx->state_map_ptrs.size != ctx->state_ids.max_ids) {
		size_t old_size = ctx->state_map_ptrs.size;
		size_t delta = ctx->state_ids.max_ids - old_size;
		DARRAY_RESIZE (&ctx->state_map_ptrs, ctx->state_ids.max_ids);
		memset (ctx->state_map_ptrs.a + old_size, 0,
				delta * sizeof (imui_state_map_t *));
	}
	ctx->state_map_ptrs.a[Ent_Index (sid)] = state;

	if (ctx->state_wrappers) {
		ctx->state_wrappers->prev = &state->next;
	}
	ctx->state_wrappers = state;

	state->state.frame_count = ctx->frame_count;
	return &state->state;
}

static void
imui_state_free (imui_ctx_t *ctx, imui_state_map_t *state)
{
	qfZoneScoped (true);
	ECS_DelId (&ctx->state_ids, state->state.self);
	if (state->next) {
		state->next->prev = state->prev;
	}
	*state->prev = state->next;
	PR_RESFREE (ctx->state_map, state);
}

imui_state_t *
IMUI_CurrentState (imui_ctx_t *ctx)
{
	qfZoneScoped (true);
	return ctx->current_state;
}

imui_state_t *
IMUI_FindState (imui_ctx_t *ctx, const char *label)
{
	qfZoneScoped (true);
	int         key_offset = 0;
	const char *key = strstr (label, "##");
	if (key) {
		// key is '###': hash only past this
		if (key[2] == '#') {
			key_offset = (key += 3) - label;
		}
	}
	return Hash_Find (ctx->tab, label + key_offset);
}

dstring_t *
IMUI_GetKeyString (imui_ctx_t *ctx)
{
	qfZoneScoped (true);
	return ctx->key_utf8;
}

static imui_state_t *
imui_get_state (imui_ctx_t *ctx, const char *label, uint32_t entity)
{
	qfZoneScoped (true);
	int         key_offset = 0;
	uint32_t    label_len = ~0u;
	const char *key = strstr (label, "##");
	if (key) {
		label_len = key - label;
		// key is '###': hash only past this
		if (key[2] == '#') {
			key_offset = (key += 3) - label;
		}
	}
	auto state = IMUI_FindState (ctx, label);
	if (state) {
		state->old_entity = state->entity;
		state->entity = entity;
		state->frame_count = ctx->frame_count;
		ctx->current_state = state;
		Ent_SetComponent (entity, ecs_name, ctx->csys->reg, &state->label);
		return state;
	}
	state = imui_state_new (ctx, entity);
	state->label = strdup (label);
	state->label_len = label_len == ~0u ? strlen (label) : label_len;
	state->key_offset = key_offset;
	state->scroll_scale = (view_pos_t) { 1, 1 };
	Hash_Add (ctx->tab, state);
	ctx->current_state = state;
	Ent_SetComponent (entity, ecs_name, ctx->csys->reg, &state->label);
	return state;
}

static const char *
imui_state_getkey (const void *obj, void *data)
{
	qfZoneScoped (true);
	auto state = (const imui_state_t *) obj;
	return state->label + state->key_offset;
}

imui_ctx_t *
IMUI_NewContext (canvas_system_t *csys, fontset_t *font, float fontsize)
{
	qfZoneScoped (true);
	if (!(imui_dump_tree_cvar.flags & CVAR_REGISTERED)) {
		Cvar_Register (&imui_dump_tree_cvar, nullptr, nullptr);
	}
	imui_ctx_t *ctx = malloc (sizeof (imui_ctx_t));
	uint32_t canvas = Canvas_New (csys);
	*ctx = (imui_ctx_t) {
		.csys = csys,
		.canvas = canvas,
		.vsys = { csys->reg, csys->view_base },
		.tsys = { csys->reg, csys->view_base, csys->text_base },
		.shaper = Shaper_New (),
		.root_view = Canvas_GetRootView (csys, canvas),
		.parent_stack = DARRAY_STATIC_INIT (8),
		.state_stack = DARRAY_STATIC_INIT (8),
		.windows = DARRAY_STATIC_INIT (8),
		.links = DARRAY_STATIC_INIT (8),
		.scrollboxes = DARRAY_STATIC_INIT (8),
		.state_map_ptrs = DARRAY_STATIC_INIT (8),
		.registered_windows = DARRAY_STATIC_INIT (8),
		.modal_stack = DARRAY_STATIC_INIT (8),
		.fontsets = DARRAY_STATIC_INIT (8),
		.dstr = dstring_newstr (),
		.hot = nullent,
		.active = nullent,
		.focused = nullent,
		.scroll = nullent,
		.mouse_position = {-1, -1},
		.key_utf8 = dstring_newstr (),
		.key_preedit = dstring_new (),	// so size starts at 0
		.key_attr = DARRAY_STATIC_INIT (8),
		.preedit_window = {
			.name = "###imui-preedit",
			.xpos = 20,
			.ypos = 20,
			.is_open = true,
			.auto_fit = true,
		},
		.drag_id = nullent,
		.style_stack = DARRAY_STATIC_INIT (8),
		.style = {
			.background = {
				.normal = 0x04,
				.hot = 0x04,
				.active = 0x04,
			},
			.foreground = {
				.normal = 0x08,
				.hot = 0x0f,
				.active = 0x0c,
			},
			.text = {
				.normal = 0xfe,
				.hot = 0x5f,
				.active = 0x6f,
			},
		},
	};
	for (int i = 0; i < 64; i++) {
		uint32_t c = i < 32 ? i : 192 + i;
		ctx->fg_palette[i] = c;
		ctx->bg_palette[i] = (c & ~15) | (~c & 15);
	}
	// "allocate" window and state id 0 so 0 can be treated as invalid
	ECS_NewId (&ctx->window_ids);
	ECS_NewId (&ctx->state_ids);

	*Canvas_DrawGroup (ctx->csys, ctx->canvas) = imui_draw_group;
	ctx->tab = Hash_NewTable (511, imui_state_getkey, 0, ctx, &ctx->hashctx);
	ctx->current_parent = ctx->root_view;

	DARRAY_APPEND (&ctx->fontsets, font);
	ctx->ptsize = fontsize * 64;
	auto cache = glyphcache_new (font->fonts, font->num_fonts);
	ctx->csys->glyphcache = cache;
	return ctx;
}

void
IMUI_AddFont (imui_ctx_t *ctx, fontset_t *font)
{
	for (uint32_t i = 0; i < ctx->fontsets.size; i++) {
		if (ctx->fontsets.a[i] == font) {
			Sys_Error ("fontset %p already added", font);
		}
	}
	DARRAY_APPEND (&ctx->fontsets, font);
	glyphcache_add_fonts (ctx->csys->glyphcache, font->fonts, font->num_fonts);
}

static void
clear_items (imui_ctx_t *ctx)
{
	qfZoneScoped (true);
	uint32_t    root_ent = ctx->root_view.id;

	// delete the root view (but not the root entity)
	Ent_RemoveComponent (root_ent, ctx->root_view.comp, ctx->root_view.reg);

	for (uint32_t i = 0; i < ctx->windows.size; i++) {
		auto window = View_FromEntity (ctx->vsys, ctx->windows.a[i]->entity);
		View_Delete (window);
	}
	if (ctx->parent_stack.size) {
		for (size_t i = 0; i < ctx->parent_stack.size; i++) {
			uint32_t parent = ctx->parent_stack.a[i].id;
			const char *name = nullptr;
			if (Ent_HasComponent (parent, ecs_name, ctx->csys->reg)) {
				name = *(char **) Ent_GetComponent (parent, ecs_name,
													ctx->csys->reg);
			}
			Sys_Printf ("%s\n", name);
		}
		Sys_Error ("parent_stack not empty %zd", ctx->parent_stack.size);
	}
	if (ctx->state_stack.size) {
		for (size_t i = 0; i < ctx->state_stack.size; i++) {
			auto state = ctx->state_stack.a[i];
			Sys_Printf ("%s\n", state ? state->label : "--null state--");
		}
		Sys_Error ("state_stack not empty %zd", ctx->state_stack.size);
	}
	if (ctx->style_stack.size) {
		Sys_Error ("style_stack not empty %zd", ctx->style_stack.size);
	}
	DARRAY_RESIZE (&ctx->parent_stack, 0);
	DARRAY_RESIZE (&ctx->state_stack, 0);
	DARRAY_RESIZE (&ctx->windows, 0);
	DARRAY_RESIZE (&ctx->links, 0);
	DARRAY_RESIZE (&ctx->scrollboxes, 0);
	DARRAY_RESIZE (&ctx->style_stack, 0);
	DARRAY_RESIZE (&ctx->modal_stack, 0);
}

void
IMUI_DestroyContext (imui_ctx_t *ctx)
{
	qfZoneScoped (true);
	if (!ctx) {
		return;
	}
	clear_items (ctx);
	for (auto s = ctx->state_wrappers; s; s = s->next) {
		free (s->state.label);
	}
	PR_RESDELMAP (ctx->state_map);

	DARRAY_CLEAR (&ctx->parent_stack);
	DARRAY_CLEAR (&ctx->state_stack);
	DARRAY_CLEAR (&ctx->windows);
	DARRAY_CLEAR (&ctx->links);
	DARRAY_CLEAR (&ctx->scrollboxes);
	DARRAY_CLEAR (&ctx->style_stack);
	DARRAY_CLEAR (&ctx->key_attr);
	DARRAY_CLEAR (&ctx->fontsets);
	dstring_delete (ctx->dstr);
	dstring_delete (ctx->key_utf8);
	dstring_delete (ctx->key_preedit);

	Hash_DelTable (ctx->tab);
	Hash_DelContext (ctx->hashctx);
	Shaper_Delete (ctx->shaper);

	auto reg = ctx->csys->reg;
	auto pool = &reg->comp_pools[c_reference];
	for (uint32_t i = 0; i < pool->count; i++) {
		auto ref = &((imui_reference_t *)pool->data)[i];
		if (ref->ctx == ctx) {
			ref->ctx = 0;
		}
	}
	free (ctx);
}

uint32_t
IMUI_RegisterWindow (imui_ctx_t *ctx, imui_window_t *window)
{
	qfZoneScoped (true);
	uint32_t    wid = ECS_NewId (&ctx->window_ids);

	if (ctx->registered_windows.size != ctx->window_ids.max_ids) {
		size_t old_size = ctx->registered_windows.size;
		size_t delta = ctx->window_ids.max_ids - old_size;
		DARRAY_RESIZE (&ctx->registered_windows, ctx->window_ids.max_ids);
		memset (ctx->registered_windows.a + old_size, 0,
				delta * sizeof (imui_window_t *));
	}
	ctx->registered_windows.a[Ent_Index (wid)] = window;
	window->self = wid;
	return wid;
}

void
IMUI_DeregisterWindow (imui_ctx_t *ctx, imui_window_t *window)
{
	qfZoneScoped (true);
	if (window->self && ECS_DelId (&ctx->window_ids, window->self)) {
		ctx->registered_windows.a[Ent_Index (window->self)] = nullptr;
	}
	window->self = 0;
}

imui_window_t *
IMUI_GetWindow (imui_ctx_t *ctx, uint32_t wid)
{
	qfZoneScoped (true);
	if (wid && ECS_IdValid (&ctx->window_ids, wid)) {
		return ctx->registered_windows.a[Ent_Index (wid)];
	}
	return nullptr;
}

imui_window_t *
IMUI_FindWindow (imui_ctx_t *ctx, const char *name)
{
	qfZoneScoped (true);
	//FIXME use a hash table
	for (size_t i = 1; i < ctx->registered_windows.size; i++) {
		auto window = ctx->registered_windows.a[i];
		if (strcmp (window->name, name) == 0) {
			return window;
		}
	}
	return nullptr;
}

const char *
IMUI_PanelId (imui_ctx_t *ctx, imui_window_t *panel)
{
	qfZoneScoped (true);
	return va ("###panel_%08x", panel->self);
}

void
IMUI_SetVisible (imui_ctx_t *ctx, bool visible)
{
	qfZoneScoped (true);
	if (!visible) {
		uint32_t    root_ent = ctx->root_view.id;
		clear_items (ctx);
		//the root_view entity needs to be valid at all times
		ctx->root_view = View_AddToEntity (root_ent, ctx->vsys, nullview, true);
		ctx->active = nullent;
	}
	*Canvas_Visible (ctx->csys, ctx->canvas) = visible;
	for (uint32_t i = 0; i < ctx->windows.size; i++) {
		*Canvas_Visible (ctx->csys, ctx->windows.a[i]->entity) = visible;
	}
}

void
IMUI_SetSize (imui_ctx_t *ctx, int xlen, int ylen)
{
	qfZoneScoped (true);
	Canvas_SetLen (ctx->csys, ctx->canvas,
				   (view_pos_t) { xlen << 6, ylen << 6 });
}

static bool
is_inside (view_pos_t mp, view_pos_t abs, view_pos_t len)
{
	qfZoneScoped (true);
	return (mp.x >= abs.x && mp.y >= abs.y
			&& mp.x < abs.x + len.x && mp.y < abs.y + len.y);
}

static imui_state_t *
get_state_from_id (imui_ctx_t *ctx, uint32_t id)
{
	qfZoneScoped (true);
	if (!ECS_IdValid (&ctx->state_ids, id)) {
		return nullptr;
	}
	uint32_t ind = Ent_Index (id);
	return &ctx->state_map_ptrs.a[ind]->state;
}

bool
IMUI_ProcessEvent (imui_ctx_t *ctx, const IE_event_t *ie_event)
{
	qfZoneScoped (true);
	bool handled = false;
	if (ie_event->type == ie_mouse) {
		auto m = &ie_event->mouse;
		ctx->mouse_position = (view_pos_t) { m->x << 6, m->y << 6 };

		if (ie_event->mouse.type == ie_mousedown
			|| ie_event->mouse.type == ie_mouseup) {
			unsigned old = ctx->mouse_buttons;
			unsigned new = m->buttons;
			ctx->mouse_pressed = (old ^ new) & new;
			ctx->mouse_released = (old ^ new) & ~new;
			ctx->mouse_buttons = m->buttons;
			if (ctx->mouse_released & 0x18) {
				ctx->mouse_scroll.y += ((ctx->mouse_released & 0x18) >> 2) - 3;
			}
			if (ctx->mouse_released & 0x60) {
				ctx->mouse_scroll.x += ((ctx->mouse_released & 0x60) >> 4) - 3;
			}
		}
		if (ie_event->mouse.type == ie_mousedown) {
			while (ctx->modal_stack.size) {
				auto modal = ctx->modal_stack.a[ctx->modal_stack.size - 1];
				auto state = get_state_from_id (ctx, modal->state);
				auto view = View_FromEntity (ctx->vsys, state->entity);
				auto pos = View_GetAbs (view);
				auto len = View_GetLen (view);
				if (is_inside (ctx->mouse_position, pos, len)
					|| modal->no_collapse) {
					break;
				}
				modal->is_open = false;
				ctx->modal_stack.size--;
			}
		}
		handled = true;
	} else if (ie_event->type == ie_key) {
		auto k = &ie_event->key;
		//printf ("imui: %d %d %x\n", k->code, k->unicode, k->shift);

		// QFK_PREEDIT is sent to update or clear the pre-edit string, it is
		// not an event for higher level UI code to process
		if (k->code != QFK_PREEDIT) {
			ctx->shift = k->shift;
			ctx->key = (imui_key_t) {
				.code = k->code,
				.unicode = k->unicode,
				.shift = k->shift,
			};
		}

		if (k->code == QFK_STRING) {
			dstring_copy (ctx->key_utf8, k->utf8->str, k->utf8->size);
			ctx->key_preedit->size = 0;
			DARRAY_RESIZE (&ctx->key_attr, 0);
		} else if (k->code == QFK_PREEDIT) {
			if (k->utf8) {
				dstring_copy (ctx->key_preedit, k->utf8->str, k->utf8->size);
				int num_attr = 0;
				for (auto attr = k->attr; attr->type != ie_attr_end; attr++) {
					num_attr++;
				}
				DARRAY_RESIZE (&ctx->key_attr, num_attr);
				memcpy (ctx->key_attr.a, k->attr, sizeof(IE_attr_t[num_attr]));
				ctx->preedit_cursor = k->cursor;
			} else {
				ctx->key_preedit->size = 0;
				DARRAY_RESIZE (&ctx->key_attr, 0);
			}
		} else {
			ctx->key_utf8->size = 0;
		}
		handled = true;
	}
	return handled && (ctx->hot != nullent || ctx->active != nullent);
}

imui_io_t
IMUI_GetIO (imui_ctx_t *ctx)
{
	qfZoneScoped (true);
	auto state = ctx->current_state;
	return (imui_io_t) {
		.mouse = ctx->mouse_position,
		.mouse_hot = VP_sub (ctx->mouse_position, ctx->hot_position),
		.mouse_active = VP_sub (ctx->mouse_position, ctx->active_position),
		.scroll = ctx->mouse_scroll,
		.buttons = ctx->mouse_buttons,
		.pressed = ctx->mouse_pressed,
		.released = ctx->mouse_released,
		.self = state->entity,
		.hot = ctx->hot,
		.active = ctx->active,
		.shift = ctx->shift,
		.drag_id = ctx->drag_id,
	};
}

bool
IMUI_GetKey (imui_ctx_t *ctx, imui_key_t *key)
{
	qfZoneScoped (true);
	auto state = ctx->current_state;
	if (ctx->focused == state->old_entity) {
		*key = ctx->key;
		return true;
	} else {
		*key = (imui_key_t) { };
		return false;
	}
}

static void
set_hierarchy_tree_mode (imui_ctx_t *ctx, hierref_t ref, bool tree)
{
	qfZoneScoped (true);
	auto reg = ctx->csys->reg;
	hierarchy_t *h = Ent_GetComponent (ref.id, ecs_hierarchy, reg);
	Hierarchy_SetTreeMode (h, tree);

	viewcont_t *cont = h->components[view_control];
	uint32_t   *ent = h->ent;
	for (uint32_t i = 0; i < h->num_objects; i++) {
		if (cont[i].is_link) {
			imui_reference_t *sub = Ent_GetComponent (ent[i], c_reference, reg);
			auto sub_view = View_FromEntity (ctx->vsys, sub->ref_id);
			set_hierarchy_tree_mode (ctx, View_GetRef (sub_view), tree);
		}
	}
}

void
IMUI_BeginFrame (imui_ctx_t *ctx)
{
	qfZoneScoped (true);
	Shaper_FlushUnused (ctx->shaper);
	uint32_t    root_ent = ctx->root_view.id;
	auto root_size = View_GetLen (ctx->root_view);

	ctx->draw_order = imui_draw_order (ctx->windows.size);
	clear_items (ctx);
	ctx->root_view = View_AddToEntity (root_ent, ctx->vsys, nullview, true);
	set_hierarchy_tree_mode (ctx, View_GetRef (ctx->root_view), true);
	View_SetLen (ctx->root_view, root_size.x, root_size.y);

	ctx->frame_start = Sys_LongTime ();
	ctx->frame_count++;
	ctx->current_parent = ctx->root_view;
	ctx->current_menu = 0;
	ctx->drag_id = nullent;
}

static void
prune_objects (imui_ctx_t *ctx)
{
	qfZoneScoped (true);
	for (auto s = &ctx->state_wrappers; *s; ) {
		if ((*s)->state.frame_count == ctx->frame_count) {
			s = &(*s)->next;
		} else {
			if ((*s)->state.label) {
				Hash_Del (ctx->tab, (*s)->state.label + (*s)->state.key_offset);
				free ((*s)->state.label);
			}
			imui_state_free (ctx, *s);
		}
	}
}

static const char *
view_color (hierarchy_t *h, uint32_t ind, imui_ctx_t *ctx, bool for_y)
{
	qfZoneScoped (true);
	auto reg = h->reg;
	uint32_t e = h->ent[ind];
	viewcont_t *cont = h->components[view_control];

	auto semantic = (imui_size_t) cont[ind].semantic_x;
	if (for_y) {
		semantic = cont[ind].semantic_y;
	}

	switch (semantic) {
		case imui_size_none:
			if (Ent_HasComponent (e, c_glyphs, reg)) {
				return CYN;
			}
			return DFL;
		case imui_size_pixels: return GRN;
		case imui_size_fittext: return CYN;
		case imui_size_fraction: return ONG;
		case imui_size_fitchildren: return MAG;
		case imui_size_expand: return RED;
		case imui_size_minimum: return BLU;
	}
	return BLU;
}

static const char *size_names[] = {
	[imui_size_none]        = "no",
	[imui_size_pixels]      = "px",
	[imui_size_fittext]     = "ft",
	[imui_size_fraction]    = "fr",
	[imui_size_fitchildren] = "fc",
	[imui_size_expand]      = "ex",
	[imui_size_minimum]     = "mn",
};

static void __attribute__((used))
dump_tree (hierref_t href, int level, imui_ctx_t *ctx)
{
	qfZoneScoped (true);
	auto reg = ctx->csys->reg;
	uint32_t ind = href.index;
	hierarchy_t *h = Ent_GetComponent (href.id, ecs_hierarchy, reg);
	view_pos_t *abs = h->components[view_abs];
	view_pos_t *len = h->components[view_len];
	view_resize_f *resize = h->components[view_onresize];
	view_move_f *move = h->components[view_onmove];
	auto c = ((viewcont_t *)h->components[view_control])[ind];
	uint32_t e = h->ent[ind];
	printf ("%3d:%08x %*s[%s%d %s%d"DFL"] [%s%d %s%d"DFL"]%s%s%s "
			"%c%s%s%s%s %s%s %s%s"DFL,
			ind, e,
			level * 3, "",
			view_color (h, ind, ctx, false), abs[ind].x,
			view_color (h, ind, ctx, true),  abs[ind].y,
			view_color (h, ind, ctx, false), len[ind].x,
			view_color (h, ind, ctx, true),  len[ind].y,
			c.free_x || c.free_y ? " " : "",
			c.free_x ? "x" : "",
			c.free_y ? "y" : "",
			c.vertical ? 'v' : 'h',
			c.active ? ONG "a" DFL : "",
			c.focus ? CYN "f" DFL : "",
			resize[ind] ? "R" : "",
			move[ind] ? "M" : "",
			view_color (h, ind, ctx, false), size_names[c.semantic_x],
			view_color (h, ind, ctx, true),  size_names[c.semantic_y]);
	for (uint32_t j = 0; j < reg->components.size; j++) {
		if (Ent_HasComponent (e, j, reg)) {
			printf (", %s", reg->components.a[j].name);
			if (j == c_fraction_x || j == c_fraction_y) {
				auto val = *(imui_frac_t *) Ent_GetComponent (e, j, reg);
				printf ("(%s%d/%d"DFL")",
						view_color (h, ind, ctx, j == c_fraction_y),
						val.num, val.den);
			}
			if (j == c_pixels_x || j == c_pixels_y
				|| j == c_weight_x || j == c_weight_y) {
				auto val = *(int *) Ent_GetComponent (e, j, reg);
				printf ("(%s%d"DFL")",
						view_color (h, ind, ctx, j == c_pixels_y
												|| j == c_weight_y), val);
			}
			if (j == ecs_name) {
				auto name = *(const char **) Ent_GetComponent (e, j, reg);
				printf ("(%s)", name);
			}
			if (j == c_reference) {
				auto ref = *(imui_reference_t *) Ent_GetComponent (e, j, reg);
				printf ("(%08x)", ref.ref_id);
			}
			if (j == c_fill) {
				byte fill = *(byte*) Ent_GetComponent (e, j, reg);
				printf ("(%02x)", fill);
			}
		}
	}
	printf (DFL"\n");

	if (c.is_link) {
		printf (GRN"%3d: %*slink"DFL"\n", ind, 8 + level * 3, "");
		auto reg = ctx->csys->reg;
		uint32_t    ent = h->ent[ind];
		imui_reference_t *sub = Ent_GetComponent (ent, c_reference, reg);
		auto sub_view = View_FromEntity (ctx->vsys, sub->ref_id);
		auto href = View_GetRef (sub_view);
		dump_tree (href, level + 1, ctx);
		printf (RED"%3d: %*slink"DFL"\n", ind, 8 + level * 3, "");
	}
	if (h->childIndex[ind] > ind) {
		for (uint32_t i = 0; i < h->childCount[ind]; i++) {
			if (h->childIndex[ind] + i >= h->num_objects) {
				break;
			}
			hierref_t cref = { .id = href.id, .index = h->childIndex[ind] + i };
			dump_tree (cref, level + 1, ctx);
		}
	}
	if (!level) {
		puts ("");
	}
}

typedef struct {
	bool        x, y;
	uint32_t    num_views;		// number of views in sub-hierarchy
} downdep_t;

static int
fraction (uint32_t ent, int len, uint32_t fcomp, ecs_registry_t *reg)
{
	qfZoneScoped (true);
	auto f = *(imui_frac_t *) Ent_GetComponent (ent, fcomp, reg);
	int val = len;
	if (f.den > 0) {
		val = ((int64_t) len * f.num) / f.den;
		if (val > len) {
			val = len;
		}
		if (val < 1) {
			val = 1;
		}
	}
	return val;
}

static void
calc_upwards_dependent (imui_ctx_t *ctx, hierref_t href,
						downdep_t *down_depend)
{
	qfZoneScoped (true);
	auto reg = ctx->csys->reg;
	hierarchy_t *h = Ent_GetComponent (href.id, ecs_hierarchy, reg);
	uint32_t   *ent = h->ent;
	view_pos_t *len = h->components[view_len];
	viewcont_t *cont = h->components[view_control];
	uint32_t   *parent = h->parentIndex;
	downdep_t  *side_depend = down_depend + h->num_objects;

	down_depend[0].num_views = h->num_objects;
	for (uint32_t i = 0; i < h->num_objects; i++) {
		if (i > 0) {
			down_depend[i].num_views = 0;
		}
		if (cont[i].semantic_x == imui_size_fitchildren
			|| cont[i].semantic_x == imui_size_expand
			|| cont[i].semantic_x == imui_size_minimum) {
			down_depend[i].x = true;
		} else if (!(i > 0 && (down_depend[i].x = down_depend[parent[i]].x))
				   && cont[i].semantic_x == imui_size_fraction) {
			len[i].x = fraction (ent[i], len[parent[i]].x, c_fraction_x, reg);
		} else if (cont[i].semantic_x == imui_size_pixels
				   && Ent_HasComponent (ent[i], c_pixels_x, reg)) {
			int *pixels = Ent_GetComponent (ent[i], c_pixels_x, reg);
			len[i].x = *pixels;
			down_depend[i].x = false;
		}
		if (cont[i].semantic_y == imui_size_fitchildren
			|| cont[i].semantic_y == imui_size_expand
			|| cont[i].semantic_y == imui_size_minimum) {
			down_depend[i].y = true;
		} else if (!(i > 0 && (down_depend[i].y = down_depend[parent[i]].y))
				   && cont[i].semantic_y == imui_size_fraction) {
			len[i].y = fraction (ent[i], len[parent[i]].y, c_fraction_y, reg);
		} else if (cont[i].semantic_y == imui_size_pixels
				   && Ent_HasComponent (ent[i], c_pixels_y, reg)) {
			int *pixels = Ent_GetComponent (ent[i], c_pixels_y, reg);
			len[i].y = *pixels;
			down_depend[i].y = false;
		}
		if (cont[i].is_link) {
			imui_reference_t *sub = Ent_GetComponent (ent[i], c_reference, reg);
			auto sub_view = View_FromEntity (ctx->vsys, sub->ref_id);
			auto href = View_GetRef (sub_view);
			// control logic was propagated from the linked hierarcy, so
			// propagate down_depend to the linked hierarcy.
			side_depend[0] = down_depend[i];
			calc_upwards_dependent (ctx, href, side_depend);
			down_depend[0].num_views += side_depend[0].num_views;
			side_depend += side_depend[0].num_views;
		}
	}
}

static void
calc_downwards_dependent (imui_ctx_t *ctx, hierref_t href)
{
	qfZoneScoped (true);
	auto reg = ctx->csys->reg;
	hierarchy_t *h = Ent_GetComponent (href.id, ecs_hierarchy, reg);
	uint32_t   *ent = h->ent;
	view_pos_t *len = h->components[view_len];
	viewcont_t *cont = h->components[view_control];
	for (uint32_t i = h->num_objects; i-- > 0; ) {
		if (cont[i].is_link) {
			imui_reference_t *sub = Ent_GetComponent (ent[i], c_reference, reg);
			auto sub_view = View_FromEntity (ctx->vsys, sub->ref_id);
			calc_downwards_dependent (ctx, View_GetRef (sub_view));
			len[i] = View_GetLen (sub_view);
			continue;
		}
		view_pos_t  clen = len[i];
		if (cont[i].semantic_x == imui_size_fitchildren
			|| cont[i].semantic_x == imui_size_expand
			|| cont[i].semantic_x == imui_size_minimum) {
			if (cont[i].semantic_x != imui_size_minimum) {
				clen.x = 0;
			}
			if (cont[i].vertical || cont[i].semantic_x == imui_size_minimum) {
				for (uint32_t j = 0; j < h->childCount[i]; j++) {
					uint32_t child = h->childIndex[i] + j;
					clen.x = max (clen.x, len[child].x);
				}
			} else {
				for (uint32_t j = 0; j < h->childCount[i]; j++) {
					uint32_t child = h->childIndex[i] + j;
					clen.x += len[child].x;
				}
			}
		}
		if (cont[i].semantic_y == imui_size_fitchildren
			|| cont[i].semantic_y == imui_size_expand
			|| cont[i].semantic_y == imui_size_minimum) {
			if (cont[i].semantic_y != imui_size_minimum) {
				clen.y = 0;
			}
			//Note the ! (horizontal)
			if (!cont[i].vertical || cont[i].semantic_y == imui_size_minimum) {
				for (uint32_t j = 0; j < h->childCount[i]; j++) {
					uint32_t child = h->childIndex[i] + j;
					clen.y = max (clen.y, len[child].y);
				}
			} else {
				for (uint32_t j = 0; j < h->childCount[i]; j++) {
					uint32_t child = h->childIndex[i] + j;
					clen.y += len[child].y;
				}
			}
		}
		len[i] = clen;
	}
}

static void
calc_expansions (imui_ctx_t *ctx, hierref_t href)
{
	qfZoneScoped (true);
	auto reg = ctx->csys->reg;
	hierarchy_t *h = Ent_GetComponent (href.id, ecs_hierarchy, reg);
	uint32_t   *ent = h->ent;
	uint32_t   *parent = h->parentIndex;
	view_pos_t *len = h->components[view_len];
	viewcont_t *cont = h->components[view_control];

	for (uint32_t i = 0; i < h->num_objects; i++) {
		if (i && cont[i].semantic_x == imui_size_fraction) {
			len[i].x = fraction (ent[i], len[parent[i]].x, c_fraction_x, reg);
		}
		if (i && cont[i].semantic_y == imui_size_fraction) {
			len[i].y = fraction (ent[i], len[parent[i]].y, c_fraction_y, reg);
		}

		view_pos_t  tlen = {};
		view_pos_t  elen = {};
		view_pos_t  ecount = {};
		for (uint32_t j = 0; j < h->childCount[i]; j++) {
			uint32_t child = h->childIndex[i] + j;
			// "free" children do not consume space
			if (!cont[child].free_x) {
				tlen.x += len[child].x;
			}
			if (!cont[child].free_y) {
				tlen.y += len[child].y;
			}
			if (cont[child].semantic_x == imui_size_expand) {
				int *p = Ent_GetComponent (ent[child], c_weight_x, reg);
				elen.x += *p;
				ecount.x++;
			}
			if (cont[child].semantic_y == imui_size_expand) {
				int *p = Ent_GetComponent (ent[child], c_weight_y, reg);
				elen.y += *p;
				ecount.y++;
			}
		}
		if (!ecount.x && !ecount.y) {
			continue;
		}
		if (cont[i].vertical) {
			int space = len[i].y - tlen.y;
			int filled = 0;
			for (uint32_t j = 0; j < h->childCount[i]; j++) {
				uint32_t child = h->childIndex[i] + j;
				if (cont[child].semantic_x == imui_size_expand) {
					len[child].x = len[i].x;
				}
				if (cont[child].semantic_y == imui_size_expand) {
					int *p = Ent_GetComponent (ent[child], c_weight_y, reg);
					int delta = (int64_t) *p * space / elen.y;
					len[child].y += max (delta, 0);
					filled += max (delta, 0);
				}
			}
			if (ecount.y && filled < space) {
				space -= filled;
				for (uint32_t j = 0; space && j < h->childCount[i]; j++) {
					uint32_t child = h->childIndex[i] + j;
					if (cont[child].semantic_y == imui_size_expand) {
						len[child].y++;
						space--;
					}
				}
			}
		} else {
			int space = len[i].x - tlen.x;
			int filled = 0;
			for (uint32_t j = 0; j < h->childCount[i]; j++) {
				uint32_t child = h->childIndex[i] + j;
				if (cont[child].semantic_x == imui_size_expand) {
					int *p = Ent_GetComponent (ent[child], c_weight_x, reg);
					int delta = (int64_t) *p * space / elen.x;
					len[child].x += max (delta, 0);
					filled += max (delta, 0);
				}
				if (cont[child].semantic_y == imui_size_expand) {
					len[child].y = len[i].y;
				}
			}
			if (ecount.x && filled < space) {
				space -= filled;
				for (uint32_t j = 0; space && j < h->childCount[i]; j++) {
					uint32_t child = h->childIndex[i] + j;
					if (cont[child].semantic_x == imui_size_expand) {
						len[child].x++;
						space--;
					}
				}
			}
		}
	}
	for (uint32_t i = 0; i < h->num_objects; i++) {
		if (cont[i].is_link) {
			imui_reference_t *sub = Ent_GetComponent (ent[i], c_reference, reg);
			auto sub_view = View_FromEntity (ctx->vsys, sub->ref_id);
			auto sub_cont = *View_Control (sub_view);
			if (sub->update) {
				if (sub_cont.semantic_x == imui_size_fitchildren) {
					len[i].x = View_GetLen (sub_view).x;
				}
				if (sub_cont.semantic_y == imui_size_fitchildren) {
					len[i].y = View_GetLen (sub_view).y;
				}
			}
			View_SetLen (sub_view, len[i].x, len[i].y);
			calc_expansions (ctx, View_GetRef (sub_view));
			if (sub->update) {
				if (cont[i].semantic_x == imui_size_fitchildren) {
					len[i].x = View_GetLen (sub_view).x;
				}
				if (cont[i].semantic_y == imui_size_fitchildren) {
					len[i].y = View_GetLen (sub_view).y;
				}
			}
		}
	}
}

static uint32_t __attribute__((pure))
count_views (imui_ctx_t *ctx, hierref_t href)
{
	qfZoneScoped (true);
	auto reg = ctx->csys->reg;
	hierarchy_t *h = Ent_GetComponent (href.id, ecs_hierarchy, reg);
	uint32_t    count = h->num_objects;
	viewcont_t *cont = h->components[view_control];
	uint32_t   *ent = h->ent;

	// the root object is never a link (if it has a reference component, it's
	// to the pseudo-parent of the hierarchy)
	for (uint32_t i = 1; i < h->num_objects; i++) {
		if (cont[i].is_link) {
			imui_reference_t *sub = Ent_GetComponent (ent[i], c_reference, reg);
			auto sub_view = View_FromEntity (ctx->vsys, sub->ref_id);
			count += count_views (ctx, View_GetRef (sub_view));
		}
	}
	return count;
}

static void
position_views (imui_ctx_t *ctx, view_t root_view)
{
	qfZoneScoped (true);
	auto reg = ctx->vsys.reg;
	auto href = View_GetRef (root_view);
	hierarchy_t *h = Ent_GetComponent (href.id, ecs_hierarchy, reg);

	uint32_t   *ent = h->ent;
	view_pos_t *pos = h->components[view_pos];
	view_pos_t *len = h->components[view_len];
	viewcont_t *cont = h->components[view_control];
	uint32_t   *parent = h->parentIndex;

	uint32_t start = 0;
	if (Ent_HasComponent (root_view.id, c_reference, ctx->vsys.reg)) {
		auto ent = root_view.id;
		imui_reference_t *reference = Ent_GetComponent (ent, c_reference, reg);
		auto anchor = View_FromEntity (ctx->vsys, reference->ref_id);
		pos[0] = View_GetAbs (anchor);
		start = 1;
	}
	view_pos_t  cpos = {};
	uint32_t    cur_parent = 0;
	for (uint32_t i = start; i < h->num_objects; i++) {
		if (parent[i] != cur_parent) {
			cur_parent = parent[i];
			cpos = (view_pos_t) {};
		}
		if (!cont[i].free_x && !cont[i].free_y) {
			pos[i] = cpos;
		} else if (!cont[i].free_x) {
			pos[i].x = cpos.x;
		} else if (!cont[i].free_y) {
			pos[i].y = cpos.y;
		}
		if (i > 0 && cont[parent[i]].vertical) {
			cpos.y += cont[i].semantic_y == imui_size_none ? 0 : len[i].y;
		} else {
			cpos.x += cont[i].semantic_x == imui_size_none ? 0 : len[i].x;
		}
	}

	View_UpdateHierarchy (root_view);
	for (uint32_t i = 0; i < h->num_objects; i++) {
		if (cont[i].is_link) {
			auto reg = ctx->vsys.reg;
			imui_reference_t *sub = Ent_GetComponent (ent[i], c_reference, reg);
			auto sub_view = View_FromEntity (ctx->vsys, sub->ref_id);
			position_views (ctx, sub_view);
		}
	}
}

//FIXME currently works properly only for grav_northwest
static void
layout_objects (imui_ctx_t *ctx, view_t root_view)
{
	qfZoneScoped (true);
	auto href = View_GetRef (root_view);

	downdep_t   down_depend[count_views (ctx, href)];

	// the root view size is always explicit
	down_depend[0] = (downdep_t) { };
	calc_upwards_dependent (ctx, href, down_depend);
	calc_downwards_dependent (ctx, href);
	calc_expansions (ctx, href);
	if (imui_dump_tree & 2) {
		dump_tree (href, 0, ctx);
	}
	// resolve conflicts
	//fflush (stdout);

	position_views (ctx, root_view);
	if (imui_dump_tree & 1) {
		dump_tree (href, 0, ctx);
	}
}

static void
check_inside (imui_ctx_t *ctx, hierref_t href, int level)
{
	qfZoneScoped (true);
	auto reg = ctx->vsys.reg;
	hierarchy_t *h = Ent_GetComponent (href.id, ecs_hierarchy, reg);

	uint32_t ind = href.index;
	uint32_t ent = h->ent[ind];
	auto abs = ((view_pos_t *)h->components[view_abs])[ind];
	auto len = ((view_pos_t *)h->components[view_len])[ind];
	auto c = ((viewcont_t *)h->components[view_control])[ind];
	auto mp = ctx->mouse_position;

	// links might have zero size but should still be followed (FIXME
	// this is probably a design issue with scrollboxes)
	if (c.is_link && (!len.x || !len.y || is_inside (mp, abs, len))) {
		imui_reference_t *sub = Ent_GetComponent (ent, c_reference, reg);
		auto sub_view = View_FromEntity (ctx->vsys, sub->ref_id);
		check_inside (ctx, View_GetRef (sub_view), level + 1);
		return;
	}
	if ((c.active | c.focus | c.drop_target | c.scroll)
		&& is_inside (mp, abs, len)) {
		if (c.active | c.drop_target) {
			if (c.drop_target || ctx->active == ent || ctx->active == nullent) {
				ctx->hot = ent;
				ctx->hot_position = abs;
			}
		}
		if (c.scroll) {
			ctx->scroll = ent;
		}
		if (c.focus) {
			ctx->focused = ent;
		}
	}
	if (ent == ctx->active) {
		ctx->active_position = abs;
	}
	if (ent == ctx->hot) {
		ctx->hot_position = abs;
	}
	for (uint32_t i = 0; i < h->childCount[ind]; i++) {
		if (h->childIndex[ind] + i >= h->num_objects) {
			break;
		}
		hierref_t cref = { .id = href.id, .index = h->childIndex[ind] + i };
		check_inside (ctx, cref, level + 1);
	}
	//printf ("check_inside: %8x %8x\n", ctx->hot, ctx->active);
}

static int
imui_window_cmp (const void *a, const void *b)
{
	qfZoneScoped (true);
	auto windowa = *(imui_state_t **) a;
	auto windowb = *(imui_state_t **) b;
	return windowa->draw_order - windowb->draw_order;
}

static void
sort_windows (imui_ctx_t *ctx)
{
	qfZoneScoped (true);
	heapsort (ctx->windows.a, ctx->windows.size, sizeof (imui_state_t *),
			  imui_window_cmp);
	for (uint32_t i = 0; i < ctx->windows.size; i++) {
		auto window = ctx->windows.a[i];
		window->draw_order = imui_draw_order (i + 1);
		*Canvas_DrawOrder (ctx->csys, window->entity) = window->draw_order;
		for (uint32_t j = 0; j < window->num_links; j++) {
			auto link = ctx->links.a[window->first_link + j];
			link->draw_order = window->draw_order + j + 1;
			*Canvas_DrawOrder (ctx->csys, link->entity) = link->draw_order;
		}
	}
}

static void
imui_draw_preinput (imui_ctx_t *ctx)
{
	qfZoneScoped (true);
	sizebuf_t utf8_sz = {
		.data = (byte *) ctx->key_preedit->str,
		.cursize = ctx->key_preedit->size,
	};
	qmsg_t utf8_msg = {
		.message = &utf8_sz,
	};
	size_t uni_len = 0;
	while (MSG_ReadUTF8 (&utf8_msg)) {
		uni_len++;
	}
	MSG_BeginReading (&utf8_msg);
	uint32_t unic[uni_len + 1];
	uint32_t attr[uni_len + 1];
	unic[uni_len] = 0;
	attr[uni_len] = 0;
	for (size_t i = 0; i < uni_len; i++) {
		unic[i] = MSG_ReadUTF8 (&utf8_msg);
		attr[i] = 61;//FIXME
	}
	for (size_t i = 0; i < ctx->key_attr.size; i++) {
		auto a = ctx->key_attr.a[i];
		if (a.type == ie_attr_foreground) {
			for (unsigned j = a.start; j < a.end; j++) {
				attr[j] |= 0100;
			}
		}
	}
	IMUI_StartPanel (ctx, &ctx->preedit_window);
	IMUI_SetFill (ctx, ctx->style.background.normal);
	IMUI_Label32Attr (ctx, unic, attr, uni_len);
	IMUI_EndPanel (ctx);
	//FIXME draw cursor
}

void
IMUI_Draw (imui_ctx_t *ctx)
{
	qfZoneScoped (true);
	ctx->frame_draw = Sys_LongTime ();
	if (ctx->key_preedit->size) {
		imui_draw_preinput (ctx);
	}
	ctx->key = (imui_key_t) { };
	ctx->mouse_pressed = 0;
	ctx->mouse_released = 0;
	ctx->mouse_scroll = (view_pos_t) {};
	sort_windows (ctx);
	auto href = View_GetRef (ctx->root_view);
	set_hierarchy_tree_mode (ctx, href, false);
	for (uint32_t i = 0; i < ctx->windows.size; i++) {
		auto win = ctx->windows.a[i];
		auto window = View_FromEntity (ctx->vsys, win->entity);
		View_SetPos (window, win->pos.x, win->pos.y);
		if (win->auto_fit) {
			View_SetLen (window, 0, 0);
		} else {
			View_SetLen (window, win->len.x, win->len.y);
		}
		set_hierarchy_tree_mode (ctx, View_GetRef (window), false);
	}
	Canvas_DrawSort (ctx->csys);

	prune_objects (ctx);
	layout_objects (ctx, ctx->root_view);
	for (uint32_t i = 0; i < ctx->windows.size; i++) {
		auto win = ctx->windows.a[i];
		auto view = View_FromEntity (ctx->vsys, win->entity);
		layout_objects (ctx, view);
		auto len = View_GetLen (view);
		win->len = len;
		if (win->window) {
			auto window = ctx->registered_windows.a[win->window];
			window->xlen = len.x;
			window->ylen = len.y;
		}
	}
	ctx->hot = nullent;
	bool was_focused = ctx->focused != nullent;
	ctx->focused = nullent;
	ctx->scroll = nullent;
	check_inside (ctx, View_GetRef (ctx->root_view), 0);
	for (uint32_t i = 0; i < ctx->windows.size; i++) {
		auto window = View_FromEntity (ctx->vsys, ctx->windows.a[i]->entity);
		check_inside (ctx, View_GetRef (window), 1);
	}
	bool is_focused = ctx->focused != nullent;
	if (was_focused != is_focused) {
		IN_UpdateFocus (is_focused);
	}

	for (uint32_t i = 0; i < ctx->scrollboxes.size; i++) {
		auto scroller = ctx->scrollboxes.a[i];
		auto view = View_FromEntity (ctx->vsys, scroller->entity);
		scroller->len = View_GetLen (view);
		Canvas_SortComponentPool (ctx->csys, scroller->entity, canvas_fill);
	}

	ctx->frame_end = Sys_LongTime ();
}

void
IMUI_SetDragId (imui_ctx_t *ctx, uint32_t drag_id)
{
	qfZoneScoped (true);
	ctx->drag_id = drag_id;
}

int
IMUI_PushLayout (imui_ctx_t *ctx, bool vertical)
{
	qfZoneScoped (true);
	DARRAY_APPEND (&ctx->state_stack, ctx->current_state);
	DARRAY_APPEND (&ctx->parent_stack, ctx->current_parent);
	auto view = View_New (ctx->vsys, ctx->current_parent);
	auto pcont = View_Control (ctx->current_parent);
	ctx->current_parent = view;
	auto x_size = pcont->vertical ? imui_size_expand
								  : imui_size_fitchildren;
	auto y_size = pcont->vertical ? imui_size_fitchildren
								  : imui_size_expand;
	*View_Control (view) = (viewcont_t) {
		.gravity = grav_northwest,
		.visible = 1,
		.semantic_x = x_size,
		.semantic_y = y_size,
		.vertical = vertical,
	};
	auto state = imui_state_new (ctx, view.id);
	ctx->current_state = state;
	View_SetLen (view, 0, 0);
	if (x_size == imui_size_expand) {
		Ent_SetComponent (view.id, c_weight_x, ctx->csys->reg, &(int) { 100 });
	}
	if (y_size == imui_size_expand) {
		Ent_SetComponent (view.id, c_weight_y, ctx->csys->reg, &(int) { 100 });
	}
	return 0;
}

void
IMUI_PopLayout (imui_ctx_t *ctx)
{
	qfZoneScoped (true);
	ctx->current_parent = DARRAY_REMOVE (&ctx->parent_stack);
	ctx->current_state = DARRAY_REMOVE (&ctx->state_stack);
}

void
IMUI_Layout_SetXSize (imui_ctx_t *ctx, imui_size_t size, int value)
{
	qfZoneScoped (true);
	auto pcont = View_Control (ctx->current_parent);
	uint32_t id = ctx->current_parent.id;
	pcont->semantic_x = size;
	if (size == imui_size_fraction) {
		Ent_SetComponent (id, c_fraction_x, ctx->csys->reg,
						  &(imui_frac_t) { value, 100 });
	} else if (size == imui_size_expand) {
		Ent_SetComponent (id, c_weight_x, ctx->csys->reg, &value);
	} else if (size == imui_size_pixels) {
		Ent_SetComponent (id, c_pixels_x, ctx->csys->reg, &value);
	}
}

void
IMUI_Layout_SetYSize (imui_ctx_t *ctx, imui_size_t size, int value)
{
	qfZoneScoped (true);
	auto pcont = View_Control (ctx->current_parent);
	uint32_t id = ctx->current_parent.id;
	pcont->semantic_y = size;
	if (size == imui_size_fraction) {
		Ent_SetComponent (id, c_fraction_y, ctx->csys->reg,
						  &(imui_frac_t) { value, 100 });
	} else if (size == imui_size_expand) {
		Ent_SetComponent (id, c_weight_y, ctx->csys->reg, &value);
	} else if (size == imui_size_pixels) {
		Ent_SetComponent (id, c_pixels_y, ctx->csys->reg, &value);
	}
}

int
IMUI_PushStyle (imui_ctx_t *ctx, const imui_style_t *style)
{
	qfZoneScoped (true);
	DARRAY_APPEND (&ctx->style_stack, ctx->style);
	if (style) {
		ctx->style = *style;
	}
	return 0;
}

void
IMUI_PopStyle (imui_ctx_t *ctx)
{
	qfZoneScoped (true);
	ctx->style = DARRAY_REMOVE (&ctx->style_stack);
}

void
IMUI_Style_Update (imui_ctx_t *ctx, const imui_style_t *style)
{
	qfZoneScoped (true);
	ctx->style = *style;
}

void
IMUI_Style_Fetch (const imui_ctx_t *ctx, imui_style_t *style)
{
	qfZoneScoped (true);
	*style = ctx->style;
}

static bool
check_button_state (imui_ctx_t *ctx, uint32_t entity)
{
	qfZoneScoped (true);
	bool result = false;
	//printf ("check_button_state: h:%8x a:%8x e:%8x\n", ctx->hot, ctx->active, entity);
	if (ctx->active == entity) {
		if (ctx->mouse_released & 1) {
			result = ctx->hot == entity;
			ctx->active = nullent;
		}
	} else if (ctx->hot == entity) {
		if (ctx->mouse_pressed & 1) {
			ctx->active = entity;
		}
	}
	return result;
}

static view_pos_t
check_drag_delta (imui_ctx_t *ctx, uint32_t entity)
{
	qfZoneScoped (true);
	view_pos_t  delta = {};
	if (ctx->active == entity) {
		auto active = ctx->active_position;
		auto anchor = VP_add (active, ctx->mouse_active);
		delta = VP_sub (ctx->mouse_position, anchor);
		if (ctx->mouse_released & 1) {
			ctx->active = nullent;
		}
	} else if (ctx->hot == entity) {
		if (ctx->mouse_pressed & 1) {
			ctx->mouse_active = VP_sub (ctx->mouse_position, ctx->hot_position);
			ctx->active = entity;
		}
	}
	return delta;
}

static int __attribute__((pure))
face_ascender (imui_ctx_t *ctx)
{
	//FIXME must ensure FT_Set_Char_Size is called when style changes are
	//implemented
	auto face = ctx->fontsets.a[0]->fonts[0]->face;
	return face->size->metrics.ascender;
}

static int __attribute__((pure))
face_descender (imui_ctx_t *ctx)
{
	//FIXME must ensure FT_Set_Char_Size is called when style changes are
	//implemented
	auto face = ctx->fontsets.a[0]->fonts[0]->face;
	return face->size->metrics.descender;
}

static view_pos_t
setup_text (imui_ctx_t *ctx, view_t text)
{
	qfZoneScoped (true);
	auto reg = ctx->csys->reg;
	int ascender = face_ascender (ctx);
	int descender = face_descender (ctx);
	auto len = View_GetLen (text);
	// text is positioned such that 0 is the baseline, and +y offset moves
	// the text down. The font's global ascender is used to find the baseline
	// relative to the top of the view.
	auto pos = View_GetPos (text);
	View_SetPos (text, pos.x, pos.y - len.y + ascender);
	View_SetGravity (text, grav_northwest);
	// prevent the layout system from repositioning the text view
	View_Control (text)->free_x = 1;
	View_Control (text)->free_y = 1;

	View_SetVisible (text, 1);
	Ent_SetComponent (text.id, c_glyphs, reg,
					  Ent_GetComponent (text.id, t_passage_glyphs, reg));
	len.y = ascender - descender;
	return len;
}

static view_t
add_text_str_len (imui_ctx_t *ctx, view_t view, const char *str, int length,
				  int mode)
{
	qfZoneScoped (true);
	auto fontset = ctx->fontsets.a[0];
	auto text = Text_StringView (ctx->tsys, view, fontset, ctx->ptsize,
								 str, length, 0, 0, ctx->shaper);

	auto len = setup_text (ctx, text);
	View_SetLen (view, len.x, len.y);

	uint32_t color = ctx->style.text.color[mode];
	*(uint32_t *) Ent_AddComponent (text.id, c_color, ctx->tsys.reg) = color;

	return text;
}

static view_t
add_text_state (imui_ctx_t *ctx, view_t view, imui_state_t *state, int mode)
{
	qfZoneScoped (true);
	return add_text_str_len (ctx, view, state->label, state->label_len, mode);
}

static int
update_hot_active (imui_ctx_t *ctx, imui_state_t *state)
{
	qfZoneScoped (true);
	int mode = 0;
	if (state->old_entity != nullent) {
		if (ctx->hot == state->old_entity) {
			ctx->hot = state->entity;
			mode = 1;
		}
		if (ctx->active == state->old_entity) {
			ctx->active = state->entity;
			mode = 2;
		}
		if (ctx->scroll == state->old_entity) {
			ctx->scroll = state->entity;
		}
	}
	return mode;
}

static void
set_fill (imui_ctx_t *ctx, view_t view, byte color)
{
	qfZoneScoped (true);
	*(byte*) Ent_AddComponent (view.id, c_fill, ctx->csys->reg) = color;
}

static void
set_control (imui_ctx_t *ctx, view_t view, bool active)
{
	qfZoneScoped (true);
	*View_Control (view) = (viewcont_t) {
		.gravity = grav_northwest,
		.visible = 1,
		.semantic_x = imui_size_pixels,
		.semantic_y = imui_size_pixels,
		.active = active,
	};
}

static void
set_expand_x (imui_ctx_t *ctx, view_t view, int weight)
{
	qfZoneScoped (true);
	View_Control (view)->semantic_x = imui_size_expand;
	Ent_SetComponent (view.id, c_weight_x, ctx->csys->reg, &weight);
}

int
IMUI_CheckButtonState (imui_ctx_t *ctx)
{
	qfZoneScoped (true);
	auto state = ctx->current_state;
	return check_button_state (ctx, state->entity);
}

int
IMUI_UpdateHotActive (imui_ctx_t *ctx)
{
	qfZoneScoped (true);
	auto state = ctx->current_state;
	return update_hot_active (ctx, state);
}

view_pos_t
IMUI_TextSize (imui_ctx_t *ctx, const char *str)
{
	qfZoneScoped (true);
	return Text_Size (ctx->fontsets.a[0], ctx->ptsize, str, strlen (str),
					  nullptr, nullptr, ctx->shaper);
}

void
IMUI_SetActive (imui_ctx_t *ctx, bool active)
{
	qfZoneScoped (true);
	auto state = ctx->current_state;
	auto view = View_FromEntity (ctx->vsys, state->entity);
	auto control = View_Control (view);
	control->active = active;
}

void
IMUI_SetDropTarget (imui_ctx_t *ctx, bool drop_target)
{
	qfZoneScoped (true);
	auto state = ctx->current_state;
	auto view = View_FromEntity (ctx->vsys, state->entity);
	auto control = View_Control (view);
	control->drop_target = drop_target;
}

void
IMUI_SetFocus (imui_ctx_t *ctx, bool focus)
{
	qfZoneScoped (true);
	auto state = ctx->current_state;
	auto view = View_FromEntity (ctx->vsys, state->entity);
	auto control = View_Control (view);
	control->focus = focus;
}

void
IMUI_SetFill (imui_ctx_t *ctx, byte color)
{
	qfZoneScoped (true);
	auto state = ctx->current_state;
	auto view = View_FromEntity (ctx->vsys, state->entity);
	set_fill (ctx, view, color);
}

void
IMUI_Label (imui_ctx_t *ctx, const char *label)
{
	qfZoneScoped (true);
	auto view = View_New (ctx->vsys, ctx->current_parent);
	set_control (ctx, view, true);

	auto state = imui_get_state (ctx, label, view.id);

	add_text_state (ctx, view, state, 0);
	auto len = View_GetLen (view);
	state->len = len;
}

void
IMUI_Labelf (imui_ctx_t *ctx, const char *fmt, ...)
{
	qfZoneScoped (true);
	va_list     args;
	va_start (args, fmt);
	dvsprintf (ctx->dstr, fmt, args);
	va_end (args);
	IMUI_Label (ctx, ctx->dstr->str);
}

void
IMUI_Label32Attr (imui_ctx_t *ctx, const uint32_t *str, const uint32_t *attr,
				  uint32_t len)
{
	qfZoneScoped (true);
	uint32_t num_counts = 0;
	uint32_t counts[len + 1];
	counts[0] = 0;
	for (uint32_t i = 0, a = ~attr[0]; i < len; i++) {
		if (a == attr[i]) {
			counts[num_counts - 1]++;
		} else {
			counts[num_counts++] = 1;
			a = attr[i];
		}
	}
	counts[num_counts] = 0;

	auto view = View_New (ctx->vsys, ctx->current_parent);
	set_control (ctx, view, false);
	auto fill = View_New (ctx->vsys, view);
	auto text = Text_String32View (ctx->tsys, fill,
								   ctx->fontsets.a[0], ctx->ptsize,
								   str, len, nullptr, nullptr, ctx->shaper);
	auto tlen = setup_text (ctx, text);
	auto tpos = View_GetPos (text);
	View_SetLen (view, VP_exp (tlen));
	View_SetLen (fill, VP_exp (tlen));

	auto glyphset = *(glyphset_t *) Ent_GetComponent (text.id, c_glyphs,
													  text.reg);

	view_pos_t fpos = {};
	uint32_t gind = 0;
	for (uint32_t i = 0, ind = 0; i < num_counts; ind += counts[i++]) {
		uint32_t end = ind + counts[i];
		uint32_t start = gind;
		while (gind < glyphset.count && glyphset.clusters[gind] < end) {
			gind++;
		}
		int x = tlen.x - fpos.x;
		if (gind < glyphset.count) {
			x = glyphset.glyphs[gind].x - fpos.x;
		}
		view_pos_t len = { x, tlen.y };
		glyphref_t ref = { start, gind - start };
		set_control (ctx, fill, false);
		Ent_SetComponent (text.id, c_glyphs, text.reg, &glyphset);
		Ent_SetComponent (text.id, t_glyphs, text.reg, &ref);

		View_SetPos (fill, VP_exp (fpos));
		View_SetLen (fill, VP_exp (len));
		View_SetPos (text, VP_exp (tpos));
		View_SetLen (text, VP_exp (tlen));
		fpos.x += len.x;
		tpos.x -= len.x;

		uint32_t color = ctx->fg_palette [attr[ind] & 077];
		Ent_SetComponent (text.id, c_color, ctx->tsys.reg, &color);
		if (attr[ind] & (1 << 12)) {
			set_fill (ctx, fill, ctx->bg_palette[(attr[ind] >> 6) & 077]);
		}
		if (i < num_counts - 1) {
			fill = View_New (ctx->vsys, view);

			auto tctrl = *View_Control (text);
			text = View_New (ctx->vsys, fill);
			*View_Control (text) = tctrl;
		}
	}
}

void
IMUI_Passage (imui_ctx_t *ctx, const char *name, struct passage_s *passage)
{
	qfZoneScoped (true);
	IMUI_StartScroller (ctx);
	auto anchor_view = ctx->current_parent;

	auto psg_view = Text_PassageView (ctx->tsys, nullview, ctx->fontsets.a[0],
									  ctx->ptsize, passage, ctx->shaper);
	Canvas_SetReference (ctx->csys, psg_view.id,
						 Canvas_Entity (ctx->csys,
										View_GetRoot (anchor_view).id));

	auto reg = ctx->csys->reg;
	Ent_SetComponent (psg_view.id, c_passage_glyphs, reg,
					  Ent_GetComponent (psg_view.id, t_passage_glyphs, reg));
	*View_Control (psg_view) = (viewcont_t) {
		.gravity = grav_northwest,
		.visible = 1,
		.free_x = 1,
		.free_y = 1,
		.vertical = true,
		.active = 1,
	};

	View_Control (anchor_view)->is_link = 1;
	imui_reference_t link = {
		.ref_id = psg_view.id,
		.update = true,
		//ctx is null to prevent the entity being deleted
	};
	Ent_SetComponent (anchor_view.id, c_reference, anchor_view.reg, &link);

	imui_reference_t anchor = {
		.ref_id = anchor_view.id,
	};
	Ent_SetComponent (psg_view.id, c_reference, psg_view.reg, &anchor);

	IMUI_EndScroller (ctx);
}

bool
IMUI_Button (imui_ctx_t *ctx, const char *label)
{
	qfZoneScoped (true);
	auto view = View_New (ctx->vsys, ctx->current_parent);
	set_control (ctx, view, true);

	auto state = imui_get_state (ctx, label, view.id);
	int mode = update_hot_active (ctx, state);

	set_fill (ctx, view, ctx->style.foreground.color[mode]);
	add_text_state (ctx, view, state, mode);

	return check_button_state (ctx, state->entity);
}

bool
IMUI_Checkbox (imui_ctx_t *ctx, bool *flag, const char *label)
{
	qfZoneScoped (true);
	auto view = View_New (ctx->vsys, ctx->current_parent);
	set_control (ctx, view, true);
	View_Control (view)->semantic_x = imui_size_fitchildren;
	View_Control (view)->semantic_y = imui_size_fitchildren;

	auto state = imui_get_state (ctx, label, view.id);
	int mode = update_hot_active (ctx, state);

	set_fill (ctx, view, ctx->style.background.color[mode]);

	auto checkbox = View_New (ctx->vsys, view);
	set_control (ctx, checkbox, false);
	View_SetLen (checkbox, 20 << 6, 20 << 6);
	set_fill (ctx, checkbox, ctx->style.foreground.color[mode]);
	if (!*flag) {
		auto punch = View_New (ctx->vsys, checkbox);
		set_control (ctx, punch, false);
		View_SetGravity (punch, grav_center);
		View_SetLen (punch, 14 << 6, 14 << 6);
		set_fill (ctx, punch, ctx->style.background.color[mode]);
	}

	if (state->label_len) {
		auto text = View_New (ctx->vsys, view);
		set_control (ctx, text, false);
		add_text_state (ctx, text, state, mode);
	}

	if (check_button_state (ctx, state->entity)) {
		*flag = !*flag;
	}
	return *flag;
}

void
IMUI_Radio (imui_ctx_t *ctx, int *curvalue, int value, const char *label)
{
	qfZoneScoped (true);
	auto view = View_New (ctx->vsys, ctx->current_parent);
	set_control (ctx, view, true);
	View_Control (view)->semantic_x = imui_size_fitchildren;
	View_Control (view)->semantic_y = imui_size_fitchildren;

	auto state = imui_get_state (ctx, label, view.id);
	int mode = update_hot_active (ctx, state);

	set_fill (ctx, view, ctx->style.background.color[mode]);

	auto checkbox = View_New (ctx->vsys, view);
	set_control (ctx, checkbox, false);
	View_SetLen (checkbox, 20 << 6, 20 << 6);
	set_fill (ctx, checkbox, ctx->style.foreground.color[mode]);
	if (*curvalue != value) {
		auto punch = View_New (ctx->vsys, checkbox);
		set_control (ctx, punch, false);
		View_SetGravity (punch, grav_center);
		View_SetLen (punch, 14 << 6, 14 << 6);
		set_fill (ctx, punch, ctx->style.background.color[mode]);
	}

	if (state->label_len) {
		auto text = View_New (ctx->vsys, view);
		set_control (ctx, text, false);
		add_text_state (ctx, text, state, mode);
	}

	if (check_button_state (ctx, state->entity)) {
		*curvalue = value;
	}
}

void
IMUI_Slider (imui_ctx_t *ctx, float *value, float minval, float maxval,
			 const char *label)
{
	qfZoneScoped (true);
}

static view_t
sized_view (imui_ctx_t *ctx,
			imui_size_t xsize, int xvalue,
			imui_size_t ysize, int yvalue, bool active)
{
	qfZoneScoped (true);
	auto view = View_New (ctx->vsys, ctx->current_parent);
	View_SetLen (ctx->current_parent, 0, 0);

	int         xlen = 0;
	int         ylen = 0;
	if (xsize == imui_size_pixels) {
		xlen = xvalue;
	}
	if (ysize == imui_size_pixels) {
		ylen = yvalue;
	}
	set_control (ctx, view, active);
	View_SetLen (view, xlen, ylen);
	View_Control (view)->semantic_x = xsize;
	View_Control (view)->semantic_y = ysize;
	auto reg = ctx->csys->reg;
	if (xsize == imui_size_fraction) {
		Ent_SetComponent (view.id, c_fraction_x, reg,
						  &(imui_frac_t) { xvalue, 100 });
	} else if (xsize == imui_size_expand) {
		Ent_SetComponent (view.id, c_weight_x, reg, &xvalue);
	}
	if (ysize == imui_size_fraction) {
		Ent_SetComponent (view.id, c_fraction_y, reg,
						  &(imui_frac_t) { yvalue, 100 });
	} else if (ysize == imui_size_expand) {
		Ent_SetComponent (view.id, c_weight_y, reg, &yvalue);
	}
	return view;
}

uint32_t
IMUI_ActiveItem (imui_ctx_t *ctx,
				 imui_size_t xsize, int xvalue,
				 imui_size_t ysize, int yvalue,
				 const char *name)
{
	qfZoneScoped (true);
	auto view = sized_view (ctx, xsize, xvalue, ysize, yvalue, true);
	auto state = imui_get_state (ctx, name, view.id);
	return state->entity;
}

void
IMUI_Spacer (imui_ctx_t *ctx,
			 imui_size_t xsize, int xvalue,
			 imui_size_t ysize, int yvalue)
{
	qfZoneScoped (true);
	auto view = sized_view (ctx, xsize, xvalue, ysize, yvalue, false);
	set_fill (ctx, view, ctx->style.background.normal);
}

static void
create_reference_anchor (imui_ctx_t *ctx, uint32_t ent, imui_window_t *panel)
{
	qfZoneScoped (true);
	auto state = IMUI_FindState (ctx, panel->reference);
	if (!state) {
		Sys_Printf ("IMUI: unknown widget '%s' for '%s'\n", panel->reference,
					panel->name);
		return;
	}
	if (!ECS_EntValid (state->entity, ctx->csys->reg)) {
		Sys_Printf ("IMUI: invalid widget reference '%s' for '%s'\n",
					panel->reference, panel->name);
		return;
	}
	auto refview = View_FromEntity (ctx->vsys, state->entity);
	auto anchor = View_New (ctx->vsys, refview);
	View_SetPos (anchor, 0, 0);
	View_SetLen (anchor, 0, 0);
	View_SetGravity (anchor, panel->anchor_gravity);
	imui_reference_t reference = {
		.ref_id = anchor.id,
	};
	Ent_SetComponent (ent, c_reference, ctx->vsys.reg, &reference);
}

view_pos_t
IMUI_Dragable (imui_ctx_t *ctx,
			   imui_size_t xsize, int xvalue,
			   imui_size_t ysize, int yvalue,
			   const char *name)
{
	qfZoneScoped (true);
	auto view = sized_view (ctx, xsize, xvalue, ysize, yvalue, true);

	auto state = imui_get_state (ctx, name, view.id);
	int mode = update_hot_active (ctx, state);
	auto delta = check_drag_delta (ctx, state->entity);

	set_fill (ctx, view, ctx->style.foreground.color[mode]);
	return delta;
}

static void
drag_window_tl (view_pos_t delta, imui_window_t *window)
{
	qfZoneScoped (true);
	int x = max (window->xlen - delta.x, 20);
	int y = max (window->ylen - delta.y, 20);

	window->xpos += window->xlen - x;
	window->ypos += window->ylen - y;
	window->xlen = x;
	window->ylen = y;
}

static void
drag_window_tc (view_pos_t delta, imui_window_t *window)
{
	qfZoneScoped (true);
	int y = max (window->ylen - delta.y, 20);

	window->ypos += window->ylen - y;
	window->ylen = y;
}

static void
drag_window_tr (view_pos_t delta, imui_window_t *window)
{
	qfZoneScoped (true);
	int x = max (window->xlen + delta.x, 20);
	int y = max (window->ylen - delta.y, 20);

	window->ypos += window->ylen - y;
	window->xlen = x;
	window->ylen = y;
}

static void
drag_window_cl (view_pos_t delta, imui_window_t *window)
{
	qfZoneScoped (true);
	int x = max (window->xlen - delta.x, 20);

	window->xpos += window->xlen - x;
	window->xlen = x;
}

static void
drag_window_cr (view_pos_t delta, imui_window_t *window)
{
	qfZoneScoped (true);
	int x = max (window->xlen + delta.x, 20);

	window->xlen = x;
}

static void
drag_window_bl (view_pos_t delta, imui_window_t *window)
{
	qfZoneScoped (true);
	int x = max (window->xlen - delta.x, 20);
	int y = max (window->ylen + delta.y, 20);

	window->xpos += window->xlen - x;
	window->xlen = x;
	window->ylen = y;
}

static void
drag_window_bc (view_pos_t delta, imui_window_t *window)
{
	qfZoneScoped (true);
	int y = max (window->ylen + delta.y, 20);

	window->ylen = y;
}

static void
drag_window_br (view_pos_t delta, imui_window_t *window)
{
	qfZoneScoped (true);
	int x = max (window->xlen + delta.x, 20);
	int y = max (window->ylen + delta.y, 20);

	window->xlen = x;
	window->ylen = y;
}

#define drag(c,e,sx,xv,sy,yv,n,p) \
	drag_window_##c (IMUI_Dragable (ctx, sx, xv, sy, yv, \
									va ("%s##drag_" #c #e, n)), p);

int
IMUI_StartPanel (imui_ctx_t *ctx, imui_window_t *panel)
{
	qfZoneScoped (true);
	if (!panel->is_open) {
		return 1;
	}
	auto canvas = Canvas_New (ctx->csys);
	int draw_group = imui_draw_group + panel->group_offset;
	*Canvas_DrawGroup (ctx->csys, canvas) = draw_group;
	auto panel_view = Canvas_GetRootView (ctx->csys, canvas);

	auto panel_name = IMUI_PanelId (ctx, panel);
	DARRAY_APPEND (&ctx->state_stack, ctx->current_state);
	auto state = imui_get_state (ctx, panel_name, panel_view.id);
	panel->state = state->self;
	state->window = panel->self;

	//fetch the stable string (va's result is ephemeral)
	panel_name = state->label;
	state->draw_group = draw_group;
	panel->mode = update_hot_active (ctx, state);

	DARRAY_APPEND (&ctx->parent_stack, ctx->current_parent);

	set_hierarchy_tree_mode (ctx, View_GetRef (panel_view), true);

	grav_t      gravity = grav_northwest;
	if (panel->reference) {
		create_reference_anchor (ctx, canvas, panel);
		gravity = panel->reference_gravity;
	}

	state->first_link = ctx->links.size;
	state->num_links = 0;
	DARRAY_APPEND (&ctx->windows, state);

	if (!state->draw_order) {
		state->draw_order = imui_next_window (ctx);
	}

	auto semantic = panel->auto_fit ? imui_size_fitchildren : imui_size_minimum;

	ctx->current_parent = panel_view;
	*View_Control (panel_view) = (viewcont_t) {
		.gravity = gravity,
		.visible = 1,
		.semantic_x = semantic,
		.semantic_y = semantic,
		.free_x = 1,
		.free_y = 1,
		.vertical = true,
		.active = 1,
	};

	auto bg = ctx->style.background.normal;
	UI_Vertical {
		ctx->style.background.normal = 0;
		if (!panel->auto_fit) {
			IMUI_Layout_SetYSize (ctx, imui_size_expand, 100);
			UI_Horizontal {
				drag (tl,t, imui_size_pixels, 12 << 6,
							imui_size_pixels, 4 << 6, panel_name, panel);
				drag (tc, , imui_size_expand, 100,
							imui_size_pixels, 4 << 6, panel_name, panel);
				drag (tr,t, imui_size_pixels, 12 << 6,
							imui_size_pixels, 4 << 6, panel_name, panel);
			}
		} else {
			IMUI_Spacer (ctx, imui_size_expand, 100, imui_size_pixels, 2 << 6);
		}
		UI_Horizontal {
			if (!panel->auto_fit) {
				IMUI_Layout_SetYSize (ctx, imui_size_expand, 100);
				UI_Vertical {
					drag (tl,s, imui_size_pixels, 4 << 6,
								imui_size_pixels, 8 << 6, panel_name, panel);
					drag (cl, , imui_size_pixels, 4 << 6,
								imui_size_expand, 100, panel_name, panel);
					drag (bl,s, imui_size_pixels, 4 << 6,
								imui_size_pixels, 8 << 6, panel_name, panel);
				}
			} else {
				IMUI_Spacer (ctx, imui_size_pixels, 2 << 6,
								  imui_size_expand, 100);
			}
			UI_Vertical {
				IMUI_Layout_SetXSize (ctx, imui_size_expand, 100);
				panel_view = ctx->current_parent;
			}
			if (!panel->auto_fit) {
				UI_Vertical {
					drag (tr,s, imui_size_pixels, 4 << 6,
								imui_size_pixels, 8 << 6, panel_name, panel);
					drag (cr, , imui_size_pixels, 4 << 6,
								imui_size_expand, 100, panel_name, panel);
					drag (br,s, imui_size_pixels, 4 << 6,
								imui_size_pixels, 8 << 6, panel_name, panel);
				}
			} else {
				IMUI_Spacer (ctx, imui_size_pixels, 2 << 6,
								  imui_size_expand, 100);
			}
		}
		if (!panel->auto_fit) {
			UI_Horizontal {
				drag (bl,b, imui_size_pixels, 12 << 6,
							imui_size_pixels, 4 << 6, panel_name, panel);
				drag (bc, , imui_size_expand, 100,
							imui_size_pixels, 4 << 6, panel_name, panel);
				drag (br,b, imui_size_pixels, 12 << 6,
							imui_size_pixels, 4 << 6, panel_name, panel);
			}
		} else {
			IMUI_Spacer (ctx, imui_size_expand, 100, imui_size_pixels, 2 << 6);
		}
	}
	state->pos = (view_pos_t) {
		.x = panel->xpos,
		.y = panel->ypos,
	};
	state->len = (view_pos_t) {
		.x = panel->xlen,
		.y = panel->ylen,
	};
	state->auto_fit = panel->auto_fit;
	ctx->style.background.normal = bg;
	ctx->current_parent = panel_view;
	ctx->current_state = state;
	state->content = panel_view.id;
	return 0;
}

int
IMUI_ExtendPanel (imui_ctx_t *ctx, const char *panel_name)
{
	qfZoneScoped (true);
	auto state = IMUI_FindState (ctx, panel_name);
	if (!state || !ECS_EntValid (state->entity, ctx->vsys.reg)) {
		return 1;
	}
	DARRAY_APPEND (&ctx->state_stack, ctx->current_state);
	DARRAY_APPEND (&ctx->parent_stack, ctx->current_parent);
	ctx->current_parent = View_FromEntity (ctx->vsys, state->content);
	return 0;
}

void
IMUI_EndPanel (imui_ctx_t *ctx)
{
	qfZoneScoped (true);
	IMUI_PopLayout (ctx);
}

int
IMUI_StartMenu (imui_ctx_t *ctx, imui_window_t *menu, bool vertical)
{
	qfZoneScoped (true);
	menu->parent = ctx->current_menu ? ctx->current_menu->self : 0;
	ctx->current_menu = menu;

	if (menu->parent) {
		auto parent = IMUI_GetWindow (ctx, menu->parent);
		if (!menu->reference) {
			menu->reference = nva ("%s##item:%s", menu->name,
								   parent->name);
		}
		if (parent->is_open) {
			UI_ExtendPanel (IMUI_PanelId (ctx, parent)) {
				if (IMUI_MenuItem (ctx, menu->reference, false)) {
					menu->is_open = true;
				}
			}
		}
	}
	if (!menu->is_open) {
		ctx->current_menu = IMUI_GetWindow (ctx, menu->parent);
		return 1;
	}
	DARRAY_APPEND (&ctx->modal_stack, menu);

	IMUI_StartPanel (ctx, menu);
	auto state = ctx->windows.a[ctx->windows.size - 1];

	auto menu_view = ctx->current_parent;
	if (vertical) {
		IMUI_Layout_SetXSize (ctx, imui_size_fitchildren, 0);
	} else {
		UI_Horizontal {
			IMUI_Layout_SetYSize (ctx, imui_size_fitchildren, 0);
			menu_view = ctx->current_parent;
		}
	}
	ctx->current_parent = menu_view;
	state->content = menu_view.id;
	return 0;
}

void
IMUI_EndMenu (imui_ctx_t *ctx)
{
	qfZoneScoped (true);
	auto menu = ctx->current_menu;
	if (menu->parent) {
		auto parent = IMUI_GetWindow (ctx, menu->parent);
		ctx->current_menu = parent;
	}
	IMUI_PopLayout (ctx);
}

bool
IMUI_MenuItem (imui_ctx_t *ctx, const char *label, bool collapse)
{
	qfZoneScoped (true);
	auto res = IMUI_Button (ctx, label);
	//auto state = ctx->current_state;
	if (res && collapse) {
		for (auto m = ctx->current_menu; m && !m->no_collapse;
			 m = IMUI_GetWindow (ctx, m->parent)) {
			m->is_open = false;
		}
	}
	return res;
}

void
IMUI_TitleBar (imui_ctx_t *ctx, imui_window_t *window)
{
	qfZoneScoped (true);
	auto title_bar = View_New (ctx->vsys, ctx->current_parent);

	auto tb_state = imui_get_state (ctx, va ("###title_bar:%08x",
											 window->self),
									title_bar.id);
	int tb_mode = update_hot_active (ctx, tb_state);

	auto delta = check_drag_delta (ctx, tb_state->entity);
	if (ctx->active == tb_state->entity) {
		IMUI_RaiseWindow (ctx, window);
		window->xpos += delta.x;
		window->ypos += delta.y;
	}

	set_control (ctx, title_bar, true);
	set_expand_x (ctx, title_bar, 100);
	set_fill (ctx, title_bar, ctx->style.foreground.color[tb_mode]);

	const char *name = window->name;
	int len = strlen (name);
	auto title = add_text_str_len (ctx, title_bar, name, len, window->mode);
	View_Control (title)->gravity = grav_north;
}

void
IMUI_CollapseButton (imui_ctx_t *ctx, imui_window_t *window)
{
	qfZoneScoped (true);
	char cbutton = window->is_collapsed ? '>' : 'v';
	if (UI_Button (va ("%c###collapse_%08x", cbutton, window->self))) {
		window->is_collapsed = !window->is_collapsed;
	}
}

void
IMUI_CloseButton (imui_ctx_t *ctx, imui_window_t *window)
{
	qfZoneScoped (true);
	if (UI_Button (va ("X###close_%08x", window->self))) {
		window->is_open = false;
	}
}

int
IMUI_StartWindow (imui_ctx_t *ctx, imui_window_t *window)
{
	qfZoneScoped (true);
	if (!window->is_open) {
		return 1;
	}
	IMUI_StartPanel (ctx, window);
	auto state = ctx->windows.a[ctx->windows.size - 1];

	UI_Horizontal {
		if (window->auto_fit) {
			IMUI_CollapseButton (ctx, window);
		}
		IMUI_TitleBar (ctx, window);
		IMUI_CloseButton (ctx, window);
	}
	state->pos = (view_pos_t) {
		.x = window->xpos,
		.y = window->ypos,
	};
	return 0;
}

void
IMUI_EndWindow (imui_ctx_t *ctx)
{
	qfZoneScoped (true);
	IMUI_PopLayout (ctx);
}

void
IMUI_RaiseWindow (imui_ctx_t *ctx, imui_window_t *window)
{
	qfZoneScoped (true);
	auto state = get_state_from_id (ctx, window->state);
	state->draw_order = imui_ontop;
}

void
IMUI_LowerWindow (imui_ctx_t *ctx, imui_window_t *window)
{
	qfZoneScoped (true);
	auto state = get_state_from_id (ctx, window->state);
	state->draw_order = imui_onbottom;
}

int
IMUI_StartScrollBox (imui_ctx_t *ctx, const char *name)
{
	qfZoneScoped (true);
	auto anchor_view = View_New (ctx->vsys, ctx->current_parent);
	*View_Control (anchor_view) = (viewcont_t) {
		.gravity = grav_northwest,
		.visible = 1,
		.semantic_x = imui_size_expand,
		.semantic_y = imui_size_expand,
		.active = 0,
	};
	auto reg = ctx->csys->reg;
	Ent_SetComponent (anchor_view.id, c_weight_x, reg, &(int) { 100 });
	Ent_SetComponent (anchor_view.id, c_weight_y, reg, &(int) { 100 });

	auto panel = ctx->windows.a[ctx->windows.size - 1];

	auto canvas = Canvas_New (ctx->csys);
	*Canvas_DrawGroup (ctx->csys, canvas) = panel->draw_group;
	auto scroll_box = Canvas_GetRootView (ctx->csys, canvas);

	DARRAY_APPEND (&ctx->state_stack, ctx->current_state);
	auto state = imui_get_state (ctx, name, scroll_box.id);
	update_hot_active (ctx, state);

	DARRAY_APPEND (&ctx->links, state);
	panel->num_links++;

	DARRAY_APPEND (&ctx->scrollboxes, state);

	DARRAY_APPEND (&ctx->parent_stack, ctx->current_parent);

	set_hierarchy_tree_mode (ctx, View_GetRef (scroll_box), true);

	View_Control (anchor_view)->is_link = 1;
	imui_reference_t link = {
		.ref_id = scroll_box.id,
		.ctx = ctx,
	};
	Ent_SetComponent (anchor_view.id, c_reference, anchor_view.reg, &link);
	imui_reference_t anchor = {
		.ref_id = anchor_view.id,
	};
	Ent_SetComponent (scroll_box.id, c_reference, scroll_box.reg, &anchor);

	if (!state->draw_order) {
		state->draw_order = ++ctx->draw_order;
	}

	ctx->current_parent = scroll_box;
	*View_Control (scroll_box) = (viewcont_t) {
		.gravity = grav_northwest,
		.visible = 1,
		.semantic_x = imui_size_pixels,
		.semantic_y = imui_size_pixels,
		.free_x = 1,
		.free_y = 1,
		.vertical = true,
		.active = 1,
	};
	state->content = scroll_box.id;
	return 0;
}

void
IMUI_EndScrollBox (imui_ctx_t *ctx)
{
	qfZoneScoped (true);
	IMUI_PopLayout (ctx);
}

void
IMUI_ScrollBar (imui_ctx_t *ctx, const char *name)
{
	qfZoneScoped (true);
	auto pcont = View_Control (ctx->current_parent);
	// if the current layout is vertical, then the scroll bar will be placed
	// under the previous item (or above the next) and thus should be
	// horizontal, but if the layout is horizontal, then the scroll bar will
	// be paced to the side of the next/previous item and thus should be
	// vertical
	bool vertical = !pcont->vertical;

	IMUI_PushLayout (ctx, vertical);
	auto sb_view = ctx->current_parent;
	if (vertical) {
		IMUI_Layout_SetXSize (ctx, imui_size_pixels, 12 << 6);
	} else {
		IMUI_Layout_SetYSize (ctx, imui_size_pixels, 12 << 6);
	}
	View_Control (sb_view)->active = true;

	auto tt_view = View_New (ctx->vsys, sb_view);
	*View_Control (tt_view) = (viewcont_t) {
		.gravity = grav_northwest,
		.visible = 1,
		.semantic_x = vertical ? imui_size_expand : imui_size_fraction,
		.semantic_y = vertical ? imui_size_fraction : imui_size_expand,
		.free_x = !vertical,
		.free_y = vertical,
		.active = true,
	};
	IMUI_PopLayout (ctx);
	auto sb_state = imui_get_state (ctx, va ("scrollbar#%s", name),
									sb_view.id);
	auto tt_state = imui_get_state (ctx, va ("thumbtab#%s", name),
									tt_view.id);
	int sb_mode = update_hot_active (ctx, sb_state);
	int tt_mode = update_hot_active (ctx, tt_state);
	set_fill (ctx, sb_view, ctx->style.background.color[sb_mode]);
	set_fill (ctx, tt_view, ctx->style.foreground.color[tt_mode]);
	auto scroller = IMUI_FindState (ctx, name);
	if (scroller) {
		auto slen = scroller->len;
		tt_state->fraction.num = vertical ? slen.y : slen.x;
		auto content = IMUI_FindState (ctx, va ("%s#content", name));
		if (content) {
			auto delta = check_drag_delta (ctx, tt_state->entity);
			auto clen = content->len;
			if (vertical && slen.y && clen.y > slen.y) {
				int max = clen.y - slen.y;
				content->pos.y += (int64_t) delta.y * max / slen.y;
				content->pos.y = bound (0, content->pos.y, max);
			} else if (slen.x && clen.x > slen.x) {
				int max = clen.x - slen.x;
				content->pos.x += (int64_t) delta.x * max / slen.x;
				content->pos.x = bound (0, content->pos.x, max);
			}
			auto cpos = content->pos;
			tt_state->fraction.den = vertical ? clen.y : clen.x;
			tt_state->pos = (view_pos_t) {0, 0};
			if (vertical) {
				if (clen.y) {
					tt_state->pos.y = (int64_t) cpos.y * slen.y / clen.y;
				}
			} else {
				if (clen.x) {
					tt_state->pos.x = (int64_t) cpos.x * slen.x / clen.x;
				}
			}
		}
	}
	View_SetPos (tt_view, tt_state->pos.x, tt_state->pos.y);
	imui_frac_t tfrac = tt_state->fraction;
	auto reg = ctx->csys->reg;
	if (vertical) {
		Ent_SetComponent (tt_view.id, c_weight_x, reg, &(int) { 100 });
		Ent_SetComponent (tt_view.id, c_fraction_y, reg, &tfrac);
	} else {
		Ent_SetComponent (tt_view.id, c_fraction_x, reg, &tfrac);
		Ent_SetComponent (tt_view.id, c_weight_y, reg, &(int) { 100 });
	}
}

int
IMUI_StartScroller (imui_ctx_t *ctx)
{
	qfZoneScoped (true);
	auto anchor_view = View_New (ctx->vsys, ctx->current_parent);
	*View_Control (anchor_view) = (viewcont_t) {
		.gravity = grav_northwest,
		.visible = 1,
		.semantic_x = imui_size_expand,
		.semantic_y = imui_size_fitchildren,
		.free_y = 1,
		.vertical = true,
		.active = 1,
		.scroll = 1,
	};
	auto reg = ctx->csys->reg;
	Ent_SetComponent (anchor_view.id, c_weight_x, reg, &(int) { 100 });

	uint32_t    parent = ctx->current_parent.id;
	const char *name = nullptr;
	if (Ent_HasComponent (parent, ecs_name, ctx->csys->reg)) {
		name = *(char **) Ent_GetComponent (parent, ecs_name, ctx->csys->reg);
	}
	DARRAY_APPEND (&ctx->state_stack, ctx->current_state);
	auto state = imui_get_state (ctx, va ("%s#content", name), anchor_view.id);
	update_hot_active (ctx, state);

	// Position the content based on the scroll inputs: pos is the content's
	// pixel in the top-left corner of the scroll box
	View_SetPos (anchor_view, -state->pos.x, -state->pos.y);

	DARRAY_APPEND (&ctx->parent_stack, ctx->current_parent);
	ctx->current_parent = anchor_view;
	return 0;
}

void
IMUI_EndScroller (imui_ctx_t *ctx)
{
	qfZoneScoped (true);
	IMUI_PopLayout (ctx);
	auto state = ctx->current_state;
	auto name = state->label;
	auto content = IMUI_FindState (ctx, va ("%s#content", name));

	if (ctx->scroll == content->entity) {
		auto slen = state->len;
		auto clen = content->len;
		auto max = VP_sub (clen, slen);
		auto delta = VP_mul (content->scroll_scale, ctx->mouse_scroll);
		content->pos = VP_add (content->pos, delta);
		content->pos.x = bound (0, content->pos.x, max.x);
		content->pos.y = bound (0, content->pos.y, max.y);
	}
}

void
IMUI_SetViewPos (imui_ctx_t *ctx, view_pos_t pos)
{
	qfZoneScoped (true);
	uint32_t id = ctx->current_state->entity;
	auto view = View_FromEntity (ctx->vsys, id);
	View_SetPos (view, pos.x, pos.y);
}

void
IMUI_SetViewLen (imui_ctx_t *ctx, view_pos_t len)
{
	qfZoneScoped (true);
	uint32_t id = ctx->current_state->entity;
	auto view = View_FromEntity (ctx->vsys, id);
	View_SetLen (view, len.x, len.y);
}

void
IMUI_SetViewFree (imui_ctx_t *ctx, bool fx, bool fy)
{
	qfZoneScoped (true);
	uint32_t id = ctx->current_state->entity;
	auto view = View_FromEntity (ctx->vsys, id);
	auto control = View_Control (view);
	control->free_x = fx;
	control->free_y = fy;
}

void
IMUI_SetViewGravity (imui_ctx_t *ctx, grav_t gravity)
{
	qfZoneScoped (true);
	uint32_t id = ctx->current_state->entity;
	auto view = View_FromEntity (ctx->vsys, id);
	View_SetGravity (view, gravity);
}
