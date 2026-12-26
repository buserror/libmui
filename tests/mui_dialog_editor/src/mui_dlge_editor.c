/*
 * mui_dlge_editor.c
 *
 * Copyright (C) 2024 Michel Pollet <buserror@gmail.com>
 *
 * SPDX-License-Identifier: MIT
 */
#define _GNU_SOURCE // for asprintf
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mui_dlge_editor.h"
#include "mui_dlge_undo.h"
#include "mui/mui_resource.h" // for iterators
#include "libfdt.h"
#include "c2_geometry.h"
#include "cg.h"
#include "mui_dlge_control_props.h"
#include "mui_dlge_palette.h"
#include "mui_dialog_editor_cmds.h"
#include "mui_dlge_select.h"
#include "mui/mui_dialog.h"
#include "mui_dlge_menus.h"
#include "fonts/mui_geneva_font.h"

static mui_font_t *s_geneva_font = NULL;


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

static int
_editor_window_action(
		mui_window_t * win,
		void * 			cb_param,
		uint32_t 		what,
		void * 			param)
{
	mui_dlge_editor_t * ed = cb_param;

	switch (what) {
		case MUI_DOCUMENT_ACTION_DIRTY_CHANGED: {
			bool is_dirty = *(bool*)param;
			mui_document_set_dirty(ed->doc, is_dirty);
		} break;
	}
	return 0;
}


#define MUI_DLGE_ACTION_GET_PARAM FCC('g','p','a','r')

// forward declare
static bool mui_wdef_dlge_editor(struct mui_window_t * win, uint8_t what, void * param);

static void _mui_dlge_editor_draw_post(
		mui_dlge_editor_t *ed, mui_drawable_t *dr);
static bool _mui_dlge_editor_event_buttondown(
		mui_dlge_editor_t *ed, mui_event_t *ev, c2_pt_t pt);
static bool _mui_dlge_editor_event_drag(
		mui_dlge_editor_t *ed, mui_event_t *ev, c2_pt_t pt);
static bool _mui_dlge_editor_event_buttonup(
		mui_dlge_editor_t *ed, mui_event_t *ev, c2_pt_t pt);
static bool _mui_dlge_editor_event_keydown(
		mui_dlge_editor_t *ed, mui_event_t *ev);

static int
_mui_dlge_control_action(
		mui_control_t *c,
		void *cb_param,
		uint32_t what,
		void *param)
{
	mui_dlge_control_state_t *state = cb_param;
	switch (what) {
		case MUI_DLGE_ACTION_GET_PARAM:
			*(mui_dlge_control_state_t**)param = state;
			return 1; // handled
	}
	return 0; // not handled
}

static void
_mui_dlge_editor_control_cb(
		mui_control_t *c,
		int fdt_offset,
		void *param)
{
	mui_dlge_editor_t *ed = param;
	// for now, use offset as UID, it's unique within the FDT
	mui_dlge_control_state_t *state = calloc(1, sizeof(*state));
	state->seq_id = _mui_document_get_seq_id_from_offset(ed->doc->content_blob.data, fdt_offset);

	const fdt32_t *sel = fdt_getprop(ed->doc->content_blob.data, fdt_offset, "dlge,selected", NULL);
	if (sel)
		state->is_selected = fdt32_to_cpu(*sel);

	mui_control_set_action(c, _mui_dlge_control_action, state);
}

mui_dlge_control_state_t*
mui_dlge_editor_get_control_state(
		mui_control_t *c)
{
	if (!c) return NULL;
	mui_dlge_control_state_t *state = NULL;
	mui_control_action(c, MUI_DLGE_ACTION_GET_PARAM, &state);
	return state;
}

c2_rect_t
mui_dlge_editor_get_logical_bounds(
		mui_control_t *c)
{
	mui_cdef_desc_t desc = {};
	if (c->cdef && c->cdef(c, MUI_CDEF_GET_DESC, &desc)) {
		return desc.bounds;
	}
	return c->frame;
}

c2_rect_t
mui_dlge_editor_logical_to_visual_bounds(
		mui_control_t *c,
		c2_rect_t logical)
{
	if (c->type == FCC('b','u','t','n') && c->style == MUI_BUTTON_STYLE_DEFAULT) {
		c2_rect_inset(&logical, -4, -4);
	}
	return logical;
}

static int
_mui_dlge_editor_resize_action(
		mui_control_t * c,
		void * 			cb_param,
		uint32_t 		what,
		void * 			param)
{
	mui_dlge_editor_t *ed = cb_param;
	if (what == MUI_WINDOW_ACTION_RESIZE) {
		mui_window_resize_info_t *ri = param;
		c2_pt_t content_size = ri->proposed_size;

		mui_dialog_properties_t props;
		if (mui_document_get_dialog_properties(ed->doc, ed->dialog_name, &props)) {
			c2_coord_t width_diff = c2_rect_width(&ed->win.frame) - c2_rect_width(&ed->win.content);
			c2_coord_t height_diff = c2_rect_height(&ed->win.frame) - c2_rect_height(&ed->win.content);
			// this bypasses undo, but that's fine for window resize
			mui_document_update_dialog(ed->doc,
					ed->dialog_name, ed->dialog_name, props.title,
					content_size.x + width_diff, content_size.y + height_diff);
		}
		float sbar_size = mui_font_find(ed->win.ui, "main", 0)->size;
		c2_rect_t grow_frame = C2_RECT_WH(
			content_size.x - sbar_size,
			content_size.y - sbar_size,
			sbar_size, sbar_size);
		mui_control_set_frame(ed->growbox, &grow_frame);
	}
	return 0;
}


