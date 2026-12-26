/*
 * mui_document.c
 *
 * Copyright (C) 2024 Michel Pollet <buserror@gmail.com>
 *
 * SPDX-License-Identifier: MIT
 */
#define _GNU_SOURCE // for asprintf
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>

#ifdef __GNUC__
#pragma GCC diagnostic ignored "-Wformat-truncation"
#endif

#include "mui_document.h"
#include "mui/mui_resource.h"
#include "libfdt.h"

#include "mui_dialog_props.h"
#include "mui_dlge_undo.h"
#include "mui_dlge_editor.h"

#define DEBUG

static int
_mui_document_ensure_fdt_space(
		mui_document_t *doc,
		size_t extra_space)
{
	if (!doc->content_blob.data)
		return -1;
	// fdt_open_into needs some space for itself
	extra_space += 256;
	size_t current_size = fdt_totalsize(doc->content_blob.data);
	size_t needed_size = current_size + extra_space;

	if (doc->content_blob.size >= needed_size) {
		// The buffer we already own is large enough. fdt_pack() may
		// have shrunk the FDT header totalsize, so just reopen it in
		// place to give it back its writable space. No reallocation,
		// and res_file doesn't need reloading (it owns a copy).
		int err = fdt_open_into(doc->content_blob.data,
				doc->content_blob.data, doc->content_blob.size);
		if (err < 0) {
			fprintf(stderr, "fdt_open_into failed: %s\n", fdt_strerror(err));
			return err;
		}
		return 0;
	}

	void *new_blob = malloc(needed_size);
	if (!new_blob)
		return -1;
	int err = fdt_open_into(doc->content_blob.data, new_blob, needed_size);
	if (err < 0) {
		fprintf(stderr, "fdt_open_into failed: %s\n", fdt_strerror(err));
		free(new_blob);
		return err;
	}
	free(doc->content_blob.data);
	doc->content_blob.data = new_blob;
	doc->content_blob.size = needed_size;

	// res_file is a separate copy of the blob, keep it in sync only when
	// the content actually had to be reallocated.
	if (doc->res_file) {
		mui_resource_file_free(doc->res_file);
		doc->res_file = mui_resource_file_load_from_mem(
								doc->content_blob.data,
								doc->content_blob.size);
	}
	return 0;
}

static uint32_t
_mui_document_get_seq_id_from_offset(
		const void *fdt, int offset)
{
	if (offset < 0) return 0;
	const char *name = fdt_get_name(fdt, offset, NULL);
	if (!name) return 0;
	const char *at = strrchr(name, '@');
	if (at)
		return strtoul(at + 1, NULL, 10);
	return 0;
}

int
mui_document_get_offset_from_seq_id(
		const void *fdt, const char *dialog_name, uint32_t seq_id)
{
	if (!fdt || !dialog_name || seq_id == 0)
		return -1;

	char *path;
	asprintf(&path, "/dialog/%s/controls", dialog_name);
	int controls_node = fdt_path_offset(fdt, path);
	free(path);
	if (controls_node < 0) return -1;

	int control_off;
	fdt_for_each_subnode(control_off, fdt, controls_node) {
		if (_mui_document_get_seq_id_from_offset(fdt, control_off) == seq_id)
			return control_off;
	}
	return -FDT_ERR_NOTFOUND;
}

static int
_qsort_int_desc_for_fdt_rename(const void *a, const void *b)
{
	return (*(int*)b - *(int*)a);
}

static void
_mui_document_scan_and_upgrade_controls(
		mui_document_t *doc)
{
	if (!doc || !doc->res_file)
		return;
	void *fdt = doc->content_blob.data;
	bool dirty = false;

	int dialogs = fdt_path_offset(fdt, "/dialog");
	if (dialogs < 0) return;

	int dialog_off;
	fdt_for_each_subnode(dialog_off, fdt, dialogs) {
		int controls_node = fdt_subnode_offset(fdt, dialog_off, "controls");
		if (controls_node < 0) continue;

		uint32_t max_seq = 0;
		int control_off;
		fdt_offset_array_t to_rename;
		fdt_offset_array_init(&to_rename);

		fdt_for_each_subnode(control_off, fdt, controls_node) {
			uint32_t seq_id = _mui_document_get_seq_id_from_offset(fdt, control_off);
			if (seq_id > max_seq)
				max_seq = seq_id;
			else if (seq_id == 0)
				fdt_offset_array_add(&to_rename, control_off);
		}

		if (to_rename.count > 0) {
			dirty = true;
			if (_mui_document_ensure_fdt_space(doc, to_rename.count * 16) != 0) {
				fdt_offset_array_free(&to_rename);
				return;
			}
			fdt = doc->content_blob.data;
			// Sort descending to not invalidate offsets during rename
			qsort(to_rename.e, to_rename.count, sizeof(int), _qsort_int_desc_for_fdt_rename);
			for (uint i = 0; i < to_rename.count; i++) {
				int offset = to_rename.e[i];
				const char *name = fdt_get_name(fdt, offset, NULL);
				char new_name[128];
				snprintf(new_name, sizeof(new_name), "%s@%u", name, ++max_seq);
				int res = fdt_set_name(fdt, offset, new_name);
				if (res < 0) {
					fprintf(stderr, "Failed to rename node '%s' to '%s': %s\n",
							name, new_name, fdt_strerror(res));
				}
			}
		}
		fdt_offset_array_free(&to_rename);
	}
	if (dirty) {
		fdt_pack(fdt);
		mui_document_set_dirty(doc, true);
	}
}

static int
_mui_document_resize_action(
		mui_control_t * c,
		void * 			cb_param,
		uint32_t 		what,
		void * 			param)
{
	mui_document_t *doc = cb_param;
	if (what == MUI_WINDOW_ACTION_RESIZE) {
		mui_window_resize_info_t *ri = param;
		c2_pt_t content_size = ri->proposed_size;
		float sbar_size = mui_font_find(doc->win.ui, "main", 0)->size;

		c2_rect_t lb_frame = C2_RECT_WH(0, 0,
				content_size.x,
				content_size.y - sbar_size);
		mui_control_set_frame(doc->listbox, &lb_frame);

		c2_rect_t grow_frame = C2_RECT_WH(
			content_size.x - sbar_size,
			content_size.y - sbar_size,
			sbar_size, sbar_size);
		mui_control_set_frame(doc->growbox, &grow_frame);
	}
	return 0;
}

static int
_mui_document_listbox_action(
		mui_control_t * c,
		void * 			cb_param,
		uint32_t 		what,
		void * 			param)
{
	mui_document_t *doc = cb_param;
	if (what == MUI_CONTROL_ACTION_SELECT) { // listbox sends this on double click
		int sel = mui_control_get_value(c);
		if (sel < 0) return 0;
		mui_listbox_elems_t *elems = mui_listbox_get_elems(c);
		char *name = (char*)elems->e[sel].elem;

		mui_dlge_editor_open(doc->win.ui, doc, name);
		return 1;
	}
	return 0;
}

