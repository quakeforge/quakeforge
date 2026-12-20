/*
	editbuffer.c

	High level wrapper for TextBuffer_Destroy

	Copyright (C) 2020 Bill Currie <bill@taniwha.org>

	Author: Bill Currie <bill@taniwha.org>
	Date: 2020/03/22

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

#include <wctype.h>
#include <stdlib.h>
#include <string.h>

#include "QF/msg.h"
#include "QF/progs.h"
#include "QF/ruamoko.h"
#include "QF/quakeio.h"

#include "QF/ui/txtbuffer.h"

#include "rua_internal.h"

#include "ruamoko/qwaq/qwaq.h"
#include "ruamoko/qwaq/builtins/syntax.h"
#include "ruamoko/qwaq/editor/editbuffer.h"

#define always_inline inline __attribute__((__always_inline__))

typedef struct unipair_s {
	int         unicode;	// value read
	int         count;		// number of bytes read
} unipair_t;

typedef struct editbuffer_s {
	struct editbuffer_s *next;
	struct editbuffer_s **prev;
	txtbuffer_t *txtbuffer;
	int         modified;
	int         tabSize;
	synstate_t  synstate;
} editbuffer_t;

typedef struct qwaq_ebresources_s {
	progs_t    *pr;
	PR_RESMAP (editbuffer_t) buffers;
	editbuffer_t *buffer_list;
	uint32_t    default_attr_map[256];
} qwaq_ebresources_t;

static editbuffer_t *
editbuffer_new (qwaq_ebresources_t *res)
{
	qfZoneScoped (true);
	editbuffer_t *buffer = PR_RESNEW (res->buffers);
	buffer->next = res->buffer_list;
	buffer->prev = &res->buffer_list;
	if (res->buffer_list) {
		res->buffer_list->prev = &buffer->next;
	}
	res->buffer_list = buffer;
	return buffer;
}

static void
editbuffer_free (qwaq_ebresources_t *res, editbuffer_t *buffer)
{
	qfZoneScoped (true);
	if (buffer->next) {
		buffer->next->prev = buffer->prev;
	}
	*buffer->prev = buffer->next;
	PR_RESFREE (res->buffers, buffer);
}

static void
editbuffer_reset (qwaq_ebresources_t *res)
{
	qfZoneScoped (true);
	PR_RESRESET (res->buffers);
}

static inline editbuffer_t *
editbuffer_get (qwaq_ebresources_t *res, unsigned index)
{
	qfZoneScoped (true);
	return PR_RESGET (res->buffers, index);
}

static inline int __attribute__((pure))
editbuffer_index (qwaq_ebresources_t *res, editbuffer_t *buffer)
{
	qfZoneScoped (true);
	return PR_RESINDEX (res->buffers, buffer);
}

static always_inline editbuffer_t * __attribute__((pure))
get_editbuffer (qwaq_ebresources_t *res, const char *name, int handle)
{
	qfZoneScoped (true);
	editbuffer_t *buffer = editbuffer_get (res, handle);

	if (!buffer || !buffer->txtbuffer) {
		PR_RunError (res->pr, "invalid edit buffer passed to %s", name + 3);
	}
	return buffer;
}

static always_inline int
isword (int c)
{
	qfZoneScoped (true);
	return c >= 128 || c == '_' || iswalnum(c);
}

static always_inline unsigned
spanGap (txtbuffer_t *buffer, unsigned ptr)
{
	qfZoneScoped (true);
	return ptr < buffer->gapOffset ? ptr : ptr + buffer->gapSize;
}

static always_inline byte
getCharRaw (txtbuffer_t *buffer, unsigned ptr)
{
	qfZoneScoped (true);
	return buffer->text[spanGap (buffer, ptr)];
}

static always_inline unipair_t
getChar (txtbuffer_t *buffer, unsigned ptr)
{
	qfZoneScoped (true);
	char *ch = &buffer->text[spanGap (buffer, ptr)];
	if (!(*ch & 0x80)) {
		return (unipair_t) {*ch, 1};
	}
	//NOTE: if the multi-byte char spans the gap, this will break, but it is
	//assumed that such will never happen
	sizebuf_t utf8_sz = {
		.data = (byte *) ch,
		.cursize = buffer->textSize - ptr,
	};
	qmsg_t utf8_msg = {
		.message = &utf8_sz,
	};
	int val = MSG_ReadUTF8 (&utf8_msg);
	return utf8_msg.badread ? (unipair_t) {*ch, 1}
							: (unipair_t) {val, utf8_msg.readcount};
}

static always_inline unsigned
nextChar (txtbuffer_t *buffer, unsigned ptr)
{
	qfZoneScoped (true);
	unipair_t up;
	if (ptr < buffer->textSize
		&& (up = getChar (buffer, ptr)).unicode != '\n') {
		return ptr + up.count;
	}
	return ptr;
}

static always_inline unsigned
prevChar (txtbuffer_t *buffer, unsigned ptr)
{
	qfZoneScoped (true);
	byte c;
	while (ptr > 0
		   && ((c = getCharRaw (buffer, ptr - 1)) & 0xc0) == 0x80
		   && c != '\n') {
		ptr--;
	}
	if (ptr > 0 && getCharRaw (buffer, ptr - 1) != '\n') {
		return ptr - 1;
	}
	return ptr;
}

static always_inline unsigned __attribute__((pure))
nextNonSpace (txtbuffer_t *buffer, unsigned ptr)
{
	qfZoneScoped (true);
	while (ptr < buffer->textSize) {
		auto up = getChar (buffer, ptr);
		if (!iswspace (up.unicode) || up.unicode == '\n') {
			break;
		}
		ptr += up.count;
	}
	return ptr;
}

static always_inline unsigned
prevNonSpace (txtbuffer_t *buffer, unsigned ptr)
{
	qfZoneScoped (true);
	while (ptr > 0) {
		unsigned prev = prevChar (buffer, ptr);
		auto up = getChar (buffer, prev);
		if (!iswspace (up.unicode) || up.unicode == '\n') {
			break;
		}
		ptr = prev;
	}
	return ptr;
}

static always_inline unsigned __attribute__((pure))
nextWord (txtbuffer_t *buffer, unsigned ptr)
{
	qfZoneScoped (true);
	if (buffer->textSize && ptr < buffer->textSize - 1) {
		while (ptr < buffer->textSize) {
			auto up = getChar (buffer, ptr);
			if (!isword (up.unicode)) {
				break;
			}
			ptr += up.count;
		}
		while (ptr < buffer->textSize) {
			auto up = getChar (buffer, ptr);
			if (up.unicode == '\n') {
				return ptr;
			}
			if (isword (up.unicode)) {
				break;
			}
			ptr += up.count;
		}
	}
	return ptr;
}

static always_inline unsigned
prevWord (txtbuffer_t *buffer, unsigned ptr)
{
	qfZoneScoped (true);
	if (ptr > 0) {
		while (ptr > 0) {
			unsigned prev = prevChar (buffer, ptr);
			auto up = getChar (buffer, prev);
			if (up.unicode == '\n') {
				return ptr;
			}
			if (isword (up.unicode)) {
				break;
			}
			ptr = prev;
		}
		while (ptr > 0) {
			unsigned prev = prevChar (buffer, ptr);
			auto up = getChar (buffer, prev);
			if (up.unicode == '\n') {
				return ptr;
			}
			if (!isword (up.unicode)) {
				break;
			}
			ptr = prev;
		}
	}
	return ptr;
}

static always_inline unsigned __attribute__((pure))
nextLine (txtbuffer_t *buffer, unsigned ptr)
{
	qfZoneScoped (true);
	unsigned    oldptr = ptr;
	while (ptr < buffer->textSize && getChar (buffer, ptr++).unicode != '\n') {
	}
	if (ptr == buffer->textSize && ptr > 0
		&& getChar (buffer, ptr - 1).unicode != '\n') {
		return oldptr;
	}
	return ptr;
}

static always_inline unsigned
prevLine (txtbuffer_t *buffer, unsigned ptr)
{
	qfZoneScoped (true);
	if (ptr) {
		ptr--;
		while (ptr > 0 && getCharRaw (buffer, ptr - 1) != '\n') {
			ptr--;
		}
	}
	return ptr;
}

static always_inline unsigned
charPos (txtbuffer_t *buffer, unsigned ptr, unsigned target, int tabSize)
{
	qfZoneScoped (true);
	unsigned    pos = 0;

	while (ptr < target) {
		auto up = getChar (buffer, ptr);
		if (up.unicode == '\t') {
			pos += tabSize - (pos % tabSize) - 1;	// -1 for ++
		}
		pos++;
		ptr += up.count;
	}
	return pos;
}

static always_inline unsigned __attribute__((pure))
charPtr (txtbuffer_t *buffer, unsigned ptr, unsigned target, int tabSize)
{
	qfZoneScoped (true);
	unsigned    pos = 0;
	while (pos < target && ptr < buffer->textSize
		   && getChar (buffer, ptr).unicode != '\n') {
		auto up = getChar (buffer, ptr);
		if (up.unicode == '\t') {
			pos += tabSize - (pos % tabSize) - 1;	// -1 for ++
		}
		pos++;
		ptr += up.count;
	}
	if (pos > target) {
		ptr--;
	}
	return ptr;
}

static always_inline unsigned __attribute__((pure))
getEOW (txtbuffer_t *buffer, unsigned ptr)
{
	qfZoneScoped (true);
	while (ptr < buffer->textSize) {
		auto up = getChar (buffer, ptr);
		if (!isword (up.unicode)) {
			break;
		}
		ptr += up.count;
	}
	return ptr;
}

static always_inline unsigned
getBOW (txtbuffer_t *buffer, unsigned ptr)
{
	qfZoneScoped (true);
	while (ptr > 0) {
		unsigned prev = prevChar (buffer, ptr);
		auto up = getChar (buffer, prev);
		if (!isword (up.unicode)) {
			break;
		}
		ptr = prev;
	}
	return ptr;
}

static always_inline unsigned __attribute__((pure))
getEOL (txtbuffer_t *buffer, unsigned ptr)
{
	qfZoneScoped (true);
	while (ptr < buffer->textSize) {
		auto up = getChar (buffer, ptr);
		if (up.unicode == '\n') {
			break;
		}
		ptr += up.count;
	}
	return ptr;
}

static always_inline void
readString (txtbuffer_t *buffer, eb_sel_t *sel, char *str)
{
	qfZoneScoped (true);
	unsigned    start = sel->start;
	unsigned    length = sel->length;
	unsigned    end = sel->start + sel->length;
	const char *ptr = buffer->text + spanGap (buffer, start);
	if ((start < buffer->gapOffset && end <= buffer->gapOffset)
		|| start > buffer->gapOffset) {
		memcpy (str, ptr, length);
	} else {
		length = buffer->gapOffset - start;
		memcpy (str, ptr, length);
		str += length;
		ptr += length + buffer->gapOffset;
		memcpy (str, ptr, sel->length - length);
	}
}

static always_inline unsigned
getBOL (txtbuffer_t *buffer, unsigned ptr)
{
	qfZoneScoped (true);
	while (ptr > 0) {
		char        c = getCharRaw (buffer, ptr - 1);
		if (c == '\n') {
			break;
		}
		ptr--;
	}
	return ptr;
}

static always_inline unsigned
_countLines (txtbuffer_t *buffer, unsigned start, unsigned len)
{
	qfZoneScoped (true);
	unsigned    count = 0;
	char       *ptr = buffer->text + start;

	while (len-- > 0) {
		count += *ptr++ == '\n';
	}
	return count;
}

static always_inline unsigned
countLines (txtbuffer_t *buffer, unsigned start, unsigned len)
{
	qfZoneScoped (true);
	if (start < buffer->gapOffset) {
		if (start + len <= buffer->gapOffset) {
			return _countLines (buffer, start, len);
		} else {
			return _countLines (buffer, start, buffer->gapOffset - start)
				 + _countLines (buffer, buffer->gapOffset + buffer->gapSize,
								len - (buffer->gapOffset - start));
		}
	} else {
		return _countLines (buffer, start + buffer->gapSize, len);
	}
}

static const char *
_search (txtbuffer_t *buffer, const char *ptr, unsigned len,
		 const char *str, unsigned slen, int dir,
		 int (*cmp)(const char *, const char *, size_t))
{
	qfZoneScoped (true);
	while (len-- > 0) {
		if (*ptr == *str) {
			unsigned    offset = ptr - buffer->text;
			if (offset > buffer->gapOffset
				|| offset + slen < buffer->gapOffset) {
				// search does not span gap
				if (cmp (ptr, str, slen) == 0) {
					return ptr;
				}
			} else {
				// search spans gap
				unsigned    l = buffer->gapOffset - offset;
				if (cmp (ptr, str, l) == 0
					&& cmp (ptr + l + buffer->gapSize,
							str + l, slen - l) == 0) {
					return ptr;
				}
			}
		} else {
			ptr += dir;
		}
	}
	return 0;
}

static int
search (txtbuffer_t *buffer, const eb_sel_t *sel, const char *str, int dir,
		eb_sel_t *find, int (*cmp)(const char *, const char *, size_t))
{
	qfZoneScoped (true);
	unsigned    start = sel->start;
	unsigned    slen = strlen (str);
	unsigned    end = start + sel->length - slen;
	const char *found = 0;

	find->start = 0;
	find->length = 0;

	if (sel->length >= slen) {
		if (dir < 0) {
			const char *s = buffer->text + spanGap (buffer, end);
			if ((start < buffer->gapOffset && end <= buffer->gapOffset)
				|| start > buffer->gapOffset) {
				found = _search (buffer, s, end - start, str, slen, -1, cmp);
			} else {
				unsigned    l = end - (buffer->gapOffset + buffer->gapSize);
				found = _search (buffer, s, l, str, slen, 1, cmp);
				if (!found) {
					s -= l + buffer->gapSize;
					l = buffer->gapOffset - start;
					found = _search (buffer, s, l, str, slen, 1, cmp);
				}
			}
		} else {
			const char *s = buffer->text + spanGap (buffer, start);
			if ((start < buffer->gapOffset && end <= buffer->gapOffset)
				|| start > buffer->gapOffset) {
				found = _search (buffer, s, end - start, str, slen, 1, cmp);
			} else {
				unsigned    l = buffer->gapOffset - start;
				found = _search (buffer, s, l, str, slen, 1, cmp);
				if (!found) {
					s += l + buffer->gapSize;
					l = end - start - l;
					found = _search (buffer, s, l, str, slen, 1, cmp);
				}
			}
		}
	}
	if (found) {
		unsigned    offset = found - buffer->text;
		if (offset > buffer->gapOffset) {
			offset -= buffer->gapSize;
		}
		find->start = offset;
		find->length = slen;
		return 1;
	}
	return 0;
}

static int
saveFile (txtbuffer_t *buffer, const char *filename)
{
	qfZoneScoped (true);
	QFile       *file = Qopen (filename, "wt");

	if (file) {
		if (buffer->textSize <= buffer->gapOffset) {
			Qwrite (file, buffer->text, buffer->textSize);
		} else {
			unsigned offset = buffer->gapOffset + buffer->gapSize;
			unsigned len = buffer->textSize - buffer->gapOffset;
			Qwrite (file, buffer->text, buffer->gapOffset);
			Qwrite (file, buffer->text + offset, len);
		}
		Qclose (file);
		return 1;
	}
	return 0;
}

static int
loadFile (txtbuffer_t *buffer, const char *filename)
{
	qfZoneScoped (true);
	QFile      *file = Qopen (filename, "rtz");
	char       *dst;
	unsigned    len;

	if (file) {
		len = Qfilesize (file);
		// ensure buffer is empty
		TextBuffer_DeleteAt (buffer, 0, buffer->textSize);
		dst = TextBuffer_OpenGap (buffer, 0, len);
		Qread (file, dst, len);

		buffer->textSize += len;
		buffer->gapOffset += len;
		buffer->gapSize -= len;

		Qclose (file);
		return 1;
	}
	return 0;
}

static unsigned
formatLineAttr (txtbuffer_t *buffer, unsigned linePtr, unsigned xpos,
				int *dst, unsigned length, eb_sel_t *selection,
				eb_color_t *colors, int tabSize,
				txtbuffer_t *attrs, uint32_t *attr_map)
{
	qfZoneScoped (true);
	unsigned    pos = 0;
	unsigned    ptr = linePtr;
	unsigned    sels = selection->start;
	unsigned    sele = selection->start + selection->length;
	int         coln = (colors->normal & ~0x1fffff);
	int         cols = (colors->selected & ~0x1fffff);
	int         col;
	int         c = 0;
	int         count;
	int        *startdst = dst;
	int         startlen = length;

	//skip hidden text at the begining of the line
	while (pos < xpos && ptr < buffer->textSize) {
		// pick up the attribute in case the char is a tab that spans the edge
		coln = attr_map[(byte) attrs->text[spanGap (attrs, ptr)]];
		auto up = getChar (buffer, ptr);
		if (up.unicode == '\n') {
			break;
		}
		if (up.unicode == '\t') {
			pos += tabSize - (pos % tabSize) - 1;	// -1 for ++
		}
		pos++;
		ptr += up.count;
	}
	//blast out any remaining space from a tab
	col = ptr >= sels && ptr < sele ? cols : coln;
	while (xpos < pos && length > 0) {
		*dst++ = col | ' ';
		length--;
		xpos++;
	}
	while (length > 0 && ptr < buffer->textSize) {
		// only the first attribute of multi-byte chars matters
		coln = attr_map[(byte) attrs->text[spanGap (attrs, ptr)]];
		col = ptr >= sels && ptr < sele ? cols : coln;
		auto up = getChar (buffer, ptr);
		ptr += up.count;
		c = up.unicode;
		if (c == '\n') {
			break;
		}
		count = 1;
		if (c == '\t') {
			c = ' ';
			count = tabSize - (pos % tabSize);
		}
		// loop for expanding tabs, otherwise just once
		while (length > 0 && count-- > 0) {
			*dst++ = col | c;
			pos++;
			length--;
		}
	}
	// advance to the next line for sequential format calls
	while (c != '\n' && ptr < buffer->textSize) {
		auto up = getChar (buffer, ptr);
		ptr += up.count;
		c = up.unicode;
	}
	// fill end of line with space
	coln = (colors->normal & ~0x1fffff);
	while (length-- > 0) {
		*dst++ = col | ' ';
	}
	if (dst - startdst > startlen) {
		Sys_Error ("formatLineAttr wrote too much: %zd %u %d",
				   dst - startdst, startlen, length);
	}
	return ptr;
}

static unsigned
formatLine (txtbuffer_t *buffer, unsigned linePtr, unsigned xpos,
			int *dst, unsigned length, eb_sel_t *selection, eb_color_t *colors,
			int tabSize)
{
	qfZoneScoped (true);
	unsigned    pos = 0;
	unsigned    ptr = linePtr;
	unsigned    sels = selection->start;
	unsigned    sele = selection->start + selection->length;
	int         coln = (colors->normal & ~0xff);
	int         cols = (colors->selected & ~0xff);
	int         col;
	int         c = 0;
	int         count;
	int        *startdst = dst;
	int         startlen = length;

	//skip hidden text at the begining of the line
	while (pos < xpos && ptr < buffer->textSize) {
		auto up = getChar (buffer, ptr);
		if (up.unicode == '\n') {
			break;
		}
		if (up.unicode == '\t') {
			pos += tabSize - (pos % tabSize) - 1;	// -1 for ++
		}
		pos++;
		ptr += up.count;
	}
	//blast out any remaining space from a tab
	col = ptr >= sels && ptr < sele ? cols : coln;
	while (xpos < pos && length > 0) {
		*dst++ = col | ' ';
		length--;
		xpos++;
	}
	while (length > 0 && ptr < buffer->textSize) {
		col = ptr >= sels && ptr < sele ? cols : coln;
		auto up = getChar (buffer, ptr);
		ptr += up.count;
		c = up.unicode;
		if (c == '\n') {
			break;
		}
		count = 1;
		if (c == '\t') {
			c = ' ';
			count = tabSize - (pos % tabSize);
		}
		// loop for expanding tabs, otherwise just once
		while (length > 0 && count-- > 0) {
			*dst++ = col | c;
			pos++;
			length--;
		}
	}
	// advance to the next line for sequential format calls
	while (c != '\n' && ptr < buffer->textSize) {
		auto up = getChar (buffer, ptr);
		ptr += up.count;
		c = up.unicode;
	}
	// fill end of line with space
	while (length-- > 0) {
		*dst++ = col | ' ';
	}
	if (dst - startdst > startlen) {
		Sys_Error ("formatLine wrote too much: %zd %u %d",
				   dst - startdst, startlen, length);
	}
	return ptr;
}

//===
#define bi(x) static void bi_##x (progs_t *pr, void *_res)

bi(_c_EditBuffer__initialize)
{
	qwaq_ebresources_t *res = _res;
	qfZoneScoped (true);
	for (uint32_t i = 0; i < countof (res->default_attr_map); i++) {
		res->default_attr_map[i] = i << 21;
	}
}

bi(_i_EditBuffer__init)
{
	qfZoneScoped (true);
	qwaq_ebresources_t *res = _res;
	__auto_type self = &P_STRUCT (pr, qwaq_editbuffer_t, 0);
	// [super init];
	RUA_obj_increment_retaincount (pr, pr->pr_objective_resources);
	txtbuffer_t *txtbuffer = TextBuffer_Create ();
	editbuffer_t *buffer = editbuffer_new (res);

	buffer->txtbuffer = txtbuffer;
	buffer->tabSize = 4; // FIXME

	self->buffer = editbuffer_index (res, buffer);
	R_INT (pr) = PR_SetPointer (pr, self);
}

bi(_i_EditBuffer__initWithFile_)
{
	qfZoneScoped (true);
	qwaq_ebresources_t *res = _res;
	__auto_type self = &P_STRUCT (pr, qwaq_editbuffer_t, 0);
	// [super init];
	RUA_obj_increment_retaincount (pr, pr->pr_objective_resources);
	const char *filename = P_GSTRING (pr, 2);
	txtbuffer_t *txtbuffer = TextBuffer_Create ();
	editbuffer_t *buffer = editbuffer_new (res);

	buffer->txtbuffer = txtbuffer;
	buffer->tabSize = 4; // FIXME

	loadFile (buffer->txtbuffer, filename);
	buffer->modified = 0;

	self->buffer = editbuffer_index (res, buffer);
	R_INT (pr) = PR_SetPointer (pr, self);
}

bi(_i_EditBuffer__dealloc)
{
	qfZoneScoped (true);
	qwaq_ebresources_t *res = _res;
	__auto_type self = &P_STRUCT (pr, qwaq_editbuffer_t, 0);
	int         buffer_id = self->buffer;
	editbuffer_t *buffer = get_editbuffer (res, __FUNCTION__, buffer_id);

	TextBuffer_Destroy (buffer->txtbuffer);
	editbuffer_free (res, buffer);
}

bi(_i_EditBuffer__nextChar_)
{
	qfZoneScoped (true);
	qwaq_ebresources_t *res = _res;
	int         buffer_id = P_STRUCT (pr, qwaq_editbuffer_t, 0).buffer;
	editbuffer_t *buffer = get_editbuffer (res, __FUNCTION__, buffer_id);
	unsigned    ptr = P_UINT (pr, 2);

	R_INT (pr) = nextChar (buffer->txtbuffer, ptr);
}

bi(_i_EditBuffer__prevChar_)
{
	qfZoneScoped (true);
	qwaq_ebresources_t *res = _res;
	int         buffer_id = P_STRUCT (pr, qwaq_editbuffer_t, 0).buffer;
	editbuffer_t *buffer = get_editbuffer (res, __FUNCTION__, buffer_id);
	unsigned    ptr = P_UINT (pr, 2);

	R_INT (pr) = prevChar (buffer->txtbuffer, ptr);
}

bi(_i_EditBuffer__nextNonSpace_)
{
	qfZoneScoped (true);
	qwaq_ebresources_t *res = _res;
	int         buffer_id = P_STRUCT (pr, qwaq_editbuffer_t, 0).buffer;
	editbuffer_t *buffer = get_editbuffer (res, __FUNCTION__, buffer_id);
	unsigned    ptr = P_UINT (pr, 2);

	R_INT (pr) = nextNonSpace (buffer->txtbuffer, ptr);
}

bi(_i_EditBuffer__prevNonSpace_)
{
	qfZoneScoped (true);
	qwaq_ebresources_t *res = _res;
	int         buffer_id = P_STRUCT (pr, qwaq_editbuffer_t, 0).buffer;
	editbuffer_t *buffer = get_editbuffer (res, __FUNCTION__, buffer_id);
	unsigned    ptr = P_UINT (pr, 2);

	R_INT (pr) = prevNonSpace (buffer->txtbuffer, ptr);
}

bi(_i_EditBuffer__isWord_)
{
	qfZoneScoped (true);
	qwaq_ebresources_t *res = _res;
	int         buffer_id = P_STRUCT (pr, qwaq_editbuffer_t, 0).buffer;
	editbuffer_t *buffer = get_editbuffer (res, __FUNCTION__, buffer_id);
	unsigned    ptr = P_UINT (pr, 2);

	R_INT (pr) = isword (getChar (buffer->txtbuffer, ptr).unicode);
}

bi(_i_EditBuffer__nextWord_)
{
	qfZoneScoped (true);
	qwaq_ebresources_t *res = _res;
	int         buffer_id = P_STRUCT (pr, qwaq_editbuffer_t, 0).buffer;
	editbuffer_t *buffer = get_editbuffer (res, __FUNCTION__, buffer_id);
	unsigned    ptr = P_UINT (pr, 2);

	R_INT (pr) = nextWord (buffer->txtbuffer, ptr);
}

bi(_i_EditBuffer__prevWord_)
{
	qfZoneScoped (true);
	qwaq_ebresources_t *res = _res;
	int         buffer_id = P_STRUCT (pr, qwaq_editbuffer_t, 0).buffer;
	editbuffer_t *buffer = get_editbuffer (res, __FUNCTION__, buffer_id);
	unsigned    ptr = P_UINT (pr, 2);

	R_INT (pr) = prevWord (buffer->txtbuffer, ptr);
}

bi(_i_EditBuffer__nextLine_)
{
	qfZoneScoped (true);
	qwaq_ebresources_t *res = _res;
	int         buffer_id = P_STRUCT (pr, qwaq_editbuffer_t, 0).buffer;
	editbuffer_t *buffer = get_editbuffer (res, __FUNCTION__, buffer_id);
	unsigned    ptr = P_UINT (pr, 2);

	R_INT (pr) = nextLine (buffer->txtbuffer, ptr);
}

bi(_i_EditBuffer__prevLine_)
{
	qfZoneScoped (true);
	qwaq_ebresources_t *res = _res;
	int         buffer_id = P_STRUCT (pr, qwaq_editbuffer_t, 0).buffer;
	editbuffer_t *buffer = get_editbuffer (res, __FUNCTION__, buffer_id);
	unsigned    ptr = P_UINT (pr, 2);

	R_INT (pr) = prevLine (buffer->txtbuffer, ptr);
}

bi(_i_EditBuffer__nextLine__)
{
	qfZoneScoped (true);
	qwaq_ebresources_t *res = _res;
	int         buffer_id = P_STRUCT (pr, qwaq_editbuffer_t, 0).buffer;
	editbuffer_t *buffer = get_editbuffer (res, __FUNCTION__, buffer_id);
	unsigned    ptr = P_UINT (pr, 2);
	unsigned    count = P_UINT (pr, 3);

	while (count-- > 0) {
		unsigned    oldptr = ptr;
		ptr = nextLine (buffer->txtbuffer, ptr);
		if (ptr == buffer->txtbuffer->textSize && ptr > 0
			&& getChar (buffer->txtbuffer, ptr - 1).unicode != '\n') {
			ptr = oldptr;
			break;
		}
	}
	R_INT (pr) = ptr;
}

bi(_i_EditBuffer__prevLine__)
{
	qfZoneScoped (true);
	qwaq_ebresources_t *res = _res;
	int         buffer_id = P_STRUCT (pr, qwaq_editbuffer_t, 0).buffer;
	editbuffer_t *buffer = get_editbuffer (res, __FUNCTION__, buffer_id);
	unsigned    ptr = P_UINT (pr, 2);
	unsigned    count = P_UINT (pr, 3);

	while (ptr && count-- > 0) {
		ptr = prevLine (buffer->txtbuffer, ptr);
	}
	R_INT (pr) = ptr;
}

bi(_i_EditBuffer__charPos_at_)
{
	qfZoneScoped (true);
	qwaq_ebresources_t *res = _res;
	int         buffer_id = P_STRUCT (pr, qwaq_editbuffer_t, 0).buffer;
	editbuffer_t *buffer = get_editbuffer (res, __FUNCTION__, buffer_id);
	unsigned    ptr = P_UINT (pr, 2);
	unsigned    target = P_UINT (pr, 3);
	int         tabSize = buffer->tabSize;

	R_INT (pr) = charPos (buffer->txtbuffer, ptr, target, tabSize);
}

bi(_i_EditBuffer__charPtr_at_)
{
	qfZoneScoped (true);
	qwaq_ebresources_t *res = _res;
	int         buffer_id = P_STRUCT (pr, qwaq_editbuffer_t, 0).buffer;
	editbuffer_t *buffer = get_editbuffer (res, __FUNCTION__, buffer_id);
	unsigned    ptr = P_UINT (pr, 2);
	unsigned    target = P_UINT (pr, 3);
	int         tabSize = buffer->tabSize;

	R_INT (pr) = charPtr (buffer->txtbuffer, ptr, target, tabSize);
}

bi(_i_EditBuffer__getWord_)
{
	qfZoneScoped (true);
	qwaq_ebresources_t *res = _res;
	int         buffer_id = P_STRUCT (pr, qwaq_editbuffer_t, 0).buffer;
	editbuffer_t *buffer = get_editbuffer (res, __FUNCTION__, buffer_id);
	unsigned    ptr = P_UINT (pr, 2);
	unsigned    s = getBOW (buffer->txtbuffer, ptr);
	unsigned    e = getEOW (buffer->txtbuffer, ptr);

	R_PACKED (pr, eb_sel_t).start = s;
	R_PACKED (pr, eb_sel_t).length = e - s;
}

bi(_i_EditBuffer__getLine_)
{
	qfZoneScoped (true);
	qwaq_ebresources_t *res = _res;
	int         buffer_id = P_STRUCT (pr, qwaq_editbuffer_t, 0).buffer;
	editbuffer_t *buffer = get_editbuffer (res, __FUNCTION__, buffer_id);
	unsigned    ptr = P_UINT (pr, 2);
	unsigned    s = getBOL (buffer->txtbuffer, ptr);
	unsigned    e = getEOL (buffer->txtbuffer, ptr);

	R_PACKED (pr, eb_sel_t).start = s;
	R_PACKED (pr, eb_sel_t).length = e - s;
}

bi(_i_EditBuffer__getBOL_)
{
	qfZoneScoped (true);
	qwaq_ebresources_t *res = _res;
	int         buffer_id = P_STRUCT (pr, qwaq_editbuffer_t, 0).buffer;
	editbuffer_t *buffer = get_editbuffer (res, __FUNCTION__, buffer_id);
	unsigned    ptr = P_UINT (pr, 2);

	R_INT (pr) = getBOL (buffer->txtbuffer, ptr);
}

bi(_i_EditBuffer__getEOL_)
{
	qfZoneScoped (true);
	qwaq_ebresources_t *res = _res;
	int         buffer_id = P_STRUCT (pr, qwaq_editbuffer_t, 0).buffer;
	editbuffer_t *buffer = get_editbuffer (res, __FUNCTION__, buffer_id);
	unsigned    ptr = P_UINT (pr, 2);

	R_INT (pr) = getEOL (buffer->txtbuffer, ptr);
}

bi(_i_EditBuffer__getBOT)
{
	qfZoneScoped (true);
	//qwaq_ebresources_t *res = _res;
	//int         buffer_id = P_STRUCT (pr, qwaq_editbuffer_t, 0).buffer;
	//editbuffer_t *buffer = get_editbuffer (res, __FUNCTION__, buffer_id);

	R_INT (pr) = 0;
}

bi(_i_EditBuffer__getEOT)
{
	qfZoneScoped (true);
	qwaq_ebresources_t *res = _res;
	int         buffer_id = P_STRUCT (pr, qwaq_editbuffer_t, 0).buffer;
	editbuffer_t *buffer = get_editbuffer (res, __FUNCTION__, buffer_id);

	R_INT (pr) = buffer->txtbuffer->textSize;
}

bi(_i_EditBuffer__readString_)
{
	qfZoneScoped (true);
	qwaq_ebresources_t *res = _res;
	int         buffer_id = P_STRUCT (pr, qwaq_editbuffer_t, 0).buffer;
	editbuffer_t *buffer = get_editbuffer (res, __FUNCTION__, buffer_id);
	__auto_type selection = &P_PACKED (pr, eb_sel_t, 2);

	char       *str = alloca (selection->length + 1);
	str[selection->length] = 0;
	readString (buffer->txtbuffer, selection, str);

	RETURN_STRING (pr, str);
}

bi(_i_EditBuffer__getChar_)
{
	qfZoneScoped (true);
	qwaq_ebresources_t *res = _res;
	int         buffer_id = P_STRUCT (pr, qwaq_editbuffer_t, 0).buffer;
	editbuffer_t *buffer = get_editbuffer (res, __FUNCTION__, buffer_id);
	unsigned    ptr = P_UINT (pr, 2);

	if (ptr >= buffer->txtbuffer->textSize) {
		PR_RunError (pr, "EditBuffer: character index out of bounds\n");
	}
	R_INT (pr) = getChar (buffer->txtbuffer, ptr).unicode;
}

bi(_i_EditBuffer__putChar_at_)
{
	qfZoneScoped (true);
	qwaq_ebresources_t *res = _res;
	int         buffer_id = P_STRUCT (pr, qwaq_editbuffer_t, 0).buffer;
	editbuffer_t *buffer = get_editbuffer (res, __FUNCTION__, buffer_id);
	int         chr = P_UINT (pr, 2);
	unsigned    ptr = P_UINT (pr, 3);

	if (ptr >= buffer->txtbuffer->textSize) {
		PR_RunError (pr, "EditBuffer: character index out of bounds\n");
	}
	buffer->txtbuffer->text[spanGap (buffer->txtbuffer, ptr)] = chr;
}

bi(_i_EditBuffer__insertChar_at_)
{
	qfZoneScoped (true);
	qwaq_ebresources_t *res = _res;
	int         buffer_id = P_STRUCT (pr, qwaq_editbuffer_t, 0).buffer;
	editbuffer_t *buffer = get_editbuffer (res, __FUNCTION__, buffer_id);
	char        chr = P_UINT (pr, 2);
	unsigned    ptr = P_UINT (pr, 3);

	if (ptr > buffer->txtbuffer->textSize) {
		PR_RunError (pr, "EditBuffer: character index out of bounds\n");
	}
	TextBuffer_InsertAt (buffer->txtbuffer, ptr, &chr, 1);
	buffer->modified = 1;
}

bi(_i_EditBuffer__insertAttrsAt_len_)
{
	qfZoneScoped (true);
	qwaq_ebresources_t *res = _res;
	int         buffer_id = P_STRUCT (pr, qwaq_editbuffer_t, 0).buffer;
	editbuffer_t *buffer = get_editbuffer (res, __FUNCTION__, buffer_id);
	unsigned    ptr = P_UINT (pr, 2);
	unsigned    count = P_UINT (pr, 3);

	if (ptr > buffer->txtbuffer->textSize) {
		PR_RunError (pr, "EditBuffer: character index out of bounds\n");
	}
	while (count-- > 0) {
		char        ch = 0;
		TextBuffer_InsertAt (buffer->txtbuffer, ptr++, &ch, 1);
	}
	buffer->modified = 1;
}

bi(_i_EditBuffer__insertMsgBuf_at_)
{
	qfZoneScoped (true);
	qwaq_ebresources_t *res = _res;
	int         buffer_id = P_STRUCT (pr, qwaq_editbuffer_t, 0).buffer;
	editbuffer_t *buffer = get_editbuffer (res, __FUNCTION__, buffer_id);
	int         msgbuf = P_INT (pr, 2);
	unsigned    ptr = P_UINT (pr, 3);
	auto        sizebuf = MsgBuf_GetSizebuf (pr, msgbuf);

	if (ptr > buffer->txtbuffer->textSize) {
		PR_RunError (pr, "EditBuffer: character index out of bounds\n");
	}
	auto data = (char *) sizebuf->data;
	unsigned len = sizebuf->cursize - 1;
	TextBuffer_InsertAt (buffer->txtbuffer, ptr, data, len);
	buffer->modified = 1;
	R_UINT (pr) = countLines (buffer->txtbuffer, ptr, len);
}

bi(_i_EditBuffer__deleteText_)
{
	qfZoneScoped (true);
	qwaq_ebresources_t *res = _res;
	int  buffer_id = P_STRUCT (pr, qwaq_editbuffer_t, 0).buffer;
	auto buffer = get_editbuffer (res, __FUNCTION__, buffer_id);
	auto sel = &P_PACKED (pr, eb_sel_t, 2);

	if (sel->start > buffer->txtbuffer->textSize) {
		PR_RunError (pr, "EditBuffer: character index out of bounds\n");
	}
	TextBuffer_DeleteAt (buffer->txtbuffer, sel->start, sel->length);
	buffer->modified = 1;
}

bi(_i_EditBuffer__countLines_)
{
	qfZoneScoped (true);
	qwaq_ebresources_t *res = _res;
	int         buffer_id = P_STRUCT (pr, qwaq_editbuffer_t, 0).buffer;
	editbuffer_t *buffer = get_editbuffer (res, __FUNCTION__, buffer_id);
	__auto_type selection = &P_PACKED (pr, eb_sel_t, 2);

	R_INT (pr) = countLines (buffer->txtbuffer,
							 selection->start, selection->length);
}

bi(_i_EditBuffer__search_for_direction_)
{
	qfZoneScoped (true);
	qwaq_ebresources_t *res = _res;
	int         buffer_id = P_STRUCT (pr, qwaq_editbuffer_t, 0).buffer;
	editbuffer_t *buffer = get_editbuffer (res, __FUNCTION__, buffer_id);
	__auto_type selection = &P_PACKED (pr, eb_sel_t, 2);
	const char *str = P_GSTRING (pr, 3);
	int         dir = P_INT (pr, 4);

	search (buffer->txtbuffer, selection, str, dir, &R_PACKED (pr, eb_sel_t),
			strncmp);
}

bi(_i_EditBuffer__isearch_for_direction_)
{
	qfZoneScoped (true);
	qwaq_ebresources_t *res = _res;
	int         buffer_id = P_STRUCT (pr, qwaq_editbuffer_t, 0).buffer;
	editbuffer_t *buffer = get_editbuffer (res, __FUNCTION__, buffer_id);
	__auto_type selection = &P_PACKED (pr, eb_sel_t, 2);
	const char *str = P_GSTRING (pr, 3);
	int         dir = P_INT (pr, 4);

	search (buffer->txtbuffer, selection, str, dir, &R_PACKED (pr, eb_sel_t),
			strncasecmp);
}

bi(_i_EditBuffer__formatLine_from_into_width_highlight_)
{
	qfZoneScoped (true);
	qwaq_ebresources_t *res = _res;
	auto        eb = &P_STRUCT (pr, qwaq_editbuffer_t, 0);
	auto        buffer = get_editbuffer (res, __FUNCTION__, eb->buffer);
	unsigned    linePtr = P_UINT (pr, 2);
	unsigned    xpos = P_UINT (pr, 3);
	auto        dst = (int *) P_GPOINTER (pr, 4);
	unsigned    length = P_UINT (pr, 5);
	auto        selection = &P_PACKED (pr, eb_sel_t, 6);
	auto        colors = &eb->colors;

	int         tabSize = buffer->tabSize;
	unsigned    ptr;

	editbuffer_t *attrs = nullptr;
	if (eb->attrs) {
		auto ab = &G_STRUCT (pr, qwaq_editbuffer_t, eb->attrs);
		attrs = get_editbuffer (res, __FUNCTION__, ab->buffer);
	}
	auto        attr_map = (uint32_t *) PR_GetPointer (pr, eb->attr_map);
	if (!attr_map) {
		attr_map = res->default_attr_map;
	}

	if (attrs) {
		ptr = formatLineAttr (buffer->txtbuffer, linePtr, xpos, dst, length,
							  selection, colors, tabSize,
							  attrs->txtbuffer, attr_map);
	} else {
		ptr = formatLine (buffer->txtbuffer, linePtr, xpos, dst, length,
						  selection, colors, tabSize);
	}
	R_INT (pr) = ptr;
}

bi(_i_EditBuffer__modified)
{
	qfZoneScoped (true);
	qwaq_ebresources_t *res = _res;
	int         buffer_id = P_STRUCT (pr, qwaq_editbuffer_t, 0).buffer;
	editbuffer_t *buffer = get_editbuffer (res, __FUNCTION__, buffer_id);
	R_INT (pr) = buffer->modified;
}

bi(_i_EditBuffer__textSize)
{
	qfZoneScoped (true);
	qwaq_ebresources_t *res = _res;
	int         buffer_id = P_STRUCT (pr, qwaq_editbuffer_t, 0).buffer;
	editbuffer_t *buffer = get_editbuffer (res, __FUNCTION__, buffer_id);
	R_INT (pr) = buffer->txtbuffer->textSize;
}

bi(_i_EditBuffer__saveFile_)
{
	qfZoneScoped (true);
	qwaq_ebresources_t *res = _res;
	int         buffer_id = P_STRUCT (pr, qwaq_editbuffer_t, 0).buffer;
	editbuffer_t *buffer = get_editbuffer (res, __FUNCTION__, buffer_id);
	const char *filename = P_GSTRING (pr, 2);

	if (saveFile (buffer->txtbuffer, filename)) {
		buffer->modified = 0;
	}
}

bi(_i_EditBuffer__highlight_)
{
	qfZoneScoped (true);
	qwaq_ebresources_t *res = _res;
	int         buffer_id = P_STRUCT (pr, qwaq_editbuffer_t, 0).buffer;
	editbuffer_t *buffer = get_editbuffer (res, __FUNCTION__, buffer_id);
	int         attrs_id = P_STRUCT (pr, qwaq_editbuffer_t, 2).buffer;
	editbuffer_t *attrs = get_editbuffer (res, __FUNCTION__, attrs_id);

	if (attrs->txtbuffer->bufferSize != buffer->txtbuffer->bufferSize) {
		Sys_Error ("attrs and buffer desynced");
	}
	TextBuffer_OpenGap (attrs->txtbuffer, buffer->txtbuffer->gapOffset,
						buffer->txtbuffer->gapSize);
	buffer->synstate.text = buffer->txtbuffer;
	buffer->synstate.attrs = attrs->txtbuffer;
	qwaq_parse (&buffer->synstate);
}

static void
qwaq_ebresources_clear (progs_t *pr, void *_res)
{
	qfZoneScoped (true);
	__auto_type res = (qwaq_ebresources_t *) _res;

	for (editbuffer_t *buffer = res->buffer_list; buffer;
		 buffer = buffer->next) {
		TextBuffer_Destroy (buffer->txtbuffer);
		buffer->txtbuffer = 0;
	}
	editbuffer_reset (res);
}

static void
qwaq_ebresources_destroy (progs_t *pr, void *_res)
{
	qfZoneScoped (true);
	free (_res);
}

#undef bi
#define bi(x,np,params...) {#x, bi_##x, -1, np, {params}}
#define p(type) PR_PARAM(type)
#define P(a, s) { .size = (s), .alignment = BITOP_LOG2 (a), }
static builtin_t builtins[] = {
	bi(_c_EditBuffer__initialize,     2, p(ptr), p(ptr)),
	bi(_i_EditBuffer__init,           2, p(ptr), p(ptr)),
	bi(_i_EditBuffer__initWithFile_,  3, p(ptr), p(ptr), p(string)),
	bi(_i_EditBuffer__dealloc,        2, p(ptr), p(ptr)),
	bi(_i_EditBuffer__nextChar_,      3, p(ptr), p(ptr), p(uint)),
	bi(_i_EditBuffer__prevChar_,      3, p(ptr), p(ptr), p(uint)),
	bi(_i_EditBuffer__nextNonSpace_,  3, p(ptr), p(ptr), p(uint)),
	bi(_i_EditBuffer__prevNonSpace_,  3, p(ptr), p(ptr), p(uint)),
	bi(_i_EditBuffer__isWord_,        3, p(ptr), p(ptr), p(uint)),
	bi(_i_EditBuffer__nextWord_,      3, p(ptr), p(ptr), p(uint)),
	bi(_i_EditBuffer__prevWord_,      3, p(ptr), p(ptr), p(uint)),
	bi(_i_EditBuffer__nextLine_,      3, p(ptr), p(ptr), p(uint)),
	bi(_i_EditBuffer__prevLine_,      3, p(ptr), p(ptr), p(uint)),
	bi(_i_EditBuffer__nextLine__,     4, p(ptr), p(ptr), p(uint), p(uint)),
	bi(_i_EditBuffer__prevLine__,     4, p(ptr), p(ptr), p(uint), p(uint)),
	bi(_i_EditBuffer__charPos_at_,    4, p(ptr), p(ptr), p(uint), p(uint)),
	bi(_i_EditBuffer__charPtr_at_,    4, p(ptr), p(ptr), p(uint), p(uint)),
	bi(_i_EditBuffer__getWord_,       3, p(ptr), p(ptr), p(uint)),
	bi(_i_EditBuffer__getLine_,       3, p(ptr), p(ptr), p(uint)),
	bi(_i_EditBuffer__getBOL_,        3, p(ptr), p(ptr), p(uint)),
	bi(_i_EditBuffer__getEOL_,        3, p(ptr), p(ptr), p(uint)),
	bi(_i_EditBuffer__getBOT,         2, p(ptr), p(ptr)),
	bi(_i_EditBuffer__getEOT,         2, p(ptr), p(ptr)),
	bi(_i_EditBuffer__readString_,    3, p(ptr), p(ptr), P(1, 2)),
	bi(_i_EditBuffer__getChar_,       3, p(ptr), p(ptr), p(uint)),
	bi(_i_EditBuffer__putChar_at_,    4, p(ptr), p(ptr), p(int), p(uint)),
	bi(_i_EditBuffer__insertChar_at_, 4, p(ptr), p(ptr), p(int), p(uint)),
	bi(_i_EditBuffer__insertAttrsAt_len_, 4, p(ptr), p(ptr), p(uint), p(uint)),
	bi(_i_EditBuffer__insertMsgBuf_at_, 4, p(ptr), p(ptr), p(int), p(uint)),
	bi(_i_EditBuffer__deleteText_,    3, p(ptr), p(ptr), P(1, 2)),
	bi(_i_EditBuffer__countLines_,    3, p(ptr), p(ptr), P(1, 2)),
	bi(_i_EditBuffer__search_for_direction_,
						5, p(ptr), p(ptr), P(1, 2), p(string), p(int)),
	bi(_i_EditBuffer__isearch_for_direction_,
						5, p(ptr), p(ptr), P(1, 2), p(string), p(int)),
	bi(_i_EditBuffer__formatLine_from_into_width_highlight_,
						7, p(ptr), p(ptr),
						p(uint), p(uint), p(ptr), p(uint), P(1, 2)),
	bi(_i_EditBuffer__modified,       2, p(ptr), p(ptr)),
	bi(_i_EditBuffer__textSize,       2, p(ptr), p(ptr)),
	bi(_i_EditBuffer__saveFile_,      3, p(ptr), p(ptr), p(string)),
	bi(_i_EditBuffer__highlight_,     3, p(ptr), p(ptr), p(ptr)),
	{}
};

void
QWAQ_EditBuffer_Init (progs_t *pr)
{
	qfZoneScoped (true);
	qwaq_ebresources_t *res = calloc (sizeof (*res), 1);
	res->pr = pr;

	PR_Resources_Register (pr, "qwaq-editbuffer", res, qwaq_ebresources_clear,
						   qwaq_ebresources_destroy);
	PR_RegisterBuiltins (pr, builtins, res);
}
