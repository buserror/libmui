/*
 * mui_dlge_select.c
 *
 * Copyright (C) 2024 Michel Pollet <buserror@gmail.com>
 *
 * SPDX-License-Identifier: MIT
 */
#define _GNU_SOURCE // for asprintf
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mui_dlge_select.h"
#include "mui_dlge_editor.h"
#include "mui_dlge_undo.h"

// Define this here, so we can use it in this file
DECLARE_C_ARRAY(mui_control_t *, mui_control_ptr_array, 8);
IMPLEMENT_C_ARRAY(mui_control_ptr_array);

DECLARE_C_ARRAY(uint32_t, seq_id_array, 8);
IMPLEMENT_C_ARRAY(seq_id_array);

void
mui_dlge_snap_pt(
		c2_pt_t *p,
		bool snap)
{
	if (!snap) return;
	const int grid_size = 10;
	p->x = (int)((p->x + grid_size / 2) / grid_size) * grid_size;
	p->y = (int)((p->y + grid_size / 2) / grid_size) * grid_size;
}

static void
_mui_dlge_get_selected_controls(
		mui_dlge_editor_t *ed,
		mui_control_ptr_array_t *selected)
{
	mui_control_ptr_array_init(selected);
	mui_control_t *c = mui_controls_first(&ed->win.controls, MUI_CONTROLS_ALL);
	while (c) {
		if (c != ed->growbox) {
			mui_dlge_control_state_t *s = mui_dlge_editor_get_control_state(c);
			if (s && s->is_selected)
				mui_control_ptr_array_add(selected, c);
		}
		c = mui_controls_next(c, MUI_CONTROLS_ALL);
	}
}

void
mui_dlge_do_control_align(
		mui_window_t *editor_win,
		uint32_t command)
{
	if (!editor_win || editor_win->uid != MUI_DLGE_EDITOR_WINDOW_UID_BASE)
		return;
	mui_dlge_editor_t *ed = (mui_dlge_editor_t*)editor_win;
	mui_control_ptr_array_t selected;
	_mui_dlge_get_selected_controls(ed, &selected);

	if (selected.count < 2) {
		mui_control_ptr_array_free(&selected);
		return;
	}
	c2_rect_t bbox = mui_dlge_editor_get_logical_bounds(selected.e[0]);
	for (uint i = 1; i < selected.count; i++) {
		c2_rect_t frame = mui_dlge_editor_get_logical_bounds(selected.e[i]);
		bbox.l = PMIN(bbox.l, frame.l);
		bbox.t = PMIN(bbox.t, frame.t);
		bbox.r = PMAX(bbox.r, frame.r);
		bbox.b = PMAX(bbox.b, frame.b);
	}

	mui_dlge_control_geom_t *geoms = calloc(selected.count, sizeof(*geoms));
	for (uint i = 0; i < selected.count; i++) {
		mui_control_t *c = selected.e[i];
		mui_dlge_control_state_t *s = mui_dlge_editor_get_control_state(c);
		geoms[i].seq_id = s->seq_id;
		geoms[i].frame = mui_dlge_editor_get_logical_bounds(c);
		c2_rect_t *frame = &geoms[i].frame;
		c2_coord_t w = c2_rect_width(frame);
		c2_coord_t h = c2_rect_height(frame);
		switch (command) {
			case MUI_CMD_CONTROL_ALIGN_LEFT: frame->l = bbox.l; frame->r = frame->l + w; break;
			case MUI_CMD_CONTROL_ALIGN_RIGHT: frame->r = bbox.r; frame->l = frame->r - w; break;
			case MUI_CMD_CONTROL_ALIGN_TOP: frame->t = bbox.t; frame->b = frame->t + h; break;
			case MUI_CMD_CONTROL_ALIGN_BOTTOM: frame->b = bbox.b; frame->t = frame->b - h; break;
			case MUI_CMD_CONTROL_ALIGN_HCENTER: {
				c2_coord_t center = bbox.l + c2_rect_width(&bbox) / 2;
				frame->l = center - w/2; frame->r = frame->l + w;
			} break;
			case MUI_CMD_CONTROL_ALIGN_VCENTER: {
				c2_coord_t center = bbox.t + c2_rect_height(&bbox) / 2;
				frame->t = center - h/2; frame->b = frame->t + h;
			} break;
		}
	}
	mui_document_do_update_controls_geometry(ed->doc, ed->dialog_name, geoms, selected.count);
	free(geoms);
	mui_control_ptr_array_free(&selected);
}