void
mui_document_set_pathname(
		mui_document_t *doc,
		const char *pathname)
{
	// A copy is needed because pathname might be doc->pathname
	char *new_pathname_copy = pathname ? strdup(pathname) : NULL;
	if (doc->pathname)
		free(doc->pathname);
	doc->pathname = new_pathname_copy;

	if (doc->original_title) {
		free(doc->original_title);
		doc->original_title = NULL;
	}
	if (doc->pathname) {
		const char *b_name = strrchr(doc->pathname, '/');
		b_name = b_name ? b_name + 1 : doc->pathname;
		doc->original_title = strdup(b_name);
	} else {
		// this is probably wrong, we lost the original untitled #
		doc->original_title = strdup("Untitled");
	}
	// After setting the base name, if the doc is dirty, the dirty
	// mark needs to be re-applied.
	if (doc->dirty) {
		char *new_title;
		asprintf(&new_title, "%s %s", MUI_GLYPH_DIAMOND, doc->original_title);
		mui_window_set_title(&doc->win, new_title);
		free(new_title);
	} else {
		mui_window_set_title(&doc->win, doc->original_title);
	}
}

const char *
mui_document_get_pathname(
		mui_document_t *doc)
{
	return doc->pathname;
}

bool
mui_document_is_dirty(
		mui_document_t *doc)
{
	return doc->dirty;
}

void
mui_document_set_dirty(
		mui_document_t *doc,
		bool dirty)
{
	if (doc->dirty == dirty)
		return;
	doc->dirty = dirty;
	if (doc->original_title) {
		if (dirty) {
			char *new_title;
			asprintf(&new_title, "%s %s", MUI_GLYPH_DIAMOND, doc->original_title);
			mui_window_set_title(&doc->win, new_title);
			free(new_title);
		} else {
			mui_window_set_title(&doc->win, doc->original_title);
		}
	}
	// Send an action to notify of dirty status change
	mui_window_action(&doc->win, MUI_DOCUMENT_ACTION_DIRTY_CHANGED, &doc->dirty);
}

void
mui_document_repopulate_listbox(
		mui_document_t *doc)
{
	if (!doc || !doc->listbox || !doc->res_file)
		return;
	mui_listbox_elems_t * elems = mui_listbox_get_elems(doc->listbox);
	for (uint i = 0; i < elems->count; i++)
		free(elems->e[i].elem);
	mui_listbox_elems_clear(elems);

	mui_resource_node_iter_t iter;
	if (mui_resource_node_iter_first(&iter, doc->res_file, "mui,dialog")) {
		do {
			const char *name = mui_resource_node_iter_get_name(&iter);
			mui_listbox_elem_t e = {
				.icon = MUI_ICON_FILE,
			};
			e.elem = strdup(name);
			mui_listbox_elems_add(elems, e);
		} while (mui_resource_node_iter_next(&iter));
	}
	mui_listbox_prepare(doc->listbox);
	mui_control_inval(doc->listbox);
}

// forward declare
static bool mui_wdef_document(struct mui_window_t * win, uint8_t what, void * param);

static int g_doc_total_count = 0;
static c2_pt_t g_last_doc_pos = {{ 40, 60 }};



static mui_window_t *
_mui_document_create(
		mui_t * 	ui )
{
	if (g_doc_total_count > 0) {
		g_last_doc_pos.x += 20;
		g_last_doc_pos.y += 20;
	}
	c2_rect_t wpos = C2_RECT_WH(g_last_doc_pos.x, g_last_doc_pos.y, 400, 300);

	mui_window_t *w = mui_window_create(ui, wpos, NULL,
					MUI_WINDOW_LAYER_NORMAL | MUI_WINDOW_FLAGS_CLOSEBOX,
					NULL, sizeof(mui_document_t));
	mui_document_t *doc = (mui_document_t*)w;
	doc->main_wdef = w->wdef;
	w->wdef = mui_wdef_document;

	float sbar_size = mui_font_find(ui, "main", 0)->size;
	c2_rect_t lb_frame = C2_RECT_WH(0, 0,
			c2_rect_width(&w->content),
			c2_rect_height(&w->content) - sbar_size);
	doc->listbox = mui_listbox_new(w, lb_frame, 0);
	mui_control_set_action(doc->listbox, _mui_document_listbox_action, doc);

	c2_rect_t grow_frame = C2_RECT_WH(
		c2_rect_width(&w->content) - sbar_size,
		c2_rect_height(&w->content) - sbar_size,
		sbar_size, sbar_size);
	mui_growingbox_desc_t desc = {
		.min_size = {{ 200, 150 }},
	};
	doc->growbox = mui_growingbox_new(w, grow_frame, &desc);
	mui_control_set_action(doc->growbox, _mui_document_resize_action, doc);

	doc->undo_stack = mui_dlge_undo_stack_create(doc);

	mui_window_select(w);
	return w;
}

mui_window_t *
mui_document_new(
		mui_t * 	ui )
{
	mui_window_t *w = _mui_document_create(ui);
	mui_document_t *doc = (mui_document_t*)w;

	g_doc_total_count++;
	char *title;
	asprintf(&title, "Untitled %d", g_doc_total_count);
	doc->original_title = strdup(title);
	mui_window_set_title(w, title);
	free(title);
	mui_window_set_id(w, MUI_DOCUMENT_WINDOW_UID_BASE);
	// Create an empty FDT
	doc->content_blob.size = 2048;
	doc->content_blob.data = malloc(doc->content_blob.size);
	fdt_create_empty_tree(doc->content_blob.data, doc->content_blob.size);
	_mui_document_ensure_fdt_space(doc, 0);

	int offset = fdt_add_subnode(doc->content_blob.data, 0, "dialog");
	if (offset < 0) {
		fprintf(stderr, "Failed to add 'dialog' node\n");
	}
	fdt_pack(doc->content_blob.data);

	doc->res_file = mui_resource_file_load_from_mem(
							doc->content_blob.data,
							doc->content_blob.size);
	_mui_document_scan_and_upgrade_controls(doc);
	mui_document_repopulate_listbox(doc);

	return w;
}

mui_window_t *
mui_document_open(
		mui_t * 	ui,
		const char *pathname )
{
	mui_window_t *w = _mui_document_create(ui);
	mui_document_t *doc = (mui_document_t*)w;

	g_doc_total_count++;
	mui_window_set_id(w, MUI_DOCUMENT_WINDOW_UID_BASE);
	mui_document_set_pathname(doc, pathname);

	FILE *f = fopen(pathname, "rb");
	if (f) {
		fseek(f, 0, SEEK_END);
		doc->content_blob.size = ftell(f);
		fseek(f, 0, SEEK_SET);
		doc->content_blob.data = malloc(doc->content_blob.size);
		if (doc->content_blob.data) {
			fread(doc->content_blob.data, 1, doc->content_blob.size, f);
			if (doc->res_file) { // make sure we free old one
				mui_resource_file_free(doc->res_file);
				doc->res_file = NULL;
			}
			doc->res_file = mui_resource_file_load_from_mem(
								doc->content_blob.data, doc->content_blob.size);
			_mui_document_scan_and_upgrade_controls(doc);
			_mui_document_ensure_fdt_space(doc, 4096);
			if (doc->res_file)
				mui_document_repopulate_listbox(doc);
		}
		fclose(f);
		printf("Loaded %s (%zu bytes)\n", pathname, doc->content_blob.size);
	} else {
		perror("mui_document_open");
	}
	return w;
}