mui_window_t *
mui_dlge_editor_open(
		mui_t *ui,
		mui_document_t *doc,
		const char *dialog_name)
{
	mui_window_t *win;
	TAILQ_FOREACH(win, &ui->windows, self) {
		if (win->wdef == mui_wdef_dlge_editor) {
			mui_dlge_editor_t *ed = (mui_dlge_editor_t*)win;
			if (ed->doc == doc && strcmp(ed->dialog_name, dialog_name) == 0) {
				mui_window_select(win);
				return win;
			}
		}
	}
	mui_dialog_properties_t props;
	if (!mui_document_get_dialog_properties(doc, dialog_name, &props))
		return NULL;

	c2_rect_t wpos = C2_RECT_WH(0, 0, props.width, props.height);
	// TODO cascade windows
	c2_rect_offset(&wpos, 80, 100);

	mui_window_t *w = mui_window_create(ui, wpos, NULL,
				MUI_WINDOW_LAYER_NORMAL | MUI_WINDOW_FLAGS_CLOSEBOX,
				props.title, sizeof(mui_dlge_editor_t));
	mui_dlge_editor_t *ed = (mui_dlge_editor_t *)w;
	w->uid = MUI_DLGE_EDITOR_WINDOW_UID_BASE;
	mui_window_set_action(w, _editor_window_action, ed);
	ed->doc = doc;
	ed->dialog_name = strdup(dialog_name);
	ed->main_wdef = w->wdef;
	w->wdef = mui_wdef_dlge_editor;

	float sbar_size = mui_font_find(ui, "main", 0)->size;
	c2_rect_t grow_frame = C2_RECT_WH(
		c2_rect_width(&w->content) - sbar_size,
		c2_rect_height(&w->content) - sbar_size,
		sbar_size, sbar_size);
	mui_growingbox_desc_t desc = {
		.min_size = {{ 100, 50 }},
	};
	ed->growbox = mui_growingbox_new(w, grow_frame, &desc);
	mui_control_set_action(ed->growbox, _mui_dlge_editor_resize_action, ed);

	c2_rect_array_init(&ed->selection_frames);
	mui_dlge_editor_repopulate_controls(w);
	return w;
}

void
mui_dlge_editor_repopulate_controls(
		mui_window_t *win)
{
	if (!win || win->uid != MUI_DLGE_EDITOR_WINDOW_UID_BASE)
		return;
	mui_dlge_editor_t *ed = (mui_dlge_editor_t *)win;

	// First, remove all existing controls except the growbox
	mui_control_t *c = mui_controls_first(&ed->win.controls, MUI_CONTROLS_ALL);
	while (c) {
		mui_control_t *next = mui_controls_next(c, MUI_CONTROLS_ALL);
		if (c != ed->growbox) {
			mui_dlge_control_state_t *state = mui_dlge_editor_get_control_state(c);
			if (state)
				free(state);
			mui_control_dispose(c);
		}
		c = next;
	}

	if (!ed->doc || !ed->doc->res_file)
		return;
	void *fdt = ed->doc->content_blob.data;
	char *path;
	asprintf(&path, "/dialog/%s/controls", ed->dialog_name);
	int controls_node = fdt_path_offset(fdt, path);
	free(path);

	mui_dialog_populate_controls(win, fdt, controls_node,
			_mui_dlge_editor_control_cb, ed);
	mui_window_inval(win, NULL);
}

void
mui_dlge_editor_select_all(
		mui_window_t *win)
{
	if (!win || win->uid != MUI_DLGE_EDITOR_WINDOW_UID_BASE)
		return;
	mui_dlge_editor_t *ed = (mui_dlge_editor_t*)win;
	mui_control_t *c = mui_controls_first(&win->controls, MUI_CONTROLS_ALL);
	while (c) {
		if (c != ed->growbox) {
			mui_dlge_control_state_t *state = mui_dlge_editor_get_control_state(c);
			if (state) {
				state->is_selected = true;
				mui_document_set_control_selected(ed->doc, ed->dialog_name, state->seq_id, true);
			}
		}
		c = mui_controls_next(c, MUI_CONTROLS_ALL);
	}
	mui_window_inval(win, NULL);
}

void
mui_dlge_editor_deselect_all(
		mui_window_t *win)
{
	if (!win || win->uid != MUI_DLGE_EDITOR_WINDOW_UID_BASE)
		return;
	mui_dlge_editor_t *ed = (mui_dlge_editor_t*)win;
	mui_control_t *c = mui_controls_first(&win->controls, MUI_CONTROLS_ALL);
	while (c) {
		if (c != ed->growbox) {
			mui_dlge_control_state_t *state = mui_dlge_editor_get_control_state(c);
			if (state && state->is_selected) {
				state->is_selected = false;
				mui_document_set_control_selected(ed->doc, ed->dialog_name, state->seq_id, false);
			}
		}
		c = mui_controls_next(c, MUI_CONTROLS_ALL);
	}
	mui_window_inval(win, NULL);
}

