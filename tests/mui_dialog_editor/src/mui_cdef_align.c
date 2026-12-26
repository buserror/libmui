/*
 * mui_cdef_align.c
 *
 * Copyright (C) 2024 Michel Pollet <buserror@gmail.com>
 *
 * SPDX-License-Identifier: MIT
 */
#include <stdio.h>
#include <stdlib.h>
#include "mui.h"
#include "cg.h"

bool
mui_cdef_default(
		struct mui_control_t * 	c,
		uint8_t 				what,
		void * 					param);

extern const mui_control_color_t mui_control_color[MUI_CONTROL_STATE_COUNT];

static void
_mui_align_draw(
		mui_window_t * 	win,
		mui_control_t * c,
		mui_drawable_t *dr )
{
	c2_rect_t f = c->frame;
	c2_rect_offset(&f, win->content.l, win->content.t);

	struct cg_ctx_t * cg = mui_drawable_get_cg(dr);

	// Draw frame
	mui_color_t frame_col = mui_control_color[c->state].frame;
	cg_set_source_color(cg, &CG_COLOR(frame_col));
	cg_set_line_width(cg, 1);
	cg_rectangle(cg, f.l + 0.5, f.t + 0.5, c2_rect_width(&f)-1, c2_rect_height(&f)-1);
	cg_stroke(cg);

	// Calculate 3x3 grid
	float w = c2_rect_width(&f);
	float h = c2_rect_height(&f);
	float cw = w / 3.0f;
	float ch = h / 3.0f;

	uint32_t val = c->value;
    
    int sel_col = 0;
    if (val & MUI_TEXT_ALIGN_CENTER) sel_col = 1;
    else if (val & MUI_TEXT_ALIGN_RIGHT) sel_col = 2;
    
    int sel_row = 0;
    if (val & MUI_TEXT_ALIGN_MIDDLE) sel_row = 1;
    else if (val & MUI_TEXT_ALIGN_BOTTOM) sel_row = 2;

    for (int row = 0; row < 3; row++) {
        for (int col = 0; col < 3; col++) {
            c2_rect_t cell = C2_RECT_WH(f.l + col * cw, f.t + row * ch, cw, ch);
            bool selected = (col == sel_col && row == sel_row);
            
            c2_pt_t center = C2_PT(cell.l + c2_rect_width(&cell) / 2, cell.t + c2_rect_height(&cell) / 2);

            if (selected) {
                cg_set_source_color(cg, &CG_COLOR(win->ui->color.highlight));
                cg_rectangle(cg, cell.l + 2, cell.t + 2, cw - 4, ch - 4);
                cg_fill(cg);
                cg_set_source_color(cg, &CG_COLOR(win->ui->color.clear)); // Contrast color
            } else {
                cg_set_source_color(cg, &CG_COLOR(frame_col));
            }

            // Center dot
            if (row == 1 && col == 1) {
                cg_circle(cg, center.x, center.y, 2.5);
                if (selected) cg_fill(cg); else cg_stroke(cg);
            } else {
                // Direction indicator
                int dx = col - 1;
                int dy = row - 1;
                
                float len = (cw < ch ? cw : ch) * 0.25f;
                float head_len = len * 0.6f;
                
                float ex = center.x + dx * len;
                float ey = center.y + dy * len;
                float bx = ex - dx * head_len;
                float by = ey - dy * head_len;
                
                // perpendicular vector
                float px = -dy;
                float py = dx;

                cg_move_to(cg, center.x - dx * len, center.y - dy * len);
                cg_line_to(cg, ex, ey);
                cg_stroke(cg);
                
                cg_move_to(cg, ex, ey);
                cg_line_to(cg, bx + px * head_len * 0.6f, by + py * head_len * 0.6f);
                cg_move_to(cg, ex, ey);
                cg_line_to(cg, bx - px * head_len * 0.6f, by - py * head_len * 0.6f);
                cg_stroke(cg);
            }
        }
    }
}

static bool
_mui_align_mouse(
		struct mui_control_t * 	c,
		mui_event_t * 			ev)
{
    if (ev->type == MUI_EVENT_BUTTONDOWN) {
        c2_rect_t f = c->frame;
        c2_rect_offset(&f, c->win->content.l, c->win->content.t);
        if (c2_rect_contains_pt(&f, &ev->mouse.where)) {
            float w = c2_rect_width(&f);
            float h = c2_rect_height(&f);
            int col = (ev->mouse.where.x - f.l) / (w / 3.0f);
            int row = (ev->mouse.where.y - f.t) / (h / 3.0f);
            if (col > 2) col = 2;
            if (row > 2) row = 2;
            
            uint32_t val = 0;
            if (col == 0) val |= MUI_TEXT_ALIGN_LEFT;
            else if (col == 1) val |= MUI_TEXT_ALIGN_CENTER;
            else if (col == 2) val |= MUI_TEXT_ALIGN_RIGHT;
            
            if (row == 0) val |= MUI_TEXT_ALIGN_TOP;
            else if (row == 1) val |= MUI_TEXT_ALIGN_MIDDLE;
            else if (row == 2) val |= MUI_TEXT_ALIGN_BOTTOM;
            
            if (c->value != val) {
                c->value = val;
                mui_control_inval(c);
                mui_control_action(c, MUI_CONTROL_ACTION_SELECT, NULL);
            }
            return true;
        }
    }
    return false;
}

bool
mui_cdef_align(
		struct mui_control_t * 	c,
		uint8_t 				what,
		void * 					param)
{
	switch (what) {
		case MUI_CDEF_GET_DESC: {
            mui_cdef_default(c, what, param); 
			mui_cdef_desc_t *desc = param;
			snprintf(desc->compatible, sizeof(desc->compatible), "mui,align");
			return true;
		}
		case MUI_CDEF_DRAW: {
			mui_drawable_t * dr = param;
            _mui_align_draw(c->win, c, dr);
            return true;
        }
        case MUI_CDEF_EVENT: {
            return _mui_align_mouse(c, param);
        }
    }
    return mui_cdef_default(c, what, param);
}