static bool
mui_wdef_document(
		struct mui_window_t * win,
		uint8_t 		what,
		void * 			param)
{
	mui_document_t *doc = (mui_document_t*)win;
	switch (what) {
		case MUI_WDEF_DISPOSE: {
			mui_dlge_undo_stack_dispose(doc->undo_stack);
			if (doc->res_file)
				mui_resource_file_free(doc->res_file);
			mui_listbox_elems_t * elems = mui_listbox_get_elems(doc->listbox);
			for (uint i = 0; i < elems->count; i++)
				free(elems->e[i].elem);
			if (doc->pathname)
				free(doc->pathname);
			if (doc->original_title)
				free(doc->original_title);
			if (doc->content_blob.data)
				free(doc->content_blob.data);
		} break;
	}
	// Call default wdef for other events
	return doc->main_wdef(win, what, param);
}

bool
mui_document_add_dialog(
		mui_document_t *doc,
		const char *name, const char *title,
		int width, int height)
{
	printf("mui_document_add_dialog: ensuring fdt space\n");
	if (_mui_document_ensure_fdt_space(doc, 512) != 0) {
		printf("mui_document_add_dialog: _mui_document_ensure_fdt_space failed\n");
		return false;
	}

	void *fdt = doc->content_blob.data;
	int dialog_off = fdt_path_offset(fdt, "/dialog");
	if (dialog_off < 0) {
		printf("mui_document_add_dialog: /dialog not found, adding it\n");
		dialog_off = fdt_add_subnode(fdt, 0, "dialog");
		if (dialog_off < 0) {
			fprintf(stderr, "Failed to add 'dialog' node: %s\n", fdt_strerror(dialog_off));
			return false;
		}
	}
	printf("mui_document_add_dialog: adding subnode '%s'\n", name);
	int node_off = fdt_add_subnode(fdt, dialog_off, name);
	if (node_off < 0) {
		fprintf(stderr, "Failed to add dialog '%s': %s\n", name, fdt_strerror(node_off));
		if (node_off == -FDT_ERR_EXISTS) {
			mui_alert(doc->win.ui, C2_PT(0,0), "Error",
					"A dialog with that name already exists.", MUI_ALERT_INFO);
		}
		return false;
	}
	fdt_setprop_string(fdt, node_off, "compatible", "mui,dialog");
	fdt_setprop_string(fdt, node_off, "label", title);
	fdt32_t bounds[4] = {
		cpu_to_fdt32(0),
		cpu_to_fdt32(0),
		cpu_to_fdt32(width),
		cpu_to_fdt32(height),
	};
	fdt_setprop(fdt, node_off, "bounds", bounds, sizeof(bounds));

	fdt_pack(fdt);
//	mui_document_set_dirty(doc, true);
//	mui_document_repopulate_listbox(doc);
	return true;
}

bool
mui_document_duplicate_dialog(
		mui_document_t *doc,
		const char *name)
{
	if (_mui_document_ensure_fdt_space(doc, 1024) != 0)
		return false;

	void *fdt = doc->content_blob.data;
	// Create a read-only copy of the FDT to iterate on, as the main one will be modified
	void *fdt_src_copy = malloc(fdt_totalsize(fdt));
	if (!fdt_src_copy) return false;
	memcpy(fdt_src_copy, fdt, fdt_totalsize(fdt));

	char *path;
	asprintf(&path, "/dialog/%s", name);
	int src_offset = fdt_path_offset(fdt_src_copy, path);
	free(path);
	if (src_offset < 0) {
		free(fdt_src_copy);
		return false;
	}

	char new_name[128];
	int copy_idx = 1;
	do {
		snprintf(new_name, sizeof(new_name), "%s_copy%d", name, copy_idx++);
		asprintf(&path, "/dialog/%s", new_name);
		int offset = fdt_path_offset(fdt, path);
		free(path);
		if (offset < 0) break;
	} while (copy_idx < 100);

	int dialog_off = fdt_path_offset(fdt, "/dialog");
	int new_node_off = fdt_add_subnode(fdt, dialog_off, new_name);
	if (new_node_off < 0) {
		fprintf(stderr, "fdt_add_subnode failed for %s: %s\n", new_name, fdt_strerror(new_node_off));
		free(fdt_src_copy);
		return false;
	}
	int res = mui_resource_copy_node_content_recursive(
					fdt_src_copy, fdt, src_offset, new_node_off);
	free(fdt_src_copy);
	if (res < 0) {
		return false;
	}

	fdt_pack(fdt);
//	mui_document_set_dirty(doc, true);
//	mui_document_repopulate_listbox(doc);
	return true;
}

bool
mui_document_delete_dialog(
		mui_document_t *doc,
		const char *name)
{
	if (_mui_document_ensure_fdt_space(doc, 0) != 0) return false;
	void *fdt = doc->content_blob.data;

	char *path;
	asprintf(&path, "/dialog/%s", name);
	int offset = fdt_path_offset(fdt, path);
	free(path);
	if (offset < 0) {
		fprintf(stderr, "Cannot find dialog '%s' to delete: %s\n", name, fdt_strerror(offset));
		return false;
	}
	int res = fdt_del_node(fdt, offset);
	if (res < 0) {
		fprintf(stderr, "Failed to delete dialog '%s': %s\n", name, fdt_strerror(res));
		return false;
	}
	fdt_pack(fdt);
//	mui_document_set_dirty(doc, true);
//	mui_document_repopulate_listbox(doc);
	return true;
}

bool
mui_document_get_dialog_properties(
		mui_document_t *doc,
		const char *name,
		mui_dialog_properties_t *props)
{
	if (!doc || !doc->res_file || !name || !props)
		return false;

	void *fdt = doc->content_blob.data;
	char *path;
	asprintf(&path, "/dialog/%s", name);
	int node_off = fdt_path_offset(fdt, path);
	free(path);
	if (node_off < 0)
		return false;

	int len;
	const char *title = fdt_getprop(fdt, node_off, "label", &len);
	const fdt32_t *bounds_p = fdt_getprop(fdt, node_off, "bounds", &len);
	if (bounds_p && len == sizeof(uint32_t) * 4) {
		props->width = fdt32_to_cpu(bounds_p[2]);
		props->height = fdt32_to_cpu(bounds_p[3]);
	} else {
		const fdt32_t *width_p = fdt_getprop(fdt, node_off, "width", &len);
		const fdt32_t *height_p = fdt_getprop(fdt, node_off, "height", &len);
		props->width = width_p ? fdt32_to_cpu(*width_p) : 0;
		props->height = height_p ? fdt32_to_cpu(*height_p) : 0;
	}

	if (title) {
		strncpy(props->title, title, sizeof(props->title));
		props->title[sizeof(props->title)-1] = 0;
	} else
		props->title[0] = 0;

	return true;
}