uint32_t
mui_dlge_editor_get_first_selected_seq_id(
		mui_window_t *win)
{
	if (!win || win->uid != MUI_DLGE_EDITOR_WINDOW_UID_BASE)
		return 0;
	mui_dlge_editor_t *ed = (mui_dlge_editor_t*)win;
	int selection_count = 0;
	uint32_t first_seq_id = 0;
	mui_control_t *c = mui_controls_first(&ed->win.controls, MUI_CONTROLS_ALL);
	while (c) {
		mui_dlge_control_state_t *s = mui_dlge_editor_get_control_state(c);
		if (s && s->is_selected) {
			selection_count++;
			if (first_seq_id == 0)
				first_seq_id = s->seq_id;
		}
		c = mui_controls_next(c, MUI_CONTROLS_ALL);
	}
	return selection_count == 1 ? first_seq_id : 0;
}

static void
_mui_dlge_editor_draw_post(
		mui_dlge_editor_t *ed,
		mui_drawable_t *dr)
{
	struct mui_window_t *win = &ed->win;
	struct cg_ctx_t * cg = mui_drawable_get_cg(dr);
	bool something_selected = false;
	int selection_count = 0;
	mui_control_t *first_selected = NULL;
	mui_control_t *c = mui_controls_first(&win->controls, MUI_CONTROLS_ALL);
	while (c) {
		if (c != ed->growbox) {
			mui_dlge_control_state_t *state = mui_dlge_editor_get_control_state(c);
			if (state && state->is_selected) {
				if (!something_selected) {
					mui_color_t sel_color = MUI_COLOR(0xff000080); // Translucent red
					cg_set_source_color(cg, &CG_COLOR(sel_color));
					cg_set_line_width(cg, 1.0);
					something_selected = true;
				}
				c2_rect_t f = mui_dlge_editor_get_logical_bounds(c);
				c2_rect_offset(&f, win->content.l, win->content.t);
				cg_rectangle(cg, f.l - 1.5, f.t - 1.5,
						c2_rect_width(&f) + 3, c2_rect_height(&f) + 3);
				selection_count++;
				if (!first_selected)
					first_selected = c;
			}
		}
		c = mui_controls_next(c, MUI_CONTROLS_ALL);
	}
	if (something_selected)
		cg_stroke(cg);
	if (g_show_outlines) {
		if (!s_geneva_font) {
			s_geneva_font = mui_font_find(win->ui, "geneva", 0);
			if (!s_geneva_font) {
				s_geneva_font = mui_font_from_mem(win->ui, "geneva", 16,
									mui_geneva_font, mui_geneva_font_len);
			}
		}
		if (s_geneva_font) {
			cg_set_line_width(cg, 0.5);
			double dashes[] = {2.0, 2.0};
			cg_set_dash(cg, dashes, 2, 0);
			cg_set_source_color(cg, &CG_COLOR(MUI_COLOR(0x808080ff)));
			c = mui_controls_first(&win->controls, MUI_CONTROLS_ALL);
			while (c) {
				if (c != ed->growbox) {
					c2_rect_t f = mui_dlge_editor_get_logical_bounds(c);
					c2_rect_offset(&f, win->content.l, win->content.t);
					cg_rectangle(cg, f.l+0.5, f.t+0.5,
							c2_rect_width(&f)-1, c2_rect_height(&f)-1);
					mui_dlge_control_state_t *s = mui_dlge_editor_get_control_state(c);
					if (!s) continue;
					const char *id = NULL;
					int fdt_offset = mui_document_get_offset_from_seq_id(
							ed->doc->content_blob.data, ed->dialog_name, s->seq_id);
					int len;
					if (fdt_offset >= 0)
						id = fdt_getprop(ed->doc->content_blob.data, fdt_offset, "id", &len);

					if (!len && id)
						len = strlen(id);
					if (len > 4)
						len = 4;
					if (id) {
						c2_rect_t tf = C2_RECT_WH(f.l+2, f.t-2, 60, 12);
						c2_rect_t shadow_tf = tf;
						c2_rect_offset(&shadow_tf, 1, 1);
						mui_font_textbox(s_geneva_font, dr, shadow_tf, id, len,
								MUI_COLOR(0xffffffff), 0);
						mui_font_textbox(s_geneva_font, dr, tf, id, len,
								MUI_COLOR(0x606060ff), 0);
					}
				}
				c = mui_controls_next(c, MUI_CONTROLS_ALL);
			}
			cg_stroke(cg);
			cg_set_dash(cg, NULL, 0, 0);
		}
	}

	if (g_show_tab_order) {
		if (!s_geneva_font) {
			s_geneva_font = mui_font_find(win->ui, "geneva", 0);
			if (!s_geneva_font) {
				s_geneva_font = mui_font_from_mem(win->ui, "geneva", 16,
									mui_geneva_font, mui_geneva_font_len);
			}
		}
		if (s_geneva_font) {
			int idx = 1;
			c = mui_controls_first(&win->controls, MUI_CONTROLS_ALL);
			while (c) {
				if (c != ed->growbox && c->cdef && c->cdef(c, MUI_CDEF_CAN_FOCUS, NULL)) {
					c2_rect_t f = mui_dlge_editor_get_logical_bounds(c);
					c2_rect_offset(&f, win->content.l, win->content.t);
					char num[8];
					snprintf(num, sizeof(num), "%d", idx++);
					// Draw a small background box
					stb_ttc_measure m = {};
					mui_font_text_measure(s_geneva_font, num, &m);
					c2_rect_t tr = C2_RECT_WH(f.r - (m.x1 - m.x0 + 4), f.t, m.x1 - m.x0 + 4, m.ascent - m.descent + 2);
					cg_set_source_color(cg, &CG_COLOR(MUI_COLOR(0xffff00ff)));
					cg_rectangle(cg, tr.l, tr.t, c2_rect_width(&tr), c2_rect_height(&tr));
					cg_fill(cg);
					cg_set_source_color(cg, &CG_COLOR(MUI_COLOR(0x000000ff)));
					cg_rectangle(cg, tr.l, tr.t, c2_rect_width(&tr), c2_rect_height(&tr));
					cg_stroke(cg);
					c2_rect_offset(&tr, 2, 1);
					mui_font_text_draw(s_geneva_font, dr, tr.tl, num, 0, MUI_COLOR(0x000000ff));
				}
				c = mui_controls_next(c, MUI_CONTROLS_ALL);
			}
		}
	}

	if (selection_count == 1) {
		c2_rect_t f = mui_dlge_editor_get_logical_bounds(first_selected);
		int h_size = 7;
		c2_pt_t pts[8] = {
			{{ f.l, f.t }}, {{ f.l + c2_rect_width(&f)/2, f.t }}, {{ f.r, f.t }},
			{{ f.l, f.t + c2_rect_height(&f)/2 }}, {{ f.r, f.t + c2_rect_height(&f)/2 }},
			{{ f.l, f.b }}, {{ f.l + c2_rect_width(&f)/2, f.b }}, {{ f.r, f.b }},
		};
		cg_set_source_color(cg, &CG_COLOR(MUI_COLOR(0x000000ff)));
		for (int i = 0; i < 8; i++) {
			c2_rect_t rh = C2_RECT_WH(
					pts[i].x - h_size/2, pts[i].y - h_size/2,
					h_size, h_size);
			ed->state.resize_handles[i] = rh;
			c2_rect_offset(&rh, win->content.l, win->content.t);
			cg_rectangle(cg, rh.l, rh.t,
					c2_rect_width(&rh), c2_rect_height(&rh));
		}
		cg_fill(cg);
	} else {
		memset(ed->state.resize_handles, 0, sizeof(ed->state.resize_handles));
	}

	// draw marquee selection for creation
	if (ed->creation.is_creating) {
		c2_rect_t r = ed->creation.drag_rect;
		c2_rect_offset(&r, win->content.l, win->content.t);
		mui_color_t sel_color = MUI_COLOR(0x404040ff);
		cg_set_source_color(cg, &CG_COLOR(sel_color));
		cg_set_line_width(cg, 1.0);
		double dashes[] = {2.0, 2.0};
		cg_set_dash(cg, dashes, 2, 0);
		cg_rectangle(cg, r.l + 0.5, r.t + 0.5, c2_rect_width(&r) - 1, c2_rect_height(&r) - 1);
		cg_stroke(cg);
		cg_set_dash(cg, NULL, 0, 0); // reset dash
	}

	// draw marquee selection
	if (ed->state.dragging_selection) {
		c2_rect_t r = ed->state.selection_rect;
		c2_rect_offset(&r, win->content.l, win->content.t);
		mui_color_t sel_color = MUI_COLOR(0x404040ff);
		cg_set_source_color(cg, &CG_COLOR(sel_color));
		cg_set_line_width(cg, 1.0);
		double dashes[] = {2.0, 2.0};
		cg_set_dash(cg, dashes, 2, 0);
		cg_rectangle(cg, r.l + 0.5, r.t + 0.5, c2_rect_width(&r) - 1, c2_rect_height(&r) - 1);
		cg_stroke(cg);
		cg_set_dash(cg, NULL, 0, 0); // reset dash
	}
}

