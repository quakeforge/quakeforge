#include <Array.h>

#include <stdlib.h>
#include <dirent.h>
#include <imui.h>
#include <qfs.h>
#include <string.h>
#include "editview.h"
#include "editwindow.h"

void printf(string, ...);

@implementation EditWindow

-initWithFile:(string)filePath ctx:(imui_ctx_t)ctx
{
	window_name = str_hold ("*" + QFS_FileBase (filePath));
	if (!(self = [super initWithContext:ctx name:str_mid (window_name, 1)])) {
		return nil;
	}

	string evname = sprintf ("EditView:%08x", window);
	editView = [[EditView edit:evname file:filePath ctx:ctx] retain];

	IMUI_Window_SetSize (window, {400 << 6, 300 << 6});
	return self;
}

+(EditWindow *) openFile:(string)filePath ctx:(imui_ctx_t)ctx
{
	return [[[self alloc] initWithFile:filePath ctx:ctx]
			autorelease];
}

-(void)dealloc
{
	[editView release];
	IMUI_DeleteWindow (window);
	str_free (window_name);
	[super dealloc];
}

-draw
{
	if (![super draw]) {
		return nil;
	}
	imui_style_t style;
	IMUI_Style_Fetch (IMUI_context, &style);
	string name = str_mid (window_name, [editView modified] ? 0 : 1);
	IMUI_Window_SetName (window, name);
	UI_Window (window) {
		if (IMUI_Window_IsCollapsed (window)) {
			continue;
		}
		UI_Horizontal {
			IMUI_Layout_SetYSize (IMUI_context, imui_size_expand, 100);
			UI_SetFill (style.background.normal);
			[editView draw];
		}
	}
	return self;
}

@end