bool
mui_document_update_dialog(
		mui_document_t *doc,
		const char *old_name, const char *new_name, const char *title,
		int width, int height)
{
	if (_mui_document_ensure_fdt_space(doc, 256) != 0)
		return false;

	void *fdt = doc->content_blob.data;
	char *path;
	asprintf(&path, "/dialog/%s", old_name);
	int node_off = fdt_path_offset(fdt, path);
	free(path);

	if (node_off < 0) {
		fprintf(stderr, "Cannot find dialog '%s' to update: %s\n", old_name, fdt_strerror(node_off));
		return false;
	}
	if (strcmp(old_name, new_name) != 0) {
		int err = fdt_set_name(fdt, node_off, new_name);
		if (err) {
			fprintf(stderr, "Failed to rename dialog '%s' to '%s': %s\n", old_name, new_name, fdt_strerror(err));
			return false;
		}
	}
	fdt_setprop_string(fdt, node_off, "label", title);
	fdt32_t bounds[4] = {
		cpu_to_fdt32(0),
		cpu_to_fdt32(0),
		cpu_to_fdt32(width),
		cpu_to_fdt32(height),
	};
	fdt_setprop(fdt, node_off, "bounds", bounds, sizeof(bounds));

	fdt_pack(fdt);
	mui_document_set_dirty(doc, true);
	// No repopulate listbox, names don't change
	return true;
}

bool
mui_document_update_controls_geometry(
		mui_document_t *doc,
		const char *dialog_name,
		mui_dlge_control_geom_t *geoms,
		int count)
{
	if (!count)
		return true;
	if (_mui_document_ensure_fdt_space(doc, count * 64) != 0)
		return false;
	void *fdt = doc->content_blob.data;
	for (int i = 0; i < count; i++) {
		int node_off = mui_document_get_offset_from_seq_id(fdt, dialog_name, geoms[i].seq_id);
		if (node_off < 0) continue;
		c2_rect_t r = geoms[i].frame;
		c2_rect_normalize(&r);

		fdt32_t bounds[4] = {
			cpu_to_fdt32(r.l),
			cpu_to_fdt32(r.t),
			cpu_to_fdt32(c2_rect_width(&r)),
			cpu_to_fdt32(c2_rect_height(&r)),
		};
		fdt_setprop(fdt, node_off, "bounds", bounds, sizeof(bounds));
	}
	fdt_pack(fdt);
	return true;
}

bool
mui_document_duplicate_controls(
		struct mui_document_t *doc,
		const char *dialog_name,
		const uint32_t *seq_ids,
		int count)
{
	if (!doc || !seq_ids || count == 0)
		return true;
	// Make a generous size estimation
	if (_mui_document_ensure_fdt_space(doc, count * 256) != 0)
		return false;

	void *fdt = doc->content_blob.data;
	void *fdt_src_copy = malloc(fdt_totalsize(fdt));
	if (!fdt_src_copy) return false;
	memcpy(fdt_src_copy, fdt, fdt_totalsize(fdt));

	char *path;
	asprintf(&path, "/dialog/%s/controls", dialog_name);
	int controls_node = fdt_path_offset(fdt, path);
	free(path);
	if (controls_node < 0) {
		free(fdt_src_copy);
		return false;
	}

	uint32_t max_seq = 0;
	int offset;
	fdt_for_each_subnode(offset, fdt, controls_node) {
		uint32_t seq_id = _mui_document_get_seq_id_from_offset(fdt, offset);
		if (seq_id > max_seq)
			max_seq = seq_id;
	}

	for (int i = 0; i < count; i++) {
		int src_offset = mui_document_get_offset_from_seq_id(
				fdt_src_copy, dialog_name, seq_ids[i]);
		if (src_offset < 0) continue;

		// Deselect original
		mui_document_set_control_selected(doc, dialog_name, seq_ids[i], false);

		const char *src_name = fdt_get_name(fdt_src_copy, src_offset, NULL);
		const char *at = strrchr(src_name, '@');
		char base_name[128] = "control";
		if (at) {
			size_t len = at - src_name;
			if (len > sizeof(base_name) - 1)
				len = sizeof(base_name) - 1;
			strncpy(base_name, src_name, len);
			base_name[len] = 0;
		} else {
			strncpy(base_name, src_name, sizeof(base_name) - 1);
			base_name[sizeof(base_name) - 1] = 0;
		}

		uint32_t new_seq_id = ++max_seq;
		char new_name[128];
		snprintf(new_name, sizeof(new_name), "%s@%u", base_name, new_seq_id);

		int new_node_off = fdt_add_subnode(fdt, controls_node, new_name);
		if (new_node_off < 0) {
			// error
			continue;
		}
		mui_resource_copy_node_content_recursive(
				fdt_src_copy, fdt, src_offset, new_node_off);

		// Offset position
		int len;
		const fdt32_t *bounds_p = fdt_getprop(fdt, new_node_off, "bounds", &len);
		if (bounds_p && len == sizeof(uint32_t) * 4) {
			fdt32_t new_bounds[4];
			memcpy(new_bounds, bounds_p, sizeof(new_bounds));
			new_bounds[0] = cpu_to_fdt32(fdt32_to_cpu(new_bounds[0]) + 10);
			new_bounds[1] = cpu_to_fdt32(fdt32_to_cpu(new_bounds[1]) + 10);
			fdt_setprop_inplace(fdt, new_node_off, "bounds",
					new_bounds, sizeof(new_bounds));
		}
		// Select new control
		fdt_setprop_u32(fdt, new_node_off, "dlge,selected", 1);
	}

	free(fdt_src_copy);
	fdt_pack(fdt);
	return true;
}

bool
mui_document_get_control_properties(
		mui_document_t *doc,
		const char *dialog_name,
		uint32_t seq_id,
		mui_control_properties_t *props)
{
	if (!doc || !doc->res_file || !props || seq_id == 0)
		return false;

	memset(props, 0, sizeof(*props));
	void *fdt = doc->content_blob.data;
	int fdt_offset = mui_document_get_offset_from_seq_id(fdt, dialog_name, seq_id);
	if (fdt_offset < 0)
		return false;

	int len;
	const char *compat = fdt_getprop(fdt, fdt_offset, "compatible", &len);
	if (compat) {
		strncpy(props->compatible, compat, sizeof(props->compatible)-1);
	}
	const char *label = fdt_getprop(fdt, fdt_offset, "label", &len);
	if (label) {
		strncpy(props->label, label, sizeof(props->label)-1);
	}
	const char *id = fdt_getprop(fdt, fdt_offset, "id", &len);
	if (id) {
		strncpy(props->id, id, sizeof(props->id)-1);
	}
	const fdt32_t *bounds_p = fdt_getprop(fdt, fdt_offset, "bounds", &len);
	if (bounds_p && len == sizeof(uint32_t) * 4) {
		props->frame = C2_RECT_WH(
			fdt32_to_cpu(bounds_p[0]),
			fdt32_to_cpu(bounds_p[1]),
			fdt32_to_cpu(bounds_p[2]),
			fdt32_to_cpu(bounds_p[3]));
	} else {
		const fdt32_t *x_p = fdt_getprop(fdt, fdt_offset, "x", &len);
		const fdt32_t *y_p = fdt_getprop(fdt, fdt_offset, "y", &len);
		const fdt32_t *w_p = fdt_getprop(fdt, fdt_offset, "width", &len);
		const fdt32_t *h_p = fdt_getprop(fdt, fdt_offset, "height", &len);
		props->frame = C2_RECT_WH(
				x_p ? fdt32_to_cpu(*x_p) : 0, y_p ? fdt32_to_cpu(*y_p) : 0,
				w_p ? fdt32_to_cpu(*w_p) : 10, h_p ? fdt32_to_cpu(*h_p) : 10);
	}
	const fdt32_t *flags_p = fdt_getprop(fdt, fdt_offset, "flags", &len);

	props->is_default = fdt_getprop(fdt, fdt_offset, "default", NULL) != NULL;
	props->disabled = fdt_getprop(fdt, fdt_offset, "disabled", NULL) != NULL;
	props->flags = flags_p ? fdt32_to_cpu(*flags_p) : 0;

	const fdt32_t *uid_mask_p = fdt_getprop(fdt, fdt_offset, "uid_mask", &len);
	if (uid_mask_p)
		props->uid_mask = fdt32_to_cpu(*uid_mask_p);

	const char *font = fdt_getprop(fdt, fdt_offset, "font", &len);
	if (font)
		strncpy(props->font, font, sizeof(props->font)-1);

	const fdt32_t *key_equ_p = fdt_getprop(fdt, fdt_offset, "key_equ", &len);
	if (key_equ_p)
		props->key_equ.value = fdt32_to_cpu(*key_equ_p);

	return true;
}