static bool
mui_wdef_dlge_editor(
		struct mui_window_t * win,
		uint8_t 		what,
		void * 			param)
{
	mui_dlge_editor_t *ed = (mui_dlge_editor_t*)win;
	switch (what) {
		case MUI_WDEF_DRAW_POST: {
			_mui_dlge_editor_draw_post(ed, param);
		}	break;
		case MUI_WDEF_EVENT: {
			mui_event_t *ev = param;
			if (ev->type == MUI_EVENT_KEYDOWN) {
				_mui_dlge_editor_event_keydown(ed, ev);
				// Never let design-time controls (notably text edits)
				// swallow editor keystrokes.
				return true;
			}
			if (ev->type == MUI_EVENT_KEYUP)
				return true;
			if (ev->type == MUI_EVENT_BUTTONDOWN)
				mui_window_select(win);

			bool active_drag = ed->state.mouse_down ||
								ed->creation.is_creating;
			if (!active_drag &&
					!c2_rect_contains_pt(&win->content, &ev->mouse.where))
				break;
			// convert to window content coordinates
			c2_pt_t pt = ev->mouse.where;
			c2_pt_offset(&pt, -win->content.l, -win->content.t);

			bool handled = false;
			switch (ev->type) {
				case MUI_EVENT_BUTTONDOWN:
					handled = _mui_dlge_editor_event_buttondown(ed, ev, pt);
					break;
				case MUI_EVENT_DRAG:
					handled = _mui_dlge_editor_event_drag(ed, ev, pt);
					break;
				case MUI_EVENT_BUTTONUP:
					handled = _mui_dlge_editor_event_buttonup(ed, ev, pt);
					break;
				default: break;
			}
			if (handled)
				return true;
		}	break;
		case MUI_WDEF_DISPOSE: {
			c2_rect_array_free(&ed->selection_frames);
			mui_control_t *c = mui_controls_first(&win->controls, MUI_CONTROLS_ALL);
			while (c) {
				mui_dlge_control_state_t *state = mui_dlge_editor_get_control_state(c);
				if (state)
					free(state);
				c = mui_controls_next(c, MUI_CONTROLS_ALL);
			}
			if (ed->dialog_name) {
				free(ed->dialog_name);
				ed->dialog_name = NULL;
			}
		} break;
		default:
			break;
	}
	if (ed->main_wdef)
		return ed->main_wdef(win, what, param);
	return false;
}

