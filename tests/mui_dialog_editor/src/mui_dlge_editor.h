/*
 * mui_dlge_editor.h
 *
 * Copyright (C) 2024 Michel Pollet <buserror@gmail.com>
 *
 * SPDX-License-Identifier: MIT
 */
#pragma once

#include "mui.h"
#include "mui_document.h"

#include "c2_arrays.h"

extern bool g_grid_enabled;
extern bool g_show_outlines;
extern bool g_show_tab_order;

#define MUI_DLGE_EDITOR_WINDOW_UID_BASE FCC('d','l','g','e')

typedef struct mui_dlge_control_state_t {
	uint8_t				is_selected:1;
	uint32_t			seq_id;
} mui_dlge_control_state_t;

typedef struct mui_dlge_editor_t {
	mui_window_t		win;
	mui_wdef_p			main_wdef;
	mui_document_t *	doc;
	char *				dialog_name;
	mui_control_t *		growbox;
	// internal state for editing
	struct {
		uint8_t			mouse_down:1,
						dragging_selection:1,
						moving_selection:1,
						resizing_selection:1;
		uint8_t			resize_handle_idx; // 0-7, or 8 for none
		char			drag_axis_lock; // 'h', 'v', or 0
		c2_rect_t		selection_rect; // marquee selection
		c2_pt_t			drag_start;
		c2_pt_t			drag_current;
		c2_rect_t		resize_handles[8];
		c2_rect_t		selection_bbox;
	}					state;
	c2_rect_array_t 	selection_frames;
	// internal state for control creation
	struct {
		bool				is_creating;
		c2_rect_t			drag_rect;
	}					creation;
} mui_dlge_editor_t;

// Opens an editor for a specific dialog. Brings to front if already open.
mui_window_t *
mui_dlge_editor_open(
		mui_t *ui,
		mui_document_t *doc,
		const char *dialog_name);

// Repopulate controls from FDT
void
mui_dlge_editor_repopulate_controls(
		mui_window_t *win);

void
mui_dlge_editor_select_all(
		mui_window_t *win);

void
mui_dlge_editor_deselect_all(
		mui_window_t *win);

uint32_t
mui_dlge_editor_get_first_selected_seq_id(
		mui_window_t *win);

mui_dlge_control_state_t*
mui_dlge_editor_get_control_state(
		mui_control_t *c);

/*
 * Returns the logical bounds of a control. This is important for controls
 * like default buttons that expand their visual frame to accommodate extra
 * rings or insets. Using this ensure we don't save inflated bounds back
 * into the document.
 */
c2_rect_t
mui_dlge_editor_get_logical_bounds(
		mui_control_t *c);

/*
 * Returns the visual bounds of a control from its logical bounds.
 * This is used during drag/resize to ensure default buttons maintain
 * their correct visual size when being updated.
 */
c2_rect_t
mui_dlge_editor_logical_to_visual_bounds(
		mui_control_t *c,
		c2_rect_t logical);