bool
mui_document_update_control_properties(
		mui_document_t *doc,
		const char *dialog_name,
		uint32_t seq_id,
		const mui_control_properties_t *props)
{
	if (!doc || !props || seq_id == 0)
		return false;
	if (_mui_document_ensure_fdt_space(doc, 256) != 0)
		return false;
	void *fdt = doc->content_blob.data;
	int fdt_offset = mui_document_get_offset_from_seq_id(fdt, dialog_name, seq_id);
	if (fdt_offset < 0)
		return false;

	if (strcmp(props->compatible, "mui,button") == 0) {
		if (props->is_default) {
			// Find other default buttons in the same dialog and unset them
			int controls_node = fdt_parent_offset(fdt, fdt_offset);
			if (controls_node >= 0) {
				int sub_off;
				fdt_for_each_subnode(sub_off, fdt, controls_node) {
					if (sub_off == fdt_offset) continue;
					int len;
					const char *compat = fdt_getprop(fdt, sub_off, "compatible", &len);
					if (compat && strcmp(compat, "mui,button") == 0) {
						if (fdt_getprop(fdt, sub_off, "default", &len) != NULL) {
							fdt_delprop(fdt, sub_off, "default");
						}
					}
				}
			}
			fdt_setprop(fdt, fdt_offset, "default", NULL, 0);
		} else {
			fdt_delprop(fdt, fdt_offset, "default");
		}
	}

	fdt_setprop_string(fdt, fdt_offset, "label", props->label);
	if (props->disabled)
		fdt_setprop(fdt, fdt_offset, "disabled", NULL, 0);
	else
		fdt_delprop(fdt, fdt_offset, "disabled");

	if (props->flags)
		fdt_setprop_u32(fdt, fdt_offset, "flags", props->flags);
	else
		fdt_delprop(fdt, fdt_offset, "flags");

	if (props->uid_mask)
		fdt_setprop_u32(fdt, fdt_offset, "uid_mask", props->uid_mask);
	else
		fdt_delprop(fdt, fdt_offset, "uid_mask");

	if (props->font[0])
		fdt_setprop_string(fdt, fdt_offset, "font", props->font);
	else
		fdt_delprop(fdt, fdt_offset, "font");

	if (props->key_equ.value)
		fdt_setprop_u32(fdt, fdt_offset, "key_equ", props->key_equ.value);
	else
		fdt_delprop(fdt, fdt_offset, "key_equ");

	if (props->id[0])
		fdt_setprop_string(fdt, fdt_offset, "id", props->id);
	else
		fdt_delprop(fdt, fdt_offset, "id");

	fdt32_t bounds[4] = {
		cpu_to_fdt32(props->frame.l),
		cpu_to_fdt32(props->frame.t),
		cpu_to_fdt32(c2_rect_width(&props->frame)),
		cpu_to_fdt32(c2_rect_height(&props->frame)),
	};
	fdt_setprop(fdt, fdt_offset, "bounds", bounds, sizeof(bounds));

	fdt_pack(fdt);
	return true;
}