static bool
_mui_dlge_editor_event_buttondown(
		mui_dlge_editor_t *ed,
		mui_event_t *ev,
		c2_pt_t pt)
{
	struct mui_window_t *win = &ed->win;
	mui_control_t *hit = mui_control_locate(win, ev->mouse.where);
	if (hit == ed->growbox) return false;

	// Reset drag-related states, but keep resize handles intact for hit-testing
	ed->state.mouse_down = true;
	ed->state.dragging_selection = ed->state.moving_selection = ed->state.resizing_selection = 0;
	ed->creation.is_creating = false;
	ed->state.drag_axis_lock = 0;
	ed->state.drag_start = pt;
	// Capture the mouse so subsequent drag/up events come to us, even if
	// the pointer leaves the window.
	mui_window_ref(&win->ui->event_capture, win, 0);

	mui_window_t *palette = mui_dlge_get_palette(ed->win.ui);
	uint32_t tool = palette ? mui_dlge_palette_get_selected_tool(palette) : MUI_TOOL_NONE;
	if (tool != MUI_TOOL_NONE) {
		ed->creation.is_creating = true;
		bool snap = g_grid_enabled && !(ev->modifiers & MUI_MODIFIER_CTRL);
		if (snap) {
			mui_dlge_snap_pt(&pt, snap);
			ed->state.drag_start = pt;
		}
		ed->creation.drag_rect = C2_RECT_WH(pt.x, pt.y, 0, 0);
		mui_window_inval(win, NULL);
		return true;
	}

	// Check for resize handle click first
	for (int i = 0; i < 8; i++) {
		if (c2_rect_contains_pt(&ed->state.resize_handles[i], &pt)) {
			ed->state.resizing_selection = true;
			ed->state.resize_handle_idx = i;
			break;
		}
	}
	if (ed->state.resizing_selection) {
		c2_rect_array_clear(&ed->selection_frames);
		mui_control_t *c = mui_controls_first(&win->controls, MUI_CONTROLS_ALL);
		while (c) {
			mui_dlge_control_state_t *s = mui_dlge_editor_get_control_state(c);
			if (s && s->is_selected) {
				c2_rect_array_add(&ed->selection_frames, mui_dlge_editor_get_logical_bounds(c));
				break;
			}
			c = mui_controls_next(c, MUI_CONTROLS_ALL);
		}
		return true;
	}

	if (hit) {
		mui_dlge_control_state_t *state = mui_dlge_editor_get_control_state(hit);
		if (ev->mouse.count == 2) {
			if (state) {
				mui_dlge_control_props_open(win->ui, win, state->seq_id);
				return true;
			}
		}
		// Click on a control
		if (!(ev->modifiers & MUI_MODIFIER_SHIFT)) {
			if (state && !state->is_selected) {
				// deselect all others
				mui_control_t *c = mui_controls_first(&win->controls, MUI_CONTROLS_ALL);
				while (c) {
					if (c != hit) {
						mui_dlge_control_state_t *s = mui_dlge_editor_get_control_state(c);
						if (s) {
							s->is_selected = false;
							mui_document_set_control_selected(ed->doc, ed->dialog_name, s->seq_id, false);
						}
					}
					c = mui_controls_next(c, MUI_CONTROLS_ALL);
				}
				state->is_selected = true;
				mui_document_set_control_selected(ed->doc, ed->dialog_name, state->seq_id, true);
			}
			// else: it's already selected, do nothing. A drag will start a move.
		} else { // shift is pressed
			if (state) {
				state->is_selected = !state->is_selected; // toggle
				mui_document_set_control_selected(ed->doc, ed->dialog_name, state->seq_id, state->is_selected);
			}
		}
	} else {
		// Click on empty space
		if (!(ev->modifiers & MUI_MODIFIER_SHIFT)) {
			// deselect all
			mui_control_t *c = mui_controls_first(&win->controls, MUI_CONTROLS_ALL);
			while (c) {
				mui_dlge_control_state_t *s = mui_dlge_editor_get_control_state(c);
				if (s) {
					s->is_selected = false;
					mui_document_set_control_selected(ed->doc, ed->dialog_name, s->seq_id, false);
				}
				c = mui_controls_next(c, MUI_CONTROLS_ALL);
			}
		}
		ed->state.dragging_selection = true;
		ed->state.selection_rect = C2_RECT_WH(pt.x, pt.y, 0, 0);
	}
	mui_window_inval(win, NULL);
	// We return true to capture the mouse for this window, which allows us
	// to receive drag and up events even if the mouse moves outside the window.
	return true;
}

