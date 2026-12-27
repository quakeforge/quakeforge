#include <AutoreleasePool.h>
#include <plist.h>
#include <string.h>
#include <input.h>
#include <draw.h>

#include "debugapp.h"

void printf (string fmt, ...) = #0;

static string render_graph_cfg =
#embed "config/qwaq-ed-rg.plist"
;

typedef @handle(long) scene_h scene_t;

bool draw_editor_overlay = true;
bool quit_editor = false;

typedef struct component_s component_t;
void init_graphics (plitem_t config, int num_components,
					component_t *components) = #0;
float refresh (scene_t scene) = #0;
void refresh_2d (void (func)(void *data), void *data) = #0;
void setpalette (void *palette, void *colormap) = #0;
void newscene (scene_t scene) = #0;
void setevents (int (func)(struct IE_event_s *, void *), void *data) = #0;
void setctxcbuf (int ctx) = #0;
void addcbuftxt (string txt) = #0;

imui_ctx_t imui_ctx;
#define IMUI_context imui_ctx
imui_window_t *style_editor;

imui_style_t current_style = {
	.background = {
		.normal = 0x14,
		.hot = 0x14,
		.active = 0x14,
	},
	.foreground = {
		.normal = 0x18,
		.hot = 0x1f,
		.active = 0x1c,
	},
	.text = {
		.normal = 0xfd,
		.hot = 0xfe,
		.active = 0xea,
	},
};

double realtime = double (1ul<<32);
float frametime;

@class DebugApp;

static void
color_window (void)
{
	if (!style_editor) {
		style_editor = IMUI_NewWindow ("style");
	}
	static int style_selection;
	static int style_mode;
	static int style_color;
	UI_Window (style_editor) {
		if (IMUI_Window_IsCollapsed (style_editor)) {
			continue;
		}
		UI_Vertical {
			UI_Horizontal {
				UI_FlexibleSpace ();
				UI_Radio (&style_selection, 0, "Background");
				UI_FlexibleSpace ();
				UI_Radio (&style_selection, 1, "Foreground");
				UI_FlexibleSpace ();
				UI_Radio (&style_selection, 2, "Text");
				UI_FlexibleSpace ();
			}
			UI_Horizontal {
				UI_FlexibleSpace ();
				UI_Radio (&style_mode, 0, "Normal");
				UI_FlexibleSpace ();
				UI_Radio (&style_mode, 1, "Hot");
				UI_FlexibleSpace ();
				UI_Radio (&style_mode, 2, "Active");
				UI_FlexibleSpace ();
			}
			if (style_selection == 0) {
				style_color = current_style.background.color[style_mode];
			} else if (style_selection == 1) {
				style_color = current_style.foreground.color[style_mode];
			} else if (style_selection == 2) {
				style_color = current_style.text.color[style_mode];
			}
			imui_style_t style;
			IMUI_Style_Fetch (imui_ctx, &style);
			auto bg_save = style.background.normal;
			auto fg_save = style.foreground.normal;
			UI_Style (nil) for (int y = 0; y < 16; y++) {
				UI_Horizontal for (int x = 0; x < 16; x++) {
					if (!x) UI_FlexibleSpace ();
					int c = y * 16 + x;
					int ic = y * 16 + (15-x);
					style.background.normal = c;
					style.foreground.normal = c == style_color ? c : ic;
					IMUI_Style_Update (imui_ctx, &style);
					UI_Radio (&style_color, c, sprintf ("##color_%x%x", y, x));
					if (x == 15) {
						style.background.normal = bg_save;
						style.foreground.normal = fg_save;
						IMUI_Style_Update (imui_ctx, &style);
						UI_FlexibleSpace ();
					}
				}
			}
		}
		if (style_selection == 0) {
			current_style.background.color[style_mode] = style_color;
		} else if (style_selection == 1) {
			current_style.foreground.color[style_mode] = style_color;
		} else if (style_selection == 2) {
			current_style.text.color[style_mode] = style_color;
		}
	}
}

static void
draw_2d (void *data)
{
	int         width = Draw_Width ();
	int         height = Draw_Height ();

	Draw_String (8, height - 8, sprintf ("%5.2f", frametime*1000));

	if (draw_editor_overlay) {
		IMUI_SetSize (imui_ctx, Draw_Width (), Draw_Height ());
		IMUI_BeginFrame (imui_ctx);
		IMUI_Style_Update (imui_ctx, &current_style);

		auto app = (DebugApp *) data;
		[app draw];
		[Window drawWindows];
		//color_window ();
		IMUI_Draw (imui_ctx);
	}
}

static int
event_handler (IE_event_t *event, void *data)
{
	auto app = (DebugApp *) data;

	switch (event.type) {
	case ie_message:
		// for now, this is always a debugger message
		[app debugMessage:event.message.int_val];
		return event.message.code == 0;
	case ie_mouse:
		return IMUI_ProcessEvent (imui_ctx, event);
	default:
		if (event.type == ie_key
			&& event.key.code == 'x' && (event.key.shift & ies_alt)) {
			quit_editor = true;
			return 1;
		} else if (!IMUI_ProcessEvent (imui_ctx, event)) {
			return IN_Binding_HandleEvent (event);
		}
	}
	return 0;
}

@namespace arp {
	static AutoreleasePool *pool;
	static void start (void) { pool = [[AutoreleasePool alloc] init]; }
	static void end (void) { [pool release]; pool = nil; }
}

static string fontnames[] = {
	"IBM Plex Mono SmBld",
	"Noto Sans Math",
	"Noto Sans Sinhala",
	"Noto Music",
	"DejaVu Sans Mono",
};

int
main (int argc, string *argv)
{
	float early_exit = 0;
	if (argc > 1) {
		early_exit = strtof (argv[1], nil);
	}

	arp.start ();

	plitem_t config = PL_GetPropertyList (render_graph_cfg);
	init_graphics (config, 0, nil);
	PL_Release (config);

	IN_SendConnectedDevices ();

	//Draw_SetScale (1);
	auto fontset = Fontset_Create (fontnames, countof (fontnames));
	imui_ctx = IMUI_NewContext (fontset, 22);

	auto app = [[DebugApp app:imui_ctx] retain];

	arp.end ();
	arp.start ();

	refresh_2d (draw_2d, app);
	setevents (event_handler, app);

	while (!quit_editor) {
		arp.end ();
		arp.start ();

		frametime = refresh (nil);
		realtime += frametime;
		if (early_exit) {
			if (realtime > early_exit + double (1ul<<32)) {
				break;
			}
		}
	}
	[app release];
	arp.end ();
	return 0;
}
