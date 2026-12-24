#include <string.h>
#include <input.h>
#include <imui.h>
#include <qfs.h>
#include <QF/keys.h>

#include "debugapp.h"

#include "debugger/debugger.h"

@implementation Locals
-initWithDebugger:(Debugger *)debugger ctx:(imui_ctx_t)ctx
{
	if (!(self = [super initWithContext:ctx name:"Locals"])) {
		return nil;
	}
	imui_ctx = ctx;
	IMUI_Window_SetSize (window, {400 << 6, 300 << 6});
	columns = [[Array array] retain];
	self.debugger = debugger;
	return self;
}

+(Locals *)withDebugger:(Debugger *)debugger ctx:(imui_ctx_t)ctx
{
	return [[[self alloc] initWithDebugger:debugger ctx:ctx] autorelease];
}

-addColumn:(TableColumn *)column
{
	[columns addObject:column];
	return self;
}

-setDataSource:(id<TableDataSource>)dataSource
{
	locals = dataSource;
	return self;
}

static void
draw_locals (Locals *self, imui_ctx_t imui_ctx)
{
	UI_ScrollBox("Locals##Table:scroller") {
		auto sblen = IMUI_State_GetLen (IMUI_context, nil);
		UI_Scroller () {
			int height = IMUI_TextSize (IMUI_context, "X").y;
			IMUI_State_SetScrollScale (IMUI_context, nil, { 0, height });
			uint numCols = [self.columns count];
			uint numRows = [self.locals numberOfRows];
			if (numRows) {
				ivec2 pos = IMUI_State_GetPos (IMUI_context, nil);
				ivec2 len = IMUI_State_GetLen (IMUI_context, nil);
				len.y = numRows * height;
				IMUI_State_SetLen (IMUI_context, nil, len);
				ivec2 delta = { 0, -pos.y % height };
				IMUI_SetViewPos (IMUI_context, delta);
				UI_Horizontal for (uint j = 0; j < numCols; j++) {
					UI_Vertical {
						len = sblen - delta;
						auto col = [self.columns objectAtIndex:j];
						for (uint i = pos.y / height; len.y > 0 && i < numRows;
							 i++, len.y -= height) {
							int row = i;
							auto cell = [self.locals cellForColumn:col row:row];
							UI_Label ([cell format]);
						}
					}
					UI_FlexibleSpace ();
				}
			}
		}
	}
	UI_ScrollBar ("Locals##Table:scroller");
}

-draw
{
	if (![super draw]) {
		return nil;
	}
	imui_style_t style;
	IMUI_Style_Fetch (IMUI_context, &style);
	UI_Window (window) {
		if (IMUI_Window_IsCollapsed (window)) {
			continue;
		}
		IMUI_SetActive (IMUI_context, true);
		IMUI_SetFocus (IMUI_context, true);
		imui_key_t key = {};
		if (IMUI_GetKey (IMUI_context, &key)) {
			[app handleKey:key];
		}
		UI_Horizontal {
			IMUI_Layout_SetYSize (IMUI_context, imui_size_expand, 100);
			UI_SetFill (style.background.normal);
			draw_locals (self, imui_ctx);
		}
	}
	return self;
}

-setApp:(DebugApp *)app
{
	self.app = app;
	return self;
}
@end

@implementation DebugEditor
-initWithFile:(string)filepath ctx:(imui_ctx_t)ctx
{
	if (!(self = [super initWithFile:filepath ctx:ctx])) {
		return nil;
	}
	[editView setKeyHook:self];
	return self;
}

+(DebugEditor *)withFile:(string)filepath ctx:(imui_ctx_t)ctx
{
	return [[[self alloc] initWithFile:filepath ctx:ctx] autorelease];
}

-setApp:(DebugApp *)app
{
	self.app = app;
	return self;
}

-(bool)closed
{
	return !IMUI_Window_IsOpen (window);
}

-gotoLine:(int)line
{
	[editView gotoLine:line];
	return self;
}

-highlightLine
{
	[editView highlightLine];
	return self;
}

-(string)filename
{
	return filename;
}

-setFilename:(string)filename
{
	self.filename = str_hold (filename);
	return self;
}

-(string)filepath
{
	return [editView filepath];
}

-(uvec2)cursor
{
	return [editView cursor];
}

-setDebugger:(Debugger *)debugger
{
	self.debugger = debugger;
	return self;
}

-(bool)handleKey:(imui_key_t)key
{
	if (key.code == QFK_F4) {
		if (![app checkTarget]) {
			return true;
		}
		[debugger gotoCursor:self];
	}
	return [app handleKey:key];
}
@end