static int
_mui_fdt_reorder_subnodes(
		void *fdt,
		int parent_offset,
		int node_to_move_offset,
		bool to_front)
{
#if 0 // This is the previously working version that copies the whole FDT.
	void *fdt_copy = malloc(fdt_totalsize(fdt));
	if (!fdt_copy) return -ENOMEM;
	memcpy(fdt_copy, fdt, fdt_totalsize(fdt));

	fdt_offset_array_t siblings;
	fdt_offset_array_init(&siblings);
	int off;
	fdt_for_each_subnode(off, fdt_copy, parent_offset) {
		fdt_offset_array_add(&siblings, off);
	}

	int move_idx = -1;
	for (uint i = 0; i < siblings.count; i++) {
		if (siblings.e[i] == node_to_move_offset) {
			move_idx = i;
			break;
		}
	}

	if (move_idx == -1) {
		free(fdt_copy);
		fdt_offset_array_free(&siblings);
		return -FDT_ERR_NOTFOUND;
	}

	int offset_to_move = siblings.e[move_idx];
	// Remove from array
	for (uint i = move_idx; i < siblings.count - 1; i++) {
		siblings.e[i] = siblings.e[i+1];
	}
	siblings.count--;

	// Add it back at the right place
	if (to_front) { // to front is last in list
		fdt_offset_array_add(&siblings, offset_to_move);
	} else { // to back is first in list
		// shift all elements
		fdt_offset_array_add(&siblings, 0); // make space
		for (int i = siblings.count - 1; i > 0; i--) {
			siblings.e[i] = siblings.e[i-1];
		}
		siblings.e[0] = offset_to_move;
	}

	// Now we have the reordered nodes offsets in `siblings`.
	// Delete all subnodes from original fdt's parent.
	int child;
	while ((child = fdt_first_subnode(fdt, parent_offset)) >= 0) {
		int res = fdt_del_node(fdt, child);
		if (res < 0) {
			free(fdt_copy);
			fdt_offset_array_free(&siblings);
			return res;
		}
	}

	// Copy reordered nodes back from fdt_copy
	for (uint i = 0; i < siblings.count; i++) {
		int src_off = siblings.e[i];
		const char *name = fdt_get_name(fdt_copy, src_off, NULL);
		int new_offset = fdt_add_subnode(fdt, parent_offset, name);
		if (new_offset < 0) {
			free(fdt_copy);
			fdt_offset_array_free(&siblings);
			return new_offset;
		}
		mui_resource_copy_node_content_recursive(fdt_copy, fdt, src_off, new_offset);
	}

	fdt_offset_array_free(&siblings);
	free(fdt_copy);
	return 0;
#endif
	// create a temporary fdt that holds just the siblings
	size_t siblings_fdt_size = fdt_totalsize(fdt); // over-estimation is fine
	void *siblings_fdt = malloc(siblings_fdt_size);
	if (!siblings_fdt) return -ENOMEM;
	fdt_create_empty_tree(siblings_fdt, siblings_fdt_size);

	int off;
	fdt_for_each_subnode(off, fdt, parent_offset) {
		const char *name = fdt_get_name(fdt, off, NULL);
		int new_off = fdt_add_subnode(siblings_fdt, 0, name);
		if (new_off < 0) {
			free(siblings_fdt);
			return new_off;
		}
		mui_resource_copy_node_content_recursive(fdt, siblings_fdt, off, new_off);
	}
	fdt_pack(siblings_fdt);

	fdt_offset_array_t siblings;
	fdt_offset_array_init(&siblings);
	fdt_for_each_subnode(off, siblings_fdt, 0) {
		fdt_offset_array_add(&siblings, off);
	}

	const char * name_to_move = fdt_get_name(fdt, node_to_move_offset, NULL);
	int offset_to_move_in_siblings_fdt = fdt_subnode_offset(siblings_fdt, 0, name_to_move);
	if (offset_to_move_in_siblings_fdt < 0) {
		free(siblings_fdt);
		fdt_offset_array_free(&siblings);
		return offset_to_move_in_siblings_fdt;
	}

	int move_idx = -1;
	for (uint i = 0; i < siblings.count; i++) {
		if (siblings.e[i] == offset_to_move_in_siblings_fdt) {
			move_idx = i;
			break;
		}
	}

	if (move_idx == -1) {
		free(siblings_fdt);
		fdt_offset_array_free(&siblings);
		return -FDT_ERR_NOTFOUND;
	}

	int offset_to_move = siblings.e[move_idx];
	// Remove from array
	for (uint i = move_idx; i < siblings.count - 1; i++) {
		siblings.e[i] = siblings.e[i+1];
	}
	siblings.count--;

	// Add it back at the right place
	if (!to_front) { // to back is last in list
		fdt_offset_array_add(&siblings, offset_to_move);
	} else { // to front is first in list
		// shift all elements
		fdt_offset_array_add(&siblings, 0); // make space
		for (int i = siblings.count - 1; i > 0; i--) {
			siblings.e[i] = siblings.e[i-1];
		}
		siblings.e[0] = offset_to_move;
	}

	// Now we have the reordered nodes offsets in `siblings`.
	// Delete all subnodes from original fdt's parent.
	int child;
	while ((child = fdt_first_subnode(fdt, parent_offset)) >= 0) {
		int res = fdt_del_node(fdt, child);
		if (res < 0) {
			free(siblings_fdt);
			fdt_offset_array_free(&siblings);
			return res;
		}
	}

	// Copy reordered nodes back from siblings_fdt
	for (uint i = 0; i < siblings.count; i++) {
		int src_off = siblings.e[i];
		const char *name = fdt_get_name(siblings_fdt, src_off, NULL);
		int new_offset = fdt_add_subnode(fdt, parent_offset, name);
		if (new_offset < 0) {
			free(siblings_fdt);
			fdt_offset_array_free(&siblings);
			return new_offset;
		}
		mui_resource_copy_node_content_recursive(siblings_fdt, fdt, src_off, new_offset);
	}

	fdt_offset_array_free(&siblings);
	free(siblings_fdt);
	return 0;
}

bool
mui_document_reorder_control(
		struct mui_document_t *doc,
		const char *dialog_name,
		uint32_t seq_id,
		bool to_front)
{
	if (!doc || seq_id == 0)
		return false;
	if (_mui_document_ensure_fdt_space(doc, 2048) != 0)
		return false;
	void *fdt = doc->content_blob.data;
	int fdt_offset = mui_document_get_offset_from_seq_id(fdt, dialog_name, seq_id);
	if (fdt_offset < 0)
		return false;
	int parent_offset = fdt_parent_offset(fdt, fdt_offset);
	if (parent_offset < 0)
		return false;

#ifdef DEBUG
	{
		printf("--- BEFORE reorder '%s' (to_front: %d) ---\n",
				fdt_get_name(fdt, fdt_offset, NULL), to_front);
		int dbg_off;
		fdt_for_each_subnode(dbg_off, fdt, parent_offset) {
			printf("  Node: %s\n", fdt_get_name(fdt, dbg_off, NULL));
		}
	}
#endif

	int res = _mui_fdt_reorder_subnodes(fdt, parent_offset, fdt_offset, to_front);
	if (res < 0) {
		fprintf(stderr, "Failed to reorder nodes: %s\n", fdt_strerror(res));
		return false;
	}

	fdt_pack(fdt);

#ifdef DEBUG
	{
		printf("--- AFTER reorder ---\n");
		int dbg_off;
		fdt_for_each_subnode(dbg_off, fdt, parent_offset) {
			printf("  Node: %s\n", fdt_get_name(fdt, dbg_off, NULL));
		}
	}
#endif
	return true;
}

static int
_qsort_int_desc(const void *a, const void *b)
{
	return (*(int*)b - *(int*)a);
}

bool
mui_document_delete_controls(
		struct mui_document_t *doc,
		const char *dialog_name,
		const uint32_t *seq_ids,
		int count)
{
	if (!doc || !seq_ids || count == 0)
		return true;
	if (_mui_document_ensure_fdt_space(doc, 0) != 0)
		return false;

	void *fdt = doc->content_blob.data;
	// Get offsets and sort them
	int *sorted_offsets = malloc(sizeof(int) * count);
	if (!sorted_offsets) return false;
	for (int i = 0; i < count; i++) {
		sorted_offsets[i] = mui_document_get_offset_from_seq_id(fdt, dialog_name, seq_ids[i]);
	}
	// Sort offsets in descending order to avoid invalidating offsets during deletion
	qsort(sorted_offsets, count, sizeof(int), _qsort_int_desc);

	for (int i = 0; i < count; i++) {
		if (sorted_offsets[i] < 0) continue;
		int res = fdt_del_node(fdt, sorted_offsets[i]);
		if (res < 0) {
			fprintf(stderr, "Failed to delete control node: %s\n", fdt_strerror(res));
			// continue trying to delete others
		}
	}
	free(sorted_offsets);
	fdt_pack(fdt);
	return true;
}


