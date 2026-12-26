/*
 * mui_dlge_undo.c
 *
 * Copyright (C) 2024 Michel Pollet <buserror@gmail.com>
 *
 * SPDX-License-Identifier: MIT
 */
#define _GNU_SOURCE // for asprintf
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mui_dlge_undo.h"
#include "mui_document.h"
#include "libfdt.h"
#include "mui_dlge_editor.h"
#include "mui/mui_resource.h"
#include "mui_dlge_editor.h"

// Prototypes for the actual implementation functions in mui_document.c
bool mui_document_add_dialog(mui_document_t *doc, const char *name, const char *title, int width, int height);
bool mui_document_delete_dialog(mui_document_t *doc, const char *name);
bool mui_document_duplicate_dialog(mui_document_t *doc, const char *name);
bool mui_document_update_dialog(mui_document_t *doc, const char *old_name, const char *new_name, const char *title, int width, int height);
bool mui_document_update_controls_geometry(
		mui_document_t *doc, const char *dialog_name, mui_dlge_control_geom_t *geoms, int count);
bool mui_document_update_control_properties(
		mui_document_t *doc, const char *dialog_name, uint32_t seq_id,
		const mui_control_properties_t *props);
bool mui_document_reorder_control(
		mui_document_t *doc,
		const char *dialog_name,
		uint32_t seq_id,
		bool to_front);
uint32_t mui_document_create_control(
		mui_document_t *doc, const char *dialog_name,
		const char *compatible, uint8_t style, c2_rect_t frame);
bool mui_document_delete_controls(
		mui_document_t *doc, const char *dialog_name, const uint32_t *seq_ids, int count);
bool mui_document_duplicate_controls(
		mui_document_t *doc, const char *dialog_name, const uint32_t *seq_ids, int count);
bool mui_document_paste_dialogs(
		mui_document_t *doc, void *clipboard_fdt);
bool mui_document_paste_controls(
		mui_document_t *doc, const char *dialog_name, void *clipboard_fdt);


typedef struct mui_dlge_undo_action_t {
	char * name;
	void * fdt_before;
	size_t fdt_before_size;
	void * fdt_after;
	size_t fdt_after_size;
} mui_dlge_undo_action_t;

DECLARE_C_ARRAY(mui_dlge_undo_action_t*, mui_dlge_undo_action_p_array, 16);
IMPLEMENT_C_ARRAY(mui_dlge_undo_action_p_array);

struct mui_dlge_undo_stack_t {
	mui_document_t *doc;
	mui_dlge_undo_action_p_array_t undo;
	mui_dlge_undo_action_p_array_t redo;
};

static void
_mui_dlge_undo_action_dispose(
		mui_dlge_undo_action_t *action)
{
	if (!action) return;
	free(action->name);
	free(action->fdt_before);
	free(action->fdt_after);
	free(action);
}

static void
_mui_dlge_undo_clear_stack(
		mui_dlge_undo_action_p_array_t *stack)
{
	for (uint i = 0; i < stack->count; i++)
		_mui_dlge_undo_action_dispose(stack->e[i]);
	mui_dlge_undo_action_p_array_clear(stack);
}

mui_dlge_undo_stack_t *
mui_dlge_undo_stack_create(
		mui_document_t *doc)
{
	mui_dlge_undo_stack_t *s = calloc(1, sizeof(*s));
	s->doc = doc;
	return s;
}

void
mui_dlge_undo_stack_dispose(
		mui_dlge_undo_stack_t *stack)
{
	if (!stack) return;
	_mui_dlge_undo_clear_stack(&stack->undo);
	_mui_dlge_undo_clear_stack(&stack->redo);
	free(stack);
}

void
mui_dlge_undo_stack_clear(
		mui_dlge_undo_stack_t *stack)
{
	if (!stack) return;
	_mui_dlge_undo_clear_stack(&stack->undo);
	_mui_dlge_undo_clear_stack(&stack->redo);
}

