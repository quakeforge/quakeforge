#ifndef __qwaq_editor_editbuffer_h
#define __qwaq_editor_editbuffer_h

#ifdef __QFCC__
#include <Object.h>
#endif//__QFCC__

typedef struct eb_sel_s {
	unsigned    start;
	unsigned    length;
} eb_sel_t;

typedef struct eb_color_s {
	int         normal;
	int         selected;
} eb_color_t;

#ifdef __QFCC__
typedef @handle msgbuf_h msgbuf_t;

@interface EditBuffer : Object
{
	// interpreted as utf-8
	struct edit_buffer_s *buffer;
@public
	// Default attributes for normal and selected text. Selected is always
	// used for the selection region, but normal is used only if attrs is nil.
	eb_color_t  colors;
	// Per-character attributes. For multi-byte characters, only the first
	// attribute byte is used. Indexes into attr_map if present, otherwise
	// a default mapping puting the attribute into bits 21-28 (attr<<21)
	// will be used.
	EditBuffer *attrs;
	// Indexed by values in attrs. Only bits 21-31 (upper 11 bits) are used
	// and bits 0-20 should be 0 as they're ored into the unicode from buffer.
	// Ignored if attrs is nil.
	uint       *attr_map;
}
+(EditBuffer *)buffer;
+(EditBuffer *)withFile:(string)filename;
-init;
-initWithFile: (string) filename;
- (unsigned) nextChar: (unsigned) charPtr;
- (unsigned) prevChar: (unsigned) charPtr;
- (unsigned) nextNonSpace: (unsigned) charPtr;
- (unsigned) prevNonSpace: (unsigned) charPtr;
- (int) isWord: (unsigned) charPtr;
- (unsigned) nextWord: (unsigned) wordPtr;
- (unsigned) prevWord: (unsigned) wordPtr;
- (unsigned) nextLine: (unsigned) linePtr;
- (unsigned) prevLine: (unsigned) linePtr;
- (unsigned) nextLine: (unsigned) linePtr : (unsigned) count;
- (unsigned) prevLine: (unsigned) linePtr : (unsigned) count;

- (unsigned) charPos: (unsigned) linePtr at: (unsigned) target;
- (unsigned) charPtr: (unsigned) linePtr at: (unsigned) target;

- (eb_sel_t) getWord: (unsigned) wordPtr;
- (eb_sel_t) getLine: (unsigned) linePtr;
- (unsigned) getBOL: (unsigned) linePtr;
- (unsigned) getEOL: (unsigned) linePtr;
- (unsigned) getBOT;
- (unsigned) getEOT;

- (string) readString: (eb_sel_t) selection;
- (int) getChar: (unsigned) charPtr;
- (void) putChar: (int) char at:(unsigned) charPtr;
- (void) insertChar: (int) char at:(unsigned) charPtr;
- (void) insertAttrsAt:(unsigned) charPtr len:(unsigned)count;
- (unsigned) insertMsgBuf: (msgbuf_t) char at:(unsigned) charPtr;
- (void) deleteText: (eb_sel_t) selection;

- (unsigned) countLines: (eb_sel_t) selection;
- (eb_sel_t) search: (eb_sel_t) selection
				for: (string) str
		  direction: (int) dir;
- (eb_sel_t) isearch: (eb_sel_t) selection
				 for: (string) str
		   direction: (int) dir;
- (unsigned) formatLine: (unsigned) linePtr
				   from: (unsigned) xpos
				   into: (int *) buf
				  width: (unsigned) length
			  highlight: (eb_sel_t) selection;

- (BOOL) modified;
- (unsigned) textSize;
- (int) saveFile: (string) fileName;
- (void) highlight: (EditBuffer *)attrs;
@end
#else//__QFCC__

#include "QF/progs/pr_obj.h"

typedef struct qwaq_editbuffer_s {
	pr_id_t     isa;
	pr_ptr_t    buffer;
	eb_color_t  colors;
	pr_ptr_t    attrs;
	pr_ptr_t    attr_map;
} qwaq_editbuffer_t;

#endif//!__QFCC__

#endif//__qwaq_editor_editbuffer_h