uint32_t
mui_document_create_control(
		mui_document_t *doc,
		const char *dialog_name,
		const char *compatible,
		uint8_t style,
		c2_rect_t frame)
{
	if (!doc || !dialog_name || !compatible)
		return 0;
	c2_rect_normalize(&frame);
	// Make sure we have enough space
	if (_mui_document_ensure_fdt_space(doc, 256) != 0)
		return 0;

	void *fdt = doc->content_blob.data;

	char *path;
	asprintf(&path, "/dialog/%s/controls", dialog_name);
	int controls_node = fdt_path_offset(fdt, path);
	free(path);

	if (controls_node < 0) {
		asprintf(&path, "/dialog/%s", dialog_name);
		int dialog_node = fdt_path_offset(fdt, path);
		free(path);
		if (dialog_node < 0) return 0;
		controls_node = fdt_add_subnode(fdt, dialog_node, "controls");
		if (controls_node < 0)
			return 0;
	}

	char new_name[64];
	// find first part of compatible string
	char compat_base_buf[48];
	const char *compat_base = compatible;

	char *dash = strchr(compatible, '-');
	if (dash) {
		size_t len = dash - compatible;
		if (len >= sizeof(compat_base_buf))
			len = sizeof(compat_base_buf) - 1;
		strncpy(compat_base_buf, compatible, len);
		compat_base_buf[len] = 0;
		compat_base = compat_base_buf;
	} else if (strncmp(compatible, "mui,", 4) == 0) {
		compat_base += 4;
	}
	uint32_t max_seq = 0;
	int offset;
	fdt_for_each_subnode(offset, fdt, controls_node) {
		uint32_t seq_id = _mui_document_get_seq_id_from_offset(fdt, offset);
		if (seq_id > max_seq)
			max_seq = seq_id;
	}
	// Make sure we don't overflow the buffer with a long compatible string.
	strncpy(compat_base_buf, compat_base, sizeof(compat_base_buf) - 1);
	compat_base_buf[sizeof(compat_base_buf) - 1] = 0;
	uint32_t seq_id = max_seq + 1;
	snprintf(new_name, sizeof(new_name), "%s@%u", compat_base_buf, seq_id);

	int new_node = fdt_add_subnode(fdt, controls_node, new_name);
	if (new_node < 0)
		return 0;

	fdt_setprop_string(fdt, new_node, "compatible", compatible);
	if (style)
		fdt_setprop_u32(fdt, new_node, "style", style);

	const char *label = " ";
	if (strcmp(compatible, "mui,button") == 0) label = "Button";
	else if (strcmp(compatible, "mui,label") == 0) label = "Label";
	else if (strcmp(compatible, "mui,textedit") == 0) label = ""; // empty
	else if (strcmp(compatible, "mui,groupbox") == 0) label = "Groupbox";
	else if (strstr(compatible, "scrollbar")) label = ""; // empty
	else if (strcmp(compatible, "mui,popupmenu") == 0) label = "Popup";
	else if (strcmp(compatible, "mui,listbox") == 0) label = "";
	else if (strcmp(compatible, "mui,separator") == 0) label = ""; // empty

	fdt_setprop_string(fdt, new_node, "label", label);

	fdt32_t bounds[4] = {
		cpu_to_fdt32(frame.l),
		cpu_to_fdt32(frame.t),
		cpu_to_fdt32(c2_rect_width(&frame)),
		cpu_to_fdt32(c2_rect_height(&frame)),
	};
	fdt_setprop(fdt, new_node, "bounds", bounds, sizeof(bounds));

	fdt_setprop_u32(fdt, new_node, "dlge,selected", 0);

	fdt_pack(fdt);
	mui_document_set_dirty(doc, true);

	return seq_id;
}

void
mui_document_revert(
		mui_document_t *doc)
{
	if (!doc || !doc->pathname)
		return;

	FILE *f = fopen(doc->pathname, "rb");
	if (!f) {
		char *msg;
		asprintf(&msg, "Could not open file:\n%s\n%s",
					doc->pathname, strerror(errno));
		mui_alert(doc->win.ui, C2_PT(0,0), "Revert Error", msg, MUI_ALERT_INFO);
		free(msg);
		return;
	}

	fseek(f, 0, SEEK_END);
	size_t size = ftell(f);
	fseek(f, 0, SEEK_SET);
	void *data = malloc(size);
	if (!data || fread(data, 1, size, f) != size) {
		if (data) free(data);
		fclose(f);
		mui_alert(doc->win.ui, C2_PT(0,0), "Revert Error", "Error reading file.", MUI_ALERT_INFO);
		return;
	}
	fclose(f);

	if (doc->content_blob.data)
		free(doc->content_blob.data);
	doc->content_blob.data = data;
	doc->content_blob.size = size;

	_mui_document_ensure_fdt_space(doc, 4096);

	mui_dlge_undo_stack_clear(doc->undo_stack);
	mui_document_set_dirty(doc, false);

	mui_document_repopulate_listbox(doc);

	mui_window_t *win;
	TAILQ_FOREACH(win, &doc->win.ui->windows, self) {
		if (win->uid == MUI_DLGE_EDITOR_WINDOW_UID_BASE) {
			mui_dlge_editor_t *ed = (mui_dlge_editor_t*)win;
			if (ed->doc == doc) {
				mui_dlge_editor_repopulate_controls(win);
			}
		}
	}
}

static bool
_save_filter(
		const char *prop_name)
{
	if (strcmp(prop_name, "x") == 0 ||
		strcmp(prop_name, "y") == 0 ||
		strcmp(prop_name, "width") == 0 ||
		strcmp(prop_name, "height") == 0)
		return false;
	if (strcmp(prop_name, "dlge,selected") == 0)
		return false;
	return true;
}

bool
mui_document_save(
		mui_document_t *doc,
		const char *pathname)
{
	if (!doc || !pathname || !doc->content_blob.data)
		return false;

	void *src_fdt = doc->content_blob.data;
	size_t clean_fdt_size = fdt_totalsize(src_fdt) * 2;
	printf("SAVE: src fdt size: %zu, allocating %zu for clean version\n",
		(size_t)fdt_totalsize(src_fdt), clean_fdt_size);
	void *clean_fdt = malloc(clean_fdt_size);
	if (!clean_fdt)
		return false;
	// Create a minimal temporary FDT, then open it into the destination buffer
	// to make it writable with space to grow.
	char temp_buf[256];
	fdt_create_empty_tree(temp_buf, sizeof(temp_buf));
	int err = fdt_open_into(temp_buf, clean_fdt, clean_fdt_size);
	if (err < 0) {
		printf("SAVE: fdt_open_into() failed: %s\n", fdt_strerror(err));
		free(clean_fdt);
		mui_alert(doc->win.ui, C2_PT(0,0), "Save Error",
			"Failed to create empty resource for saving.", MUI_ALERT_INFO);
		return false;
	}

	int res = mui_resource_copy_node_content_recursive_filtered(
		src_fdt, clean_fdt, 0, 0, _save_filter);
	if (res < 0) {
		printf("SAVE: mui_resource_copy_node_content_recursive_filtered() failed\n");
		free(clean_fdt);
		mui_alert(doc->win.ui, C2_PT(0,0), "Save Error",
			"Failed to create cleaned resource for saving.", MUI_ALERT_INFO);
		return false;
	}
	fdt_pack(clean_fdt);

	FILE *f = fopen(pathname, "wb");
	if (!f) {
		char *msg;
		asprintf(&msg, "Could not save file to:\n%s\n%s",
					pathname, strerror(errno));
		mui_alert(doc->win.ui, C2_PT(0,0), "Save Error", msg, MUI_ALERT_INFO);
		free(msg);
		free(clean_fdt);
		return false;
	}
	size_t size_to_write = fdt_totalsize(clean_fdt);
	size_t written = fwrite(clean_fdt, 1, size_to_write, f);
	fclose(f);
	free(clean_fdt);

	if (written != size_to_write) {
		char *msg;
		asprintf(&msg, "Error writing to file:\n%s", pathname);
		mui_alert(doc->win.ui, C2_PT(0,0), "Save Error", msg, MUI_ALERT_INFO);
		free(msg);
		return false;
	}
	printf("Saved %s (%zu bytes)\n", pathname, written);
	mui_document_set_pathname(doc, pathname);
	mui_document_set_dirty(doc, false);
	mui_dlge_undo_stack_clear(doc->undo_stack);
	return true;
}

