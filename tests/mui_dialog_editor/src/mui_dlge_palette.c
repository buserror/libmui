/*
 * mui_dlge_palette.c
 *
 * Copyright (C) 2024 Michel Pollet <buserror@gmail.com>
 *
 * SPDX-License-Identifier: MIT
 */
#define _GNU_SOURCE // for asprintf
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mui.h"
#include "c2_geometry.h"
#include "cg.h"
#include "mui_dialog_editor_cmds.h"
#include "mui_dlge_palette.h"

#define PALETTE_CELL_MARGIN 2

typedef struct mii_dlge_t {
	mui_window_t			win;
	mui_wdef_p				main_wdef;
	mui_control_ref_t		selected_tool;
	uint32_t				selected_tool_uid;
} mii_dlge_t;

uint32_t
mui_dlge_palette_get_selected_tool(
		mui_window_t *win)
{
	if (!win || win->uid != FCC('d','l','g','p'))
		return 0;
	mii_dlge_t * d = (mii_dlge_t*)win;
	return d->selected_tool_uid;
}

void
mui_dlge_palette_set_selected_tool(
		mui_window_t *win,
		uint32_t tool_uid)
{
	if (!win || win->uid != FCC('d','l','g','p'))
		return;
	mii_dlge_t * d = (mii_dlge_t*)win;

	mui_control_deref(&d->selected_tool);
	d->selected_tool_uid = 0;
	if (tool_uid != MUI_TOOL_NONE) {
		mui_control_t *c = mui_control_get_by_id(win, tool_uid);
		if (c) {
			mui_control_ref(&d->selected_tool, c, 0);
			d->selected_tool_uid = tool_uid;
		}
	}
	mui_window_inval(win, NULL);
}

static bool
mui_wdef_dlge_palette(
		struct mui_window_t * win,
		uint8_t 		what,
		void * 			param)
{
	mii_dlge_t * d = (mii_dlge_t*)win;

	switch (what) {
		case MUI_WDEF_DISPOSE: {
			mui_control_deref(&d->selected_tool);
			d->selected_tool_uid = 0;
		} break;

		case MUI_WDEF_EVENT: {
			mui_event_t *ev = param;
			if (ev->type == MUI_EVENT_BUTTONDOWN) {
				if (!c2_rect_contains_pt(&win->content, &ev->mouse.where))
					break;
				c2_pt_t pt = ev->mouse.where;
				// no need to offset, already in window coords
//				c2_pt_offset(&pt, -win->content.l, -win->content.t);
				mui_control_t *hit = mui_control_locate(win, pt);
				if (hit) {
					mui_window_select(win);
					// if we clicked the same tool, deselect it
					if (d->selected_tool.control == hit) {
						mui_control_deref(&d->selected_tool);
						d->selected_tool_uid = 0;
					} else {
						// need to unref the previous one
						mui_control_deref(&d->selected_tool);
						mui_control_ref(&d->selected_tool, hit, 0);
						d->selected_tool_uid = mui_control_get_uid(hit);
					}
					mui_window_inval(win, NULL);
					return true;
				}
			}
		} break;

		case MUI_WDEF_DRAW_POST: {
			mui_drawable_t *dr = param;
			struct cg_ctx_t * cg = mui_drawable_get_cg(dr);

			mui_control_t * c = mui_controls_first(&win->controls, MUI_CONTROLS_ALL);
			for (; c; c = mui_controls_next(c, MUI_CONTROLS_ALL)) {
				c2_rect_t f = c->frame;
				c2_rect_inset(&f, -PALETTE_CELL_MARGIN, -PALETTE_CELL_MARGIN);	// draw frame around the 'cell'
				c2_rect_offset(&f, win->content.l, win->content.t);

				if (d->selected_tool.control == c) {
					mui_color_t frameColor = win->ui->color.highlight;
					mui_color_t fillColor = frameColor;
					fillColor.a = 0x80;
					cg_set_source_color(cg, &CG_COLOR(fillColor));
					cg_rectangle(cg, f.l, f.t,
									c2_rect_width(&f), c2_rect_height(&f));
					cg_fill(cg);

					cg_set_line_width(cg, 2);
					cg_set_source_color(cg, &CG_COLOR(frameColor));
					cg_rectangle(cg, f.l + 0.5, f.t + 0.5,
									c2_rect_width(&f)-1, c2_rect_height(&f)-1);
					cg_stroke(cg);
				} else {
					mui_color_t frameColor = MUI_COLOR(0x80808080);
					cg_set_line_width(cg, 1);
					cg_set_source_color(cg, &CG_COLOR(frameColor));
					cg_rectangle(cg, f.l + 0.5, f.t + 0.5,
									c2_rect_width(&f)-1, c2_rect_height(&f)-1);
					cg_stroke(cg);
				}
			}
			return true; // we drew something
		} break;
	}

	bool res = d->main_wdef(win, what, param);

	return res;
}