static bool
_mui_dlge_editor_event_drag(
		mui_dlge_editor_t *ed,
		mui_event_t *ev,
		c2_pt_t pt)
{
	struct mui_window_t *win = &ed->win;
	if (ed->creation.is_creating) {
		c2_rect_t old_r = ed->creation.drag_rect;
		c2_pt_t current = pt;
		// optional snap here if needed
		bool snap = g_grid_enabled && !(ev->modifiers & MUI_MODIFIER_CTRL);
		if (snap)
			mui_dlge_snap_pt(&current, snap);
		ed->creation.drag_rect.l = PMIN(ed->state.drag_start.x, current.x);
		ed->creation.drag_rect.t = PMIN(ed->state.drag_start.y, current.y);
		ed->creation.drag_rect.r = PMAX(ed->state.drag_start.x, current.x);
		ed->creation.drag_rect.b = PMAX(ed->state.drag_start.y, current.y);
		c2_rect_t inv_r;
		inv_r.l = PMIN(old_r.l, ed->creation.drag_rect.l);
		inv_r.t = PMIN(old_r.t, ed->creation.drag_rect.t);
		inv_r.r = PMAX(old_r.r, ed->creation.drag_rect.r);
		inv_r.b = PMAX(old_r.b, ed->creation.drag_rect.b);
		inv_r.l -= 2; inv_r.t -= 2;
		inv_r.r += 2; inv_r.b += 2;
		mui_window_inval(win, &inv_r);
		return true;
	}
	if (!ed->state.moving_selection && !ed->state.resizing_selection &&
			!ed->state.dragging_selection) {
		// Never start an interaction from a stray drag: we must have seen
		// the corresponding mouse down first.
		if (!ed->state.mouse_down)
			return false;
		mui_control_t *hit = mui_control_locate(win, ev->mouse.where);
		mui_dlge_control_state_t *state = mui_dlge_editor_get_control_state(hit);
		if (hit && state && state->is_selected) {
			ed->state.moving_selection = true;
			c2_rect_array_clear(&ed->selection_frames);
			ed->state.selection_bbox = C2_RECT_ZERO;
			mui_control_t *c = mui_controls_first(&win->controls, MUI_CONTROLS_ALL);
			while (c) {
				mui_dlge_control_state_t *s = mui_dlge_editor_get_control_state(c);
				if (s && s->is_selected) {
					c2_rect_t logical = mui_dlge_editor_get_logical_bounds(c);
					c2_rect_array_add(&ed->selection_frames, logical);
					if (c2_rect_isempty(&ed->state.selection_bbox))
						ed->state.selection_bbox = logical;
					else
						c2_rect_union(&ed->state.selection_bbox, &logical);
				}
				c = mui_controls_next(c, MUI_CONTROLS_ALL);
			}
		}
	}
	bool snap = g_grid_enabled && !(ev->modifiers & MUI_MODIFIER_CTRL);
	c2_pt_t delta = C2_PT(pt.x - ed->state.drag_start.x, pt.y - ed->state.drag_start.y);

	if (ev->modifiers & MUI_MODIFIER_SHIFT) {
		if (!ed->state.drag_axis_lock) {
			if (abs(delta.x) > abs(delta.y))
				ed->state.drag_axis_lock = 'h';
			else
				ed->state.drag_axis_lock = 'v';
		}
		if (ed->state.drag_axis_lock == 'h')
			delta.y = 0;
		else
			delta.x = 0;
	} else {
		ed->state.drag_axis_lock = 0;
	}

	if (ed->state.resizing_selection) {
		mui_control_t *c = mui_controls_first(&win->controls, MUI_CONTROLS_ALL);
		while (c) {
			mui_dlge_control_state_t *s = mui_dlge_editor_get_control_state(c);
			if (s && s->is_selected) {
				c2_rect_t new_frame = ed->selection_frames.e[0];

				c2_pt_t tl = { .x = new_frame.l + delta.x, .y = new_frame.t + delta.y };
				c2_pt_t br = { .x = new_frame.r + delta.x, .y = new_frame.b + delta.y };

				if (snap) {
					mui_dlge_snap_pt(&tl, snap);
					mui_dlge_snap_pt(&br, snap);
				}

				switch (ed->state.resize_handle_idx) {
					case 0: new_frame.l = tl.x; new_frame.t = tl.y; break;
					case 1: new_frame.t = tl.y; break;
					case 2: new_frame.r = br.x; new_frame.t = tl.y; break;
					case 3: new_frame.l = tl.x; break;
					case 4: new_frame.r = br.x; break;
					case 5: new_frame.l = tl.x; new_frame.b = br.y; break;
					case 6: new_frame.b = br.y; break;
					case 7: new_frame.r = br.x; new_frame.b = br.y; break;
				}
				if (new_frame.r < new_frame.l) {
					c2_coord_t tmp = new_frame.l;
					new_frame.l = new_frame.r;
					new_frame.r = tmp;
				}
				if (new_frame.b < new_frame.t) {
					c2_coord_t tmp = new_frame.t;
					new_frame.t = new_frame.b;
					new_frame.b = tmp;
				}
				c2_rect_t visual = mui_dlge_editor_logical_to_visual_bounds(c, new_frame);
				mui_control_set_frame(c, &visual);
				break;
			}
			c = mui_controls_next(c, MUI_CONTROLS_ALL);
		}
		mui_window_inval(win, NULL);
		return true;
	} else if (ed->state.moving_selection) {
		c2_pt_t snapped_tl = { .x =
			ed->state.selection_bbox.l + delta.x,
			.y = ed->state.selection_bbox.t + delta.y };
		if (snap)
			mui_dlge_snap_pt(&snapped_tl, snap);
		c2_pt_t final_delta = { .x =
			snapped_tl.x - ed->state.selection_bbox.l,
			.y = snapped_tl.y - ed->state.selection_bbox.t };

		int i = 0;
		mui_control_t *c = mui_controls_first(&win->controls, MUI_CONTROLS_ALL);
		while (c) {
			mui_dlge_control_state_t *s = mui_dlge_editor_get_control_state(c);
			if (s && s->is_selected) {
				c2_rect_t new_frame = ed->selection_frames.e[i++];
				c2_rect_offset(&new_frame, final_delta.x, final_delta.y);
				c2_rect_t visual = mui_dlge_editor_logical_to_visual_bounds(c, new_frame);
				mui_control_set_frame(c, &visual);
			}
			c = mui_controls_next(c, MUI_CONTROLS_ALL);
		}
		mui_window_inval(win, NULL);
		return true;
	} else if (ed->state.dragging_selection) {
		c2_rect_t r;
		c2_pt_t current = pt;
		if (snap)
			mui_dlge_snap_pt(&current, snap);
		r.l = PMIN(ed->state.drag_start.x, current.x);
		r.t = PMIN(ed->state.drag_start.y, current.y);
		r.r = PMAX(ed->state.drag_start.x, current.x);
		r.b = PMAX(ed->state.drag_start.y, current.y);
		ed->state.selection_rect = r;
		mui_window_inval(win, NULL);
		return true;
	}
	return false;
}