void
mui_dlge_do_control_label_align(
		mui_window_t *editor_win,
		uint32_t command)
{
	if (!editor_win || editor_win->uid != MUI_DLGE_EDITOR_WINDOW_UID_BASE)
		return;
	mui_dlge_editor_t *ed = (mui_dlge_editor_t*)editor_win;
	seq_id_array_t selected;
	seq_id_array_init(&selected);

	mui_control_t *c = mui_controls_first(&ed->win.controls, MUI_CONTROLS_ALL);
	while (c) {
		if (c != ed->growbox) {
			mui_dlge_control_state_t *s = mui_dlge_editor_get_control_state(c);
			if (s && s->is_selected)
				seq_id_array_add(&selected, s->seq_id);
		}
		c = mui_controls_next(c, MUI_CONTROLS_ALL);
	}

	if (selected.count == 0) {
		seq_id_array_free(&selected);
		return;
	}

	mui_dlge_control_prop_t *props_array = calloc(selected.count, sizeof(mui_dlge_control_prop_t));
	int props_count = 0;

	for (uint i = 0; i < selected.count; i++) {
		uint32_t seq_id = selected.e[i];
		mui_control_properties_t props;
		if (mui_document_get_control_properties(ed->doc, ed->dialog_name, seq_id, &props)) {
			if (strcmp(props.compatible, "mui,label") == 0 ||
					strcmp(props.compatible, "mui,groupbox") == 0) {
				uint32_t h_mask = MUI_TEXT_ALIGN_LEFT | MUI_TEXT_ALIGN_CENTER | MUI_TEXT_ALIGN_RIGHT;
				uint32_t v_mask = MUI_TEXT_ALIGN_TOP | MUI_TEXT_ALIGN_MIDDLE | MUI_TEXT_ALIGN_BOTTOM;
				uint32_t old_flags = props.flags;
				switch (command) {
					case MUI_CMD_CONTROL_ALIGN_LABEL_LEFT: props.flags = (props.flags & ~h_mask) | MUI_TEXT_ALIGN_LEFT; break;
					case MUI_CMD_CONTROL_ALIGN_LABEL_CENTER: props.flags = (props.flags & ~h_mask) | MUI_TEXT_ALIGN_CENTER; break;
					case MUI_CMD_CONTROL_ALIGN_LABEL_RIGHT: props.flags = (props.flags & ~h_mask) | MUI_TEXT_ALIGN_RIGHT; break;
					case MUI_CMD_CONTROL_ALIGN_LABEL_TOP: props.flags = (props.flags & ~v_mask) | MUI_TEXT_ALIGN_TOP; break;
					case MUI_CMD_CONTROL_ALIGN_LABEL_MIDDLE: props.flags = (props.flags & ~v_mask) | MUI_TEXT_ALIGN_MIDDLE; break;
					case MUI_CMD_CONTROL_ALIGN_LABEL_BOTTOM: props.flags = (props.flags & ~v_mask) | MUI_TEXT_ALIGN_BOTTOM; break;
				}
				if (props.flags != old_flags) {
					props_array[props_count].seq_id = seq_id;
					props_array[props_count].props = props;
					props_count++;
				}
			}
		}
	}

	if (props_count > 0) {
		mui_document_do_update_controls_properties(ed->doc, ed->dialog_name, props_array, props_count);
	}

	free(props_array);
	seq_id_array_free(&selected);
}