static void
_mui_document_set_content_blob(
		mui_document_t *doc,
		const void *data,
		size_t size)
{
	if (doc->content_blob.data)
		free(doc->content_blob.data);
	doc->content_blob.data = malloc(size);
	memcpy(doc->content_blob.data, data, size);
	doc->content_blob.size = size;

	if (doc->res_file)
		mui_resource_file_free(doc->res_file);
	doc->res_file = mui_resource_file_load_from_mem(
							doc->content_blob.data,
							doc->content_blob.size);
	mui_document_set_dirty(doc, true);
	mui_document_repopulate_listbox(doc);

	mui_window_t *win;
	TAILQ_FOREACH(win, &doc->win.ui->windows, self) {
		if (win->uid == MUI_DLGE_EDITOR_WINDOW_UID_BASE) {
			mui_dlge_editor_t *ed = (mui_dlge_editor_t *)win;
			if (ed->doc == doc) {
				mui_dlge_editor_repopulate_controls(win);
			}
		}
	}
}

void
mui_dlge_undo_undo(
		mui_dlge_undo_stack_t *stack)
{
	if (!stack || !stack->undo.count) return;
	mui_dlge_undo_action_t *action;
	if (mui_dlge_undo_action_p_array_pop(&stack->undo, &action)) {
		_mui_document_set_content_blob(stack->doc, action->fdt_before, action->fdt_before_size);
		mui_dlge_undo_action_p_array_add(&stack->redo, action);
	}
}

void
mui_dlge_undo_redo(
		mui_dlge_undo_stack_t *stack)
{
	if (!stack || !stack->redo.count) return;
	mui_dlge_undo_action_t *action;
	if (mui_dlge_undo_action_p_array_pop(&stack->redo, &action)) {
		_mui_document_set_content_blob(stack->doc, action->fdt_after, action->fdt_after_size);
		mui_dlge_undo_action_p_array_add(&stack->undo, action);
	}
}

bool
mui_dlge_undo_can_undo(
		mui_dlge_undo_stack_t *stack)
{
	return stack && stack->undo.count > 0;
}

bool
mui_dlge_undo_can_redo(
		mui_dlge_undo_stack_t *stack)
{
	return stack && stack->redo.count > 0;
}

static mui_dlge_undo_action_t *
_mui_dlge_undo_action_create(
		mui_document_t *doc,
		const char *name)
{
	mui_dlge_undo_action_t *a = calloc(1, sizeof(*a));
	a->name = strdup(name);
	a->fdt_before_size = doc->content_blob.size;
	a->fdt_before = malloc(a->fdt_before_size);
	memcpy(a->fdt_before, doc->content_blob.data, a->fdt_before_size);
	return a;
}

static void
_mui_dlge_undo_action_commit(
		mui_dlge_undo_stack_t *stack,
		mui_dlge_undo_action_t *action)
{
	mui_document_t *doc = stack->doc;
	action->fdt_after_size = doc->content_blob.size;
	action->fdt_after = malloc(action->fdt_after_size);
	memcpy(action->fdt_after, doc->content_blob.data, action->fdt_after_size);

	_mui_dlge_undo_clear_stack(&stack->redo);
	mui_dlge_undo_action_p_array_add(&stack->undo, action);
	mui_document_set_dirty(doc, true);

	if (doc->res_file)
		mui_resource_file_free(doc->res_file);
	doc->res_file = mui_resource_file_load_from_mem(
							doc->content_blob.data,
							doc->content_blob.size);

	mui_document_repopulate_listbox(doc);

	mui_window_t *win;
	TAILQ_FOREACH(win, &doc->win.ui->windows, self) {
		if (win->uid == MUI_DLGE_EDITOR_WINDOW_UID_BASE) {
			mui_dlge_editor_t *ed = (mui_dlge_editor_t *)win;
			if (ed->doc == doc) {
				mui_dialog_properties_t props;
				if (mui_document_get_dialog_properties(ed->doc, ed->dialog_name, &props)) {
					mui_window_set_title(win, props.title);
				}
				// This might be overkill for just a resize, but it will reflect
				// any property changes correctly.
				mui_dlge_editor_repopulate_controls(win);
			}
		}
	}
}


bool
mui_document_do_add_dialog(
		struct mui_document_t *doc,
		const char *name, const char *title,
		int width, int height)
{
	printf("mui_document_do_add_dialog: creating undo action\n");
	mui_dlge_undo_action_t *action = _mui_dlge_undo_action_create(doc, "Add Dialog");
	printf("mui_document_do_add_dialog: calling mui_document_add_dialog\n");
	if (!mui_document_add_dialog(doc, name, title, width, height)) {
		printf("mui_document_do_add_dialog: mui_document_add_dialog failed\n");
		_mui_document_set_content_blob(doc, action->fdt_before, action->fdt_before_size);
		_mui_dlge_undo_action_dispose(action);
		return false;
	}
	printf("mui_document_do_add_dialog: committing undo action\n");
	_mui_dlge_undo_action_commit(doc->undo_stack, action);
	mui_document_set_dirty(doc, true);
	return true;
}