static bool
_mui_dlge_editor_event_buttonup(
		mui_dlge_editor_t *ed,
		mui_event_t *ev,
		c2_pt_t pt)
{
	struct mui_window_t *win = &ed->win;
	ed->state.mouse_down = false;
	mui_window_deref(&win->ui->event_capture);
	if (ed->creation.is_creating) {
		ed->creation.is_creating = false;
		c2_rect_t r = ed->creation.drag_rect;
		if (c2_rect_width(&r) < 20)
			r.r = r.l + 20;
		if (c2_rect_height(&r) < 20)
			r.b = r.t + 20;

		mui_window_t *palette = mui_dlge_get_palette(ed->win.ui);
		uint32_t tool = palette ? mui_dlge_palette_get_selected_tool(palette) : MUI_TOOL_NONE;

		const char *compatible = NULL;
		uint8_t style = 0;
		switch(tool) {
			case MUI_TOOL_BUTTON:
				compatible = "mui,button";
				style = MUI_BUTTON_STYLE_NORMAL;
				break;
			case MUI_TOOL_CHECKBOX:
				compatible = "mui,button";
				style = MUI_BUTTON_STYLE_CHECKBOX;
				break;
			case MUI_TOOL_RADIO:
				compatible = "mui,button";
				style = MUI_BUTTON_STYLE_RADIO;
				break;
			case MUI_TOOL_STATIC_TEXT:
				compatible = "mui,label";
				break;
			case MUI_TOOL_GROUPBOX:
				compatible = "mui,groupbox";
				break;
			case MUI_TOOL_SEPARATOR:
				compatible = "mui,separator";
				break;
			case MUI_TOOL_TEXTEDIT:
				compatible = "mui,textedit";
				break;
			case MUI_TOOL_POPUP:
				compatible = "mui,popupmenu";
				break;
			case MUI_TOOL_SCROLLBAR:
				compatible = c2_rect_width(&r) > c2_rect_height(&r) ?
					"mui,scrollbar-h" : "mui,scrollbar-v";
				break;
			case MUI_TOOL_LISTBOX: compatible = "mui,listbox"; break;
		}
		if (compatible) {
			uint32_t new_seq_id = mui_document_do_create_control(ed->doc, ed->dialog_name, compatible, style, r);
			if (new_seq_id != 0) {
				// Deselect all
				mui_control_t *c = mui_controls_first(&win->controls, MUI_CONTROLS_ALL);
				while (c) {
					if (c != ed->growbox) {
						mui_dlge_control_state_t *s = mui_dlge_editor_get_control_state(c);
						if (s)
							mui_document_set_control_selected(ed->doc, ed->dialog_name, s->seq_id, false);
					}
					c = mui_controls_next(c, MUI_CONTROLS_ALL);
				}
				mui_document_set_control_selected(ed->doc, ed->dialog_name, new_seq_id, true);
				mui_dlge_editor_repopulate_controls(win);
			}
		}
		if (palette)
			mui_dlge_palette_set_selected_tool(palette, MUI_TOOL_NONE);
		mui_window_inval(win, NULL);
		return true;
	}
	if (ed->state.resizing_selection || ed->state.moving_selection) {
		int count = 0;
		mui_control_t *c = mui_controls_first(&win->controls, MUI_CONTROLS_ALL);
		while(c) {
			mui_dlge_control_state_t *s = mui_dlge_editor_get_control_state(c);
			if (s && s->is_selected) count++;
			c = mui_controls_next(c, MUI_CONTROLS_ALL);
		}
		if (count > 0) {
			mui_dlge_control_geom_t *geoms = calloc(count, sizeof(*geoms));
			int i = 0;
			c = mui_controls_first(&win->controls, MUI_CONTROLS_ALL);
			while (c) {
				mui_dlge_control_state_t *s = mui_dlge_editor_get_control_state(c);
				if (s && s->is_selected) {
					geoms[i].seq_id = s->seq_id;
					geoms[i].frame = mui_dlge_editor_get_logical_bounds(c);
					i++;
				}
				c = mui_controls_next(c, MUI_CONTROLS_ALL);
			}
			mui_document_do_update_controls_geometry(ed->doc, ed->dialog_name, geoms, count);
			free(geoms);
		}
		c2_rect_array_clear(&ed->selection_frames);
		ed->state.dragging_selection = ed->state.moving_selection = ed->state.resizing_selection = 0;
		ed->state.drag_axis_lock = 0;
		mui_window_inval(win, NULL);
		return true;
	}
	if (ed->state.dragging_selection) {
		ed->state.dragging_selection = false;
		c2_rect_t sel_r = ed->state.selection_rect;
		// finalize selection
		mui_control_t *c = mui_controls_first(&win->controls, MUI_CONTROLS_ALL);
		while (c) {
			if (c != ed->growbox) {
				c2_rect_t logical = mui_dlge_editor_get_logical_bounds(c);
				if (c2_rect_intersect_rect(&sel_r, &logical)) {
					mui_dlge_control_state_t *state = mui_dlge_editor_get_control_state(c);
					if (state && !state->is_selected) {
						state->is_selected = true;
						mui_document_set_control_selected(ed->doc, ed->dialog_name, state->seq_id, true);
					}
				}
			}
			c = mui_controls_next(c, MUI_CONTROLS_ALL);
		}
		mui_window_inval(win, NULL);
		return true;
	}
	return false;
}

