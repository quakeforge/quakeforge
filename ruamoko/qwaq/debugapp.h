#include <imui.h>

#include "debugger/debugger.h"

#include "gui/editview.h"
#include "gui/editwindow.h"
#include "gui/filewindow.h"
#include "gui/window.h"
#include "ui/table.h"

#define IMUI_context imui_ctx

void traceon();
void traceoff();
void printf (string fmt, ...);
extern bool quit_editor;

@class Array;
@class DebugApp;

@interface Locals : Window <Table>
{
	imui_ctx_t  imui_ctx;
	DebugApp *app;
	Debugger *debugger;
	Array *columns;
	id<TableDataSource> locals;
}
+(Locals *)withDebugger:(Debugger *)debugger ctx:(imui_ctx_t)ctx;
-setApp:(DebugApp *)app;
@end

@interface DebugEditor : EditWindow <DebugFile, EditViewKeyHook>
{
	DebugApp *app;
	Debugger *debugger;
	string filename;
}
+(DebugEditor *)withFile:(string)filepath ctx:(imui_ctx_t)ctx;
-setApp:(DebugApp *)app;
-(bool)closed;
-(string)filename;
-setFilename:(string)filename;
-(string)filepath;
@end

@interface DebugApp : UI_Object<FileWindow, DebugSession>
{
	imui_ctx_t  imui_ctx;
	imui_window_t *main_menu;
	imui_window_t *file_menu;
	imui_window_t *window_menu;
	FileWindow *file_window;
	Array *debug_editors;
	Locals *locals;
	string program_file;
	Debugger *debugger;
}
+(imui_window_t *)create_menu:(string)name;
+(DebugApp *) app:(imui_ctx_t)ctx;
-draw;
-(bool)checkTarget;
-(bool)handleKey:(imui_key_t)key;
-debugMessage:(int)val;
@end