bool
mui_document_do_duplicate_controls(
		struct mui_document_t *doc,
		const char *dialog_name,
		const uint32_t *seq_ids,
		int count)
{
	mui_dlge_undo_action_t *action = _mui_dlge_undo_action_create(doc, "Duplicate Control(s)");
	if (!mui_document_duplicate_controls(doc, dialog_name, seq_ids, count)) {
		_mui_document_set_content_blob(doc, action->fdt_before, action->fdt_before_size);
		_mui_dlge_undo_action_dispose(action);
		return false;
	}
	_mui_dlge_undo_action_commit(doc->undo_stack, action);
	return true;
}

const char *
mui_dlge_undo_get_undo_action_name(
		mui_dlge_undo_stack_t *stack)
{
	if (!stack || !stack->undo.count)
		return NULL;
	mui_dlge_undo_action_t *action = stack->undo.e[stack->undo.count - 1];
	return action->name;
}

const char *
mui_dlge_undo_get_redo_action_name(
		mui_dlge_undo_stack_t *stack)
{
	if (!stack || !stack->redo.count)
		return NULL;
	mui_dlge_undo_action_t *action = stack->redo.e[stack->redo.count - 1];
	return action->name;
}

// This function needs a dialog name, but it's not clear where to get it from
// as it's not passed down. This will require more refactoring.
// For now, let's assume the active editor window's dialog.
#include "mui_dlge_editor.h"

bool
mui_document_do_reorder_control(
		struct mui_document_t *doc,
		const char *dialog_name,
		uint32_t seq_id,
		bool to_front)
{
	mui_dlge_undo_action_t *action = _mui_dlge_undo_action_create(doc, "Reorder Control");
	if (!mui_document_reorder_control(doc, dialog_name, seq_id, to_front)) {
		_mui_document_set_content_blob(doc, action->fdt_before, action->fdt_before_size);
		_mui_dlge_undo_action_dispose(action);
		return false;
	}
	_mui_dlge_undo_action_commit(doc->undo_stack, action);
	return true;
}

bool
mui_document_do_update_control_properties(
		struct mui_document_t *doc,
		const char *dialog_name,
		uint32_t seq_id,
		const mui_control_properties_t *props)
{
	mui_dlge_undo_action_t *action = _mui_dlge_undo_action_create(doc, "Update Properties");
	if (!mui_document_update_control_properties(doc, dialog_name, seq_id, props)) {
		_mui_document_set_content_blob(doc, action->fdt_before, action->fdt_before_size);
		_mui_dlge_undo_action_dispose(action);
		return false;
	}
	_mui_dlge_undo_action_commit(doc->undo_stack, action);
	return true;
}

bool
mui_document_do_update_controls_properties(
		struct mui_document_t *doc,
		const char *dialog_name,
		mui_dlge_control_prop_t *props_array,
		int count)
{
	if (count <= 0) return true;
	mui_dlge_undo_action_t *action = _mui_dlge_undo_action_create(doc, "Update Properties");
	for (int i = 0; i < count; i++) {
		if (!mui_document_update_control_properties(doc, dialog_name, props_array[i].seq_id, &props_array[i].props)) {
			_mui_document_set_content_blob(doc, action->fdt_before, action->fdt_before_size);
			_mui_dlge_undo_action_dispose(action);
			return false;
		}
	}
	_mui_dlge_undo_action_commit(doc->undo_stack, action);
	return true;
}

bool
mui_document_do_update_controls_geometry(
		struct mui_document_t *doc,
		const char *dialog_name,
		mui_dlge_control_geom_t *geoms,
		int count)
{
	mui_dlge_undo_action_t *action = _mui_dlge_undo_action_create(doc, "Move/Resize Controls");
	if (!mui_document_update_controls_geometry(doc, dialog_name, geoms, count)) {
		_mui_document_set_content_blob(doc, action->fdt_before, action->fdt_before_size);
		_mui_dlge_undo_action_dispose(action);
		return false;
	}
	_mui_dlge_undo_action_commit(doc->undo_stack, action);
	return true;
}