mui_window_t *
mui_dlge_get_palette(
		mui_t *mui)
{
	mui_window_t *w = mui_window_get_by_id(mui, FCC('d','l','g','p'));
	if (w) {
		return w;
	}
	c2_pt_t where = C2_PT(mui->screen_size.x - 180, 40 );
	c2_rect_t wpos = C2_RECT_WH(where.x, where.y, 170, 450);

	w = mui_window_create(mui, wpos, NULL, MUI_WINDOW_LAYER_NORMAL,
					"Toolbox", sizeof(mii_dlge_t));
	mui_window_set_id(w, FCC('d','l','g','p'));

	mii_dlge_t *d = (mii_dlge_t*)w;
	d->main_wdef = w->wdef;
	w->wdef = mui_wdef_dlge_palette;

	mui_control_t * c = NULL;
	c2_rect_t cf;

	float base_size = mui_font_find(mui, "main", 0)->size;
	float v_margin = 4;
	int c_width = 150;
	int h_margin = (c2_rect_width(&w->content) - c_width) / 2;

	cf = C2_RECT_WH(h_margin, v_margin, c_width, base_size * 1.1 + (PALETTE_CELL_MARGIN*2));
	c2_rect_t control_frame = cf;
	c2_rect_inset(&control_frame, PALETTE_CELL_MARGIN, PALETTE_CELL_MARGIN);
	c = mui_button_new(w, control_frame, MUI_BUTTON_STYLE_NORMAL, "Button", MUI_TOOL_BUTTON);

	cf = c2_rect_bottom_of(&cf, cf.b, v_margin);
	control_frame = cf;
	c2_rect_inset(&control_frame, PALETTE_CELL_MARGIN, PALETTE_CELL_MARGIN);
	c = mui_button_new(w, control_frame, MUI_BUTTON_STYLE_CHECKBOX, "Checkbox", MUI_TOOL_CHECKBOX);

	cf = c2_rect_bottom_of(&cf, cf.b, v_margin);
	control_frame = cf;
	c2_rect_inset(&control_frame, PALETTE_CELL_MARGIN, PALETTE_CELL_MARGIN);
	c = mui_button_new(w, control_frame, MUI_BUTTON_STYLE_RADIO, "Radio", MUI_TOOL_RADIO);

	cf = c2_rect_bottom_of(&cf, cf.b, v_margin);
	cf.b = cf.t + base_size * 1.0 + (PALETTE_CELL_MARGIN*2);
	control_frame = cf;
	c2_rect_inset(&control_frame, PALETTE_CELL_MARGIN, PALETTE_CELL_MARGIN);
	c = mui_textbox_new(w, control_frame, "Static Text", NULL, 0);
	c->uid = MUI_TOOL_STATIC_TEXT;

	c2_rect_t gf = c2_rect_bottom_of(&cf, cf.b, v_margin);
	gf.b = gf.t + base_size * 1.1 + (PALETTE_CELL_MARGIN*2);
	control_frame = gf;
	c2_rect_inset(&control_frame, PALETTE_CELL_MARGIN, PALETTE_CELL_MARGIN);
	c = mui_groupbox_new(w, control_frame, "Group Box", 0);
	c->uid = MUI_TOOL_GROUPBOX;
	cf = gf;

	cf = c2_rect_bottom_of(&cf, cf.b, v_margin);
	cf.b = cf.t + base_size * 0.8 + (PALETTE_CELL_MARGIN*2);
	control_frame = cf;
	c2_rect_inset(&control_frame, PALETTE_CELL_MARGIN, PALETTE_CELL_MARGIN);
	c = mui_separator_new(w, control_frame, 0);
	c->uid = MUI_TOOL_SEPARATOR;

	cf = c2_rect_bottom_of(&cf, cf.b, v_margin);
	cf.b = cf.t + base_size * 1.3 + (PALETTE_CELL_MARGIN*2);
	control_frame = cf;
	c2_rect_inset(&control_frame, PALETTE_CELL_MARGIN, PALETTE_CELL_MARGIN);
	c = mui_textedit_control_new(w, control_frame, MUI_CONTROL_TEXTBOX_FRAME);
	c->uid = MUI_TOOL_TEXTEDIT;
	mui_textedit_set_text(c, "Text Edit");

	cf = c2_rect_bottom_of(&cf, cf.b, v_margin);
	cf.b = cf.t + base_size * 1.2 + (PALETTE_CELL_MARGIN*2); // taller for popup
	control_frame = cf;
	c2_rect_inset(&control_frame, PALETTE_CELL_MARGIN, PALETTE_CELL_MARGIN);
	c = mui_popupmenu_new(w, control_frame, "Popup", MUI_TOOL_POPUP, MUI_TEXT_ALIGN_FULL);
	mui_menu_items_t *items = mui_popupmenu_get_items(c);
	mui_menu_items_add(items, (mui_menu_item_t){.title="One", .uid=1 });
	mui_menu_items_add(items, (mui_menu_item_t){.title="Two", .uid=2 });
	mui_menu_items_add(items, (mui_menu_item_t){.title=NULL });
	mui_popupmenu_prepare(c);

	cf = c2_rect_bottom_of(&cf, cf.b, v_margin);
	cf.b = cf.t + base_size + (PALETTE_CELL_MARGIN*2);
	control_frame = cf;
	c2_rect_inset(&control_frame, PALETTE_CELL_MARGIN, PALETTE_CELL_MARGIN);
	c = mui_scrollbar_new(w, control_frame, MUI_TOOL_SCROLLBAR, 0, 0);

	cf = c2_rect_bottom_of(&cf, cf.b, v_margin);
	cf.b = cf.t + base_size * 2 + (PALETTE_CELL_MARGIN*2);
	control_frame = cf;
	c2_rect_inset(&control_frame, PALETTE_CELL_MARGIN, PALETTE_CELL_MARGIN);
	c = mui_listbox_new(w, control_frame, MUI_TOOL_LISTBOX);
	mui_listbox_elems_t * elems = mui_listbox_get_elems(c);
	mui_listbox_elems_add(elems, (mui_listbox_elem_t){ .elem = (void*)"Listbox" });
//	mui_listbox_elems_add(elems, (mui_listbox_elem_t){ .elem = (void*)"Item 2" });
	mui_listbox_prepare(c);
	(void)c;

	return w;
}
