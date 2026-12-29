/*
	glsl_model_mesh.c

	mesh model processing for glsl

	Copyright (C) 2025 Bill Currie <bill@taniwha.org>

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

#ifdef HAVE_STRING_H
# include <string.h>
#endif
#ifdef HAVE_STRINGS_H
# include <strings.h>
#endif

#include <stdlib.h>

#include "QF/dstring.h"
#include "QF/image.h"
#include "QF/quakefs.h"
#include "QF/va.h"

#include "QF/GLSL/defines.h"
#include "QF/GLSL/funcs.h"
#include "QF/GLSL/qf_mesh.h"

#include "mod_internal.h"
#include "r_shared.h"
#include "vid_gl.h"

static void
glsl_mesh_clear (model_t *mod, void *data)
{
	auto model = mod->model;
	auto rmesh = (glsl_mesh_t *) ((byte *) model + model->render_data);
	GLuint      bufs[2];

	mod->needload = true;

	bufs[0] = rmesh->vertices;
	bufs[1] = rmesh->indices;
	qfeglDeleteBuffers (2, bufs);
}

static qf_mesh_t *
meshes_ptr (const qf_model_t *model)
{
	return (qf_mesh_t *) ((byte *) model + model->meshes.offset);
}

static qfm_attrdesc_t *
attribs_ptr (const qf_mesh_t *mesh)
{
	return (qfm_attrdesc_t *) ((byte *) mesh + mesh->attributes.offset);
}

static uint32_t *
indices_ptr (const qf_mesh_t *mesh)
{
	return (uint32_t *) ((byte *) mesh + mesh->indices);
}

static void
glsl_mesh_load_arrays (mod_mesh_ctx_t *mesh_ctx, glsl_mesh_t *rmesh,
					   qfm_attrdesc_t *attribs,
					   size_t vertex_size, size_t index_size)
{
	auto meshes = meshes_ptr (mesh_ctx->in);

	//FIXME assumes vertex data for all meshes is in one contiguous block
	auto vertices = (byte *) &meshes[0] + meshes[0].vertices.offset;
	//FIXME assumes index data for all meshes is in one contiguous block
	auto indices = indices_ptr (&meshes[0]);

	GLuint      bufs[2];
	qfeglGenBuffers (2, bufs); 
	rmesh->vertices = bufs[0];
	rmesh->indices = bufs[1];
	qfeglBindBuffer (GL_ARRAY_BUFFER, rmesh->vertices);
	qfeglBindBuffer (GL_ELEMENT_ARRAY_BUFFER, rmesh->indices);
	qfeglBufferData (GL_ARRAY_BUFFER, vertex_size, vertices, GL_STATIC_DRAW);
	qfeglBufferData (GL_ELEMENT_ARRAY_BUFFER, index_size, indices,
					 GL_STATIC_DRAW);
	qfeglBindBuffer (GL_ARRAY_BUFFER, 0);
	qfeglBindBuffer (GL_ELEMENT_ARRAY_BUFFER, 0);
}

static void
glsl_mesh_init_bones (mod_mesh_ctx_t *mesh_ctx)
{
}

void
glsl_Mod_MeshFinish (mod_mesh_ctx_t *mesh_ctx)
{
	mesh_ctx->mod->clear = glsl_mesh_clear;

	auto in = mesh_ctx->in;
	auto in_meshes = (qf_mesh_t *) ((byte *) in + in->meshes.offset);

	uint32_t num_attributes = 0;
	size_t index_size = 0;
	size_t vertex_size = 0;
	for (uint32_t i = 0; i < in->meshes.count; i++) {
		num_attributes += in_meshes[i].attributes.count;
		size_t isize = mesh_type_size (in_meshes[i].index_type);
		size_t vsize = in_meshes[i].vertex_stride;//FIXME name
		uint32_t num_indices = in_meshes[i].triangle_count * 3;
		index_size += num_indices * isize;
		vertex_size += in_meshes[i].vertices.count * vsize;
	}

	size_t size = sizeof (glsl_mesh_t)
				+ sizeof (qfm_attrdesc_t[num_attributes])
				+ sizeof (size_t[8 * in->meshes.count]);

	const char *name = mesh_ctx->mod->name;
	glsl_mesh_t *rmesh = Hunk_AllocName (mesh_ctx->hunk, size, name);
	auto attribs = (qfm_attrdesc_t *) &rmesh[1];
	auto set_offsets = (size_t *) &attribs[num_attributes];

	uint32_t attr_ind = 0;
	for (uint32_t i = 0; i < in->meshes.count; i++) {
		auto set_offs = set_offsets + i * 8;
		memset (set_offs, ~0, sizeof (size_t[8]));
		auto a = attribs_ptr (&in_meshes[i]);
		for (uint32_t j = 0; j < in_meshes[i].attributes.count; j++) {
			uint32_t set = a[j].set;
			if (a[j].offset < set_offs[set]) {
				set_offs[set] = a[j].offset;
			}
			attribs[attr_ind + j] = a[j];
		}
		for (uint32_t j = 0; j < in_meshes[i].attributes.count; j++) {
			uint32_t set = a[j].set;
			attribs[attr_ind + j].offset -= set_offs[set];
		}
		// set all unused offsets to 0
		for (uint32_t j = 0; j < 8; j++) {
			// take advantage of overflow
			if (!(set_offs[j] + 1)) {
				set_offs[j] = 0;
			}
		}
		attr_ind += in_meshes[i].attributes.count;
	}

	auto qf_model = mesh_ctx->qf_model;
	qf_model->render_data = (byte *) rmesh - (byte *) qf_model;
	*rmesh = (glsl_mesh_t) {
		.set_offsets = (byte *) set_offsets - (byte *) rmesh,
	};

	auto qf_meshes = mesh_ctx->qf_meshes;
	uint32_t vert_offset = in_meshes[0].vertices.offset;
	uint32_t ind_offset = in_meshes[0].indices;
	attr_ind = 0;
	for (uint32_t i = 0; i < qf_model->meshes.count; i++) {
		qf_meshes[i].flags = in_meshes[i].flags;
		qf_meshes[i].indices = in_meshes[i].indices;
		if (!qf_meshes[i].shared) {
			// meshes with shared index buffers interpret indices as the
			// index to the first index
			qf_meshes[i].indices -= ind_offset;
		}
		qf_meshes[i].attributes = (qfm_loc_t) {
			.offset = (byte *) &attribs[attr_ind] - (byte *) &qf_meshes[i],
			.count = in_meshes[i].attributes.count,
		};
		qf_meshes[i].vertices = in_meshes[i].vertices;
		qf_meshes[i].vertices.offset -= vert_offset;
		vert_offset -= sizeof (qf_mesh_t);
		ind_offset -= sizeof (qf_mesh_t);
		attr_ind += qf_meshes[i].attributes.count;
	}

	glsl_mesh_load_arrays (mesh_ctx, rmesh, attribs,
						   vertex_size, index_size);
	glsl_mesh_init_bones (mesh_ctx);
}
