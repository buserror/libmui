/*
 * mui_document.h
 *
 * Copyright (C) 2024 Michel Pollet <buserror@gmail.com>
 *
 * SPDX-License-Identifier: MIT
 */
#pragma once

#include "mui.h"

// Forward declare
typedef struct mui_dlge_undo_stack_t mui_dlge_undo_stack_t;

DECLARE_C_ARRAY(int, fdt_offset_array, 8);
IMPLEMENT_C_ARRAY(fdt_offset_array);

/*
 * Documents all have this kind of uid base, so we can identify them
 * easily. Note they are not indexed, if you want an index, use your own
 * mechanism.
 */
#define MUI_DOCUMENT_WINDOW_UID_BASE FCC('d','o','c','u')

typedef struct mui_dialog_properties_t {
	char 		title[64];
	uint32_t	width;
	uint32_t	height;
} mui_dialog_properties_t;

typedef struct mui_control_properties_t {
	char 		compatible[32];
	char 		label[64];
	char		id[5]; // 4 chars + null
	c2_rect_t	frame;
	bool		is_default;
	bool		disabled;
	uint32_t	flags;
	uint32_t 	uid_mask;
	char 		font[64];
	mui_key_equ_t key_equ;
} mui_control_properties_t;

enum mui_document_action_e {
	MUI_DOCUMENT_ACTION_DIRTY_CHANGED = FCC('d','d','r','t'),
};

typedef struct mui_document_t {
	mui_window_t		win;
	mui_wdef_p			main_wdef;
	mui_control_t *		listbox;
	mui_control_t *		growbox;
	// other document properties can go here
	bool				dirty;
	char *				pathname;
	char *				original_title;
	struct {
		void * 				data;
		size_t 				size;
	}					content_blob;
	mui_resource_file_t *res_file;
	mui_dlge_undo_stack_t *undo_stack;
} mui_document_t;

// create a new empty document
mui_window_t *
mui_document_new(
		mui_t * 	ui );
// open a document from a file
mui_window_t *
mui_document_open(
		mui_t * 	ui,
		const char *pathname );

int
mui_document_count(
		mui_t * 	ui );

mui_document_t *
mui_document_get_by_index(
		mui_t * 	ui,
		int 		index );

bool
mui_document_get_dialog_properties(
		mui_document_t *doc,
		const char *name,
		mui_dialog_properties_t *props);

bool
mui_document_get_control_properties(
		mui_document_t *doc,
		const char *dialog_name,
		uint32_t seq_id,
		mui_control_properties_t *props);

bool
mui_document_update_dialog(
		mui_document_t *doc,
		const char *old_name, const char *new_name, const char *title,
		int width, int height);

bool
mui_document_update_control_properties(
		mui_document_t *doc,
		const char *dialog_name,
		uint32_t seq_id,
		const mui_control_properties_t *props);

uint32_t
mui_document_create_control(
		mui_document_t *doc,
		const char *dialog_name,
		const char *compatible,
		uint8_t style,
		c2_rect_t frame);

bool
mui_document_reorder_control(
		struct mui_document_t *doc,
		const char *dialog_name,
		uint32_t seq_id,
		bool to_front);

bool
mui_document_delete_controls(
		struct mui_document_t *doc,
		const char *dialog_name,
		const uint32_t *seq_ids,
		int count);

bool
mui_document_duplicate_controls(
		struct mui_document_t *doc,
		const char *dialog_name,
		const uint32_t *seq_ids,
		int count);

/*
 * Set the selection state of a control in the document's FDT.
 * This function modifies the FDT blob. If the 'dlge,selected' property
 * doesn't exist, it will be created, which may cause the FDT to be
 * reallocated, invalidating existing fdt_offsets for other nodes.
 * It is primarily intended for operations that are captured by the undo/redo
 * system, so that selection state is restored correctly.
 */
bool
mui_document_set_control_selected(
		struct mui_document_t *doc,
		const char *dialog_name,
		uint32_t seq_id,
		bool selected);

// internal, finds the fdt offset of a control from its sequence id.
int
mui_document_get_offset_from_seq_id(
		const void *fdt, const char *dialog_name, uint32_t seq_id);

void
mui_document_set_pathname(
		mui_document_t *doc,
		const char *pathname);
const char *
mui_document_get_pathname(
		mui_document_t *doc);
bool
mui_document_is_dirty(
		mui_document_t *doc);
void
mui_document_set_dirty(
		mui_document_t *doc,
		bool dirty);

void
mui_document_repopulate_listbox(
		mui_document_t *doc);

void
mui_document_revert(
		mui_document_t *doc);

bool
mui_document_save(
		mui_document_t *doc,
		const char *pathname);