bool
mui_document_do_delete_dialog(
		struct mui_document_t *doc,
		const char *name)
{
	mui_dlge_undo_action_t *action = _mui_dlge_undo_action_create(doc, "Delete Dialog");
	if (!mui_document_delete_dialog(doc, name)) {
		_mui_document_set_content_blob(doc, action->fdt_before, action->fdt_before_size);
		_mui_dlge_undo_action_dispose(action);
		return false;
	}
	_mui_dlge_undo_action_commit(doc->undo_stack, action);
	return true;
}

bool
mui_document_do_duplicate_dialog(
		struct mui_document_t *doc,
		const char *name)
{
	mui_dlge_undo_action_t *action = _mui_dlge_undo_action_create(doc, "Duplicate Dialog");
	if (!mui_document_duplicate_dialog(doc, name)) {
		_mui_document_set_content_blob(doc, action->fdt_before, action->fdt_before_size);
		_mui_dlge_undo_action_dispose(action);
		return false;
	}
	_mui_dlge_undo_action_commit(doc->undo_stack, action);
	return true;
}

bool
mui_document_do_update_dialog(
		struct mui_document_t *doc,
		const char *old_name, const char *new_name, const char *title,
		int width, int height)
{
	mui_dlge_undo_action_t *action = _mui_dlge_undo_action_create(doc, "Update Dialog");
	if (!mui_document_update_dialog(doc, old_name, new_name, title, width, height)) {
		_mui_document_set_content_blob(doc, action->fdt_before, action->fdt_before_size);
		_mui_dlge_undo_action_dispose(action);
		return false;
	}
	_mui_dlge_undo_action_commit(doc->undo_stack, action);
	return true;
}

uint32_t
mui_document_do_create_control(
		struct mui_document_t *doc,
		const char *dialog_name,
		const char *compatible,
		uint8_t style,
		c2_rect_t frame)
{
	mui_dlge_undo_action_t *action = _mui_dlge_undo_action_create(doc, "Create Control");
	uint32_t new_seq_id = mui_document_create_control(doc, dialog_name, compatible, style, frame);
	if (new_seq_id == 0) {
		_mui_document_set_content_blob(doc, action->fdt_before, action->fdt_before_size);
		_mui_dlge_undo_action_dispose(action);
		return new_seq_id;
	}
	_mui_dlge_undo_action_commit(doc->undo_stack, action);
	return new_seq_id;
}

bool
mui_document_do_delete_controls(
		struct mui_document_t *doc,
		const char *dialog_name,
		const uint32_t *seq_ids,
		int count)
{
	mui_dlge_undo_action_t *action = _mui_dlge_undo_action_create(doc, "Delete Control(s)");
	if (!mui_document_delete_controls(doc, dialog_name, seq_ids, count)) {
		_mui_document_set_content_blob(doc, action->fdt_before, action->fdt_before_size);
		_mui_dlge_undo_action_dispose(action);
		return false;
	}
	_mui_dlge_undo_action_commit(doc->undo_stack, action);
	return true;
}

bool
mui_document_do_paste_dialogs(
		struct mui_document_t *doc,
		void *clipboard_fdt)
{
	mui_dlge_undo_action_t *action = _mui_dlge_undo_action_create(doc, "Paste Dialog(s)");
	if (!mui_document_paste_dialogs(doc, clipboard_fdt)) {
		_mui_document_set_content_blob(doc, action->fdt_before, action->fdt_before_size);
		_mui_dlge_undo_action_dispose(action);
		return false;
	}
	_mui_dlge_undo_action_commit(doc->undo_stack, action);
	return true;
}

bool
mui_document_do_paste_controls(
		struct mui_document_t *doc,
		const char *dialog_name,
		void *clipboard_fdt)
{
	mui_dlge_undo_action_t *action = _mui_dlge_undo_action_create(doc, "Paste Control(s)");
	if (!mui_document_paste_controls(doc, dialog_name, clipboard_fdt)) {
		_mui_document_set_content_blob(doc, action->fdt_before, action->fdt_before_size);
		_mui_dlge_undo_action_dispose(action);
		return false;
	}
	_mui_dlge_undo_action_commit(doc->undo_stack, action);
	return true;
}