bool
mui_document_set_control_selected(
		struct mui_document_t *doc,
		const char *dialog_name,
		uint32_t seq_id,
		bool selected)
{
	if (!doc || seq_id == 0)
		return false;
	void *fdt = doc->content_blob.data;
	int fdt_offset = mui_document_get_offset_from_seq_id(fdt, dialog_name, seq_id);
	if (fdt_offset < 0)
		return false;

	int res = fdt_setprop_inplace_u32(fdt, fdt_offset, "dlge,selected", selected);

	if (res == -FDT_ERR_NOTFOUND) {
		if (_mui_document_ensure_fdt_space(doc, 32) != 0)
			return false;
		fdt = doc->content_blob.data;
		// Re-find offset after potential reallocation
		fdt_offset = mui_document_get_offset_from_seq_id(fdt, dialog_name, seq_id);
		if (fdt_offset < 0) return false;
		res = fdt_setprop_u32(fdt, fdt_offset, "dlge,selected", selected);
	}

	if (res < 0) {
		fprintf(stderr, "Failed to set selection state on node %d: %s\n", fdt_offset, fdt_strerror(res));
		return false;
	}
	return true;
}

int
mui_document_count(
		mui_t * 	ui )
{
	int count = 0;
	mui_window_t *win;
	TAILQ_FOREACH(win, &ui->windows, self) {
		if (win->wdef == mui_wdef_document)
			count++;
	}
	return count;
}

mui_document_t *
mui_document_get_by_index(
		mui_t * 	ui,
		int 		index )
{
	int count = 0;
	mui_window_t *win;
	TAILQ_FOREACH(win, &ui->windows, self) {
		if (win->wdef == mui_wdef_document) {
			if (count == index)
				return (mui_document_t*)win;
			count++;
		}
	}
	return NULL;
}

static void
_mui_document_get_unique_dialog_name(
		void *fdt,
		const char *base_name,
		char *out_name,
		size_t out_name_size)
{
	char *path;
	asprintf(&path, "/dialog/%s", base_name);
	int offset = fdt_path_offset(fdt, path);
	free(path);
	if (offset < 0) {
		strncpy(out_name, base_name, out_name_size);
		return;
	}

	int copy_idx = 1;
	do {
		snprintf(out_name, out_name_size, "%s_copy%d", base_name, copy_idx++);
		asprintf(&path, "/dialog/%s", out_name);
		offset = fdt_path_offset(fdt, path);
		free(path);
		if (offset < 0) break;
	} while (copy_idx < 100);
}

bool
mui_document_paste_dialogs(
		mui_document_t *doc,
		void *clipboard_fdt)
{
	int clip_node = fdt_path_offset(clipboard_fdt, "/clipboard");
	if (clip_node < 0) return false;

	void *fdt = doc->content_blob.data;
	int dialog_off = fdt_path_offset(fdt, "/dialog");
	if (dialog_off < 0) {
		if (_mui_document_ensure_fdt_space(doc, 256) != 0) return false;
		fdt = doc->content_blob.data;
		dialog_off = fdt_add_subnode(fdt, 0, "dialog");
		if (dialog_off < 0) return false;
	}

	int node;
	fdt_for_each_subnode(node, clipboard_fdt, clip_node) {
		const char *name = fdt_get_name(clipboard_fdt, node, NULL);
		char new_name[128];
		_mui_document_get_unique_dialog_name(fdt, name, new_name, sizeof(new_name));

		if (_mui_document_ensure_fdt_space(doc, fdt_totalsize(clipboard_fdt) + 256) != 0)
			return false;
		fdt = doc->content_blob.data;
		// re-fetch dialog_off
		dialog_off = fdt_path_offset(fdt, "/dialog");

		int new_node_off = fdt_add_subnode(fdt, dialog_off, new_name);
		if (new_node_off >= 0) {
			mui_resource_copy_node_content_recursive(clipboard_fdt, fdt, node, new_node_off);
		}
	}
	fdt_pack(fdt);
	return true;
}

bool
mui_document_paste_controls(
		mui_document_t *doc,
		const char *dialog_name,
		void *clipboard_fdt)
{
	int clip_node = fdt_path_offset(clipboard_fdt, "/clipboard");
	if (clip_node < 0) return false;

	void *fdt = doc->content_blob.data;
	char *path;
	asprintf(&path, "/dialog/%s/controls", dialog_name);
	int controls_node = fdt_path_offset(fdt, path);
	free(path);
	if (controls_node < 0) return false;

	uint32_t max_seq = 0;
	int offset;
	fdt_for_each_subnode(offset, fdt, controls_node) {
		uint32_t seq_id = _mui_document_get_seq_id_from_offset(fdt, offset);
		if (seq_id > max_seq)
			max_seq = seq_id;
	}

	// Unselect all existing controls
	fdt_for_each_subnode(offset, fdt, controls_node) {
		fdt_setprop_u32(fdt, offset, "dlge,selected", 0);
	}

	int node;
	fdt_for_each_subnode(node, clipboard_fdt, clip_node) {
		if (_mui_document_ensure_fdt_space(doc, fdt_totalsize(clipboard_fdt) + 256) != 0)
			return false;
		fdt = doc->content_blob.data;
		
		asprintf(&path, "/dialog/%s/controls", dialog_name);
		controls_node = fdt_path_offset(fdt, path);
		free(path);

		const char *src_name = fdt_get_name(clipboard_fdt, node, NULL);
		const char *at = strrchr(src_name, '@');
		char base_name[128] = "control";
		if (at) {
			size_t len = at - src_name;
			if (len > sizeof(base_name) - 1)
				len = sizeof(base_name) - 1;
			strncpy(base_name, src_name, len);
			base_name[len] = 0;
		} else {
			strncpy(base_name, src_name, sizeof(base_name) - 1);
			base_name[sizeof(base_name) - 1] = 0;
		}

		uint32_t new_seq_id = ++max_seq;
		char new_name[128];
		snprintf(new_name, sizeof(new_name), "%s@%u", base_name, new_seq_id);

		int new_node_off = fdt_add_subnode(fdt, controls_node, new_name);
		if (new_node_off >= 0) {
			mui_resource_copy_node_content_recursive(clipboard_fdt, fdt, node, new_node_off);

			// Offset position by 10,10 like in duplicate
			int len;
			const fdt32_t *bounds_p = fdt_getprop(fdt, new_node_off, "bounds", &len);
			if (bounds_p && len == sizeof(uint32_t) * 4) {
				fdt32_t new_bounds[4];
				memcpy(new_bounds, bounds_p, sizeof(new_bounds));
				new_bounds[0] = cpu_to_fdt32(fdt32_to_cpu(new_bounds[0]) + 10);
				new_bounds[1] = cpu_to_fdt32(fdt32_to_cpu(new_bounds[1]) + 10);
				fdt_setprop_inplace(fdt, new_node_off, "bounds",
						new_bounds, sizeof(new_bounds));
			}
			fdt_setprop_u32(fdt, new_node_off, "dlge,selected", 1);
		}
	}
	fdt_pack(fdt);
	return true;
}
