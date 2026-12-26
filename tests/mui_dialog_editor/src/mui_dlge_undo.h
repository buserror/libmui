/*
 * mui_dlge_undo.h
 *
 * Copyright (C) 2024 Michel Pollet <buserror@gmail.com>
 *
 * SPDX-License-Identifier: MIT
 */
#pragma once

#include "mui_document.h"

typedef struct mui_dlge_undo_stack_t mui_dlge_undo_stack_t;

mui_dlge_undo_stack_t *
mui_dlge_undo_stack_create(
		struct mui_document_t *doc);
void
mui_dlge_undo_stack_dispose(
		mui_dlge_undo_stack_t *stack);

void
mui_dlge_undo_stack_clear(
		mui_dlge_undo_stack_t *stack);

void
mui_dlge_undo_undo(
		mui_dlge_undo_stack_t *stack);
void
mui_dlge_undo_redo(
		mui_dlge_undo_stack_t *stack);

bool
mui_dlge_undo_can_undo(
		mui_dlge_undo_stack_t *stack);
bool
mui_dlge_undo_can_redo(
		mui_dlge_undo_stack_t *stack);

const char *
mui_dlge_undo_get_undo_action_name(
		mui_dlge_undo_stack_t *stack);
const char *
mui_dlge_undo_get_redo_action_name(
		mui_dlge_undo_stack_t *stack);

// These will create and execute a "do" action
bool
mui_document_do_add_dialog(
		struct mui_document_t *doc,
		const char *name, const char *title,
		int width, int height);
bool
mui_document_do_delete_dialog(
		struct mui_document_t *doc,
		const char *name);
bool
mui_document_do_duplicate_dialog(
		struct mui_document_t *doc,
		const char *name);
bool
mui_document_do_update_dialog(
		struct mui_document_t *doc,
		const char *old_name, const char *new_name, const char *title,
		int width, int height);

typedef struct mui_dlge_control_geom_t {
	uint32_t	seq_id;
	c2_rect_t	frame;
} mui_dlge_control_geom_t;

bool
mui_document_do_update_controls_geometry(
		struct mui_document_t *doc,
		const char *dialog_name,
		mui_dlge_control_geom_t *geoms,
		int count);

bool
mui_document_do_update_control_properties(
		struct mui_document_t *doc,
		const char *dialog_name,
		uint32_t seq_id,
		const mui_control_properties_t *props);

typedef struct mui_dlge_control_prop_t {
	uint32_t seq_id;
	mui_control_properties_t props;
} mui_dlge_control_prop_t;

bool
mui_document_do_update_controls_properties(
		struct mui_document_t *doc,
		const char *dialog_name,
		mui_dlge_control_prop_t *props_array,
		int count);

bool
mui_document_do_reorder_control(
		struct mui_document_t *doc,
		const char *dialog_name,
		uint32_t seq_id,
		bool to_front);

uint32_t
mui_document_do_create_control(
		struct mui_document_t *doc,
		const char *dialog_name,
		const char *compatible,
		uint8_t style,
		c2_rect_t frame);

bool
mui_document_do_delete_controls(
		struct mui_document_t *doc,
		const char *dialog_name,
		const uint32_t *seq_ids,
		int count);

bool
mui_document_do_duplicate_controls(
		struct mui_document_t *doc,
		const char *dialog_name,
		const uint32_t *seq_ids,
		int count);

bool
mui_document_do_paste_dialogs(
		struct mui_document_t *doc,
		void *clipboard_fdt);

bool
mui_document_do_paste_controls(
		struct mui_document_t *doc,
		const char *dialog_name,
		void *clipboard_fdt);