static bool
_mui_dlge_editor_event_keydown(
		mui_dlge_editor_t *ed,
		mui_event_t *ev)
{
	struct mui_window_t *win = &ed->win;
	int dx = 0, dy = 0;
	switch (ev->key.key) {
		case MUI_KEY_LEFT:	dx = -1; break;
		case MUI_KEY_RIGHT:	dx = 1; break;
		case MUI_KEY_UP:	dy = -1; break;
		case MUI_KEY_DOWN:	dy = 1; break;
		default:
			break;
	}

	if (!dx && !dy) {
		if (ev->key.key == MUI_KEY_DELETE ||
				ev->key.key == MUI_KEY_BACKSPACE) {
			uint32_t *seq_ids = NULL;
			int count = 0, cap = 0;
			mui_control_t *c = mui_controls_first(&win->controls, MUI_CONTROLS_ALL);
			while (c) {
				if (c != ed->growbox) {
					mui_dlge_control_state_t *s =
							mui_dlge_editor_get_control_state(c);
					if (s && s->is_selected) {
						if (count == cap) {
							cap = cap ? cap * 2 : 8;
							seq_ids = realloc(seq_ids,
									sizeof(*seq_ids) * cap);
						}
						seq_ids[count++] = s->seq_id;
					}
				}
				c = mui_controls_next(c, MUI_CONTROLS_ALL);
			}
			if (count > 0) {
				mui_document_do_delete_controls(ed->doc,
						ed->dialog_name, seq_ids, count);
				mui_dlge_editor_repopulate_controls(win);
			}
			free(seq_ids);
		}
		return false;
	}

	// Grid-enabled nudges use the grid pitch; Ctrl allows 1px fine moves.
	// Shift+arrows resize from the bottom/right edges instead of moving.
	int step = (g_grid_enabled &&
				!(ev->modifiers & MUI_MODIFIER_CTRL)) ? 10 : 1;
	bool resize = (ev->modifiers & MUI_MODIFIER_SHIFT) != 0;

	int count = 0;
	mui_control_t *c = mui_controls_first(&win->controls, MUI_CONTROLS_ALL);
	while (c) {
		if (c != ed->growbox) {
			mui_dlge_control_state_t *s = mui_dlge_editor_get_control_state(c);
			if (s && s->is_selected)
				count++;
		}
		c = mui_controls_next(c, MUI_CONTROLS_ALL);
	}
	if (count == 0)
		return false;

	mui_dlge_control_geom_t *geoms = calloc(count, sizeof(*geoms));
	int i = 0;
	c = mui_controls_first(&win->controls, MUI_CONTROLS_ALL);
	while (c) {
		if (c != ed->growbox) {
			mui_dlge_control_state_t *s = mui_dlge_editor_get_control_state(c);
			if (s && s->is_selected) {
				c2_rect_t r = mui_dlge_editor_get_logical_bounds(c);
				if (resize) {
					if (dx != 0) r.r += step * dx;
					if (dy != 0) r.b += step * dy;
					if (r.r <= r.l) r.r = r.l + 1;
					if (r.b <= r.t) r.b = r.t + 1;
				} else {
					c2_rect_offset(&r, dx * step, dy * step);
				}
				geoms[i].seq_id = s->seq_id;
				geoms[i].frame = r;
				i++;
			}
		}
		c = mui_controls_next(c, MUI_CONTROLS_ALL);
	}
	mui_document_do_update_controls_geometry(ed->doc, ed->dialog_name,
			geoms, count);
	free(geoms);
	return true;
}