@implementation DebugApp
+(imui_window_t *)create_menu:(string)name
{
	auto menu = IMUI_NewWindow (name);
	IMUI_Window_SetOpen (menu, false);
	IMUI_Window_SetGroupOffset (menu, 1);
	IMUI_Window_SetReferenceGravity (menu, grav_northwest);
	IMUI_Window_SetAnchorGravity (menu, grav_southwest);
	IMUI_Window_SetAutoFit (menu, true);
	return menu;
}

static void
hs (imui_ctx_t ctx)
{
	IMUI_Spacer (ctx, imui_size_pixels, 10 << 6, imui_size_expand, 100);
}

-initWithContext:(imui_ctx_t)ctx
{
	if (!(self = [super initWithContext:ctx])) {
		return nil;
	}
	imui_ctx = ctx;
	main_menu = IMUI_NewWindow ("MainMenu");
	IMUI_Window_SetOpen (main_menu, true);
	IMUI_Window_SetNoCollapse (main_menu, true);
	IMUI_Window_SetAutoFit (main_menu, true);

	file_menu = [DebugApp create_menu:"File"];
	window_menu = [DebugApp create_menu:"Window"];

	debug_editors = [[Array array] retain];

	file_window = nil;

	return self;
}

+(DebugApp *) app:(imui_ctx_t)ctx
{
	return [[[DebugApp alloc] initWithContext:ctx] autorelease];
}

-draw
{
	UI_MenuBar (main_menu) {
		UI_Menu (file_menu) {
			if (UI_MenuItem (sprintf ("Open##%p", file_menu))) {
				file_window = [FileWindow openFile:"*.dat" at:"."
									ctx:imui_ctx];
				[file_window setTarget:self];
			}
			if (UI_MenuItem (sprintf ("Quit##%p", file_menu))) {
				quit_editor = true;
			}
		}
		hs (IMUI_context);
		UI_Menu (window_menu) {
			[Window drawMenuItems];
		}
	}
	return self;
}

-(bool) checkTarget
{
	if (!debugger) {
		return false;
	}
	if ([debugger target]) {
		return true;
	}
	qdb_load_progs (program_file);
	return false;
}

-(bool)handleKey:(imui_key_t)key
{
	switch (key.code) {
		case QFK_F7:
			if ([self checkTarget]) {
				[debugger traceInto];
			}
			return true;
		case QFK_F8:
			if ([self checkTarget]) {
				[debugger stepOver];
			}
			return true;
		case QFK_F9:
			if (key.shift & ies_control) {
				if ([self checkTarget]) {
					[debugger run];
				}
				return true;
			}
			break;
	}
	return false;
}

-debugMessage:(int)val
{
	auto target = (qdb_target_t) val;
	auto tgt = [debugger target];
	if (debugger && tgt && tgt != target) {
		obj_error (self, 1, "can't have more than one debugger yet");
	}
	if (!debugger) {
		debugger = [[Debugger withTarget:target sessionManager:self]
					retain];
	} else if (!tgt) {
		[debugger setTarget:target];
	}
	[debugger handleDebugEvent];
	return self;
}

-(void)openFile:(string)path forSave:(bool)forSave
{
	if (forSave) {
	} else {
		//[EditWindow openFile:path ctx:imui_ctx];
		str_hold (path);
		str_free (program_file);
		program_file = path;

		qdb_load_progs (program_file);
		[file_window close];
		file_window = nil;
	}
}

-(id<DebugFile>)showFile:(string)filename path:(string)filepath
{
	for (int i = [debug_editors count]; i-- > 0; ) {
		DebugEditor *de = [debug_editors objectAtIndex:i];
		if ([de filepath] == filepath) {
			[de retain];
			[debug_editors removeObject:de];
			if ([de closed]) {
				// the window was closed, so it needs to be recreated
				[de release];
				break;
			}
			[debug_editors addObject:de];
			[de release];
			[de raise];
			return de;
		}
	}
	DebugEditor *de = [[[DebugEditor withFile:filepath ctx:IMUI_context]
					   setApp:self] setFilename:filename];
	[debug_editors addObject:de];
	return de;
}

-(id<Table>)showData:(string)name for:(Debugger *)debugger
{
	if (name == "Locals") {
		if (!locals) {
			locals = [[Locals withDebugger:debugger ctx:IMUI_context]
					  setApp:self];
		}
		return locals;
	}
	return nil;
}

-terminate:(int)exitCode
{
	printf("Program ended: %d\n", exitCode);
	return self;
}
@end
