/*
 * mui_cdef_boxes.c
 *
 * Copyright (C) 2023 Michel Pollet <buserror@gmail.com>
 *
 * SPDX-License-Identifier: MIT
 */

#include <stdio.h>
#include <stdlib.h>

#include "mui.h"
#include "mui_priv.h"
#include "cg.h"

enum {
	MUI_CONTROL_GROUP				= FCC('g','r','o','p'),
	MUI_CONTROL_SEPARATOR			= FCC('s','e','p','r'),
	MUI_CONTROL_TEXTBOX				= FCC('t','b','o','x'),
	MUI_CONTROL_GROUPBOX			= FCC('g','b','o','x'),
	MUI_CONTROL_GROWINGBOX			= FCC('g','r','b','x'),
};

typedef struct mui_textbox_control_t {
	mui_control_t 		control;
	uint32_t			flags;
} mui_textbox_control_t;

typedef struct mui_growingbox_control_t {
	mui_control_t 		control;
	mui_growingbox_desc_t desc;
	c2_pt_t				drag_start;
	c2_rect_t			win_frame_start;
} mui_growingbox_control_t;


extern const mui_control_color_t mui_control_color[MUI_CONTROL_STATE_COUNT];

static void
mui_growingbox_draw(
		mui_window_t * 	win,
		mui_control_t * c,
		mui_drawable_t *dr )
{
	c2_rect_t f = c->frame;
	c2_rect_offset(&f, win->content.l, win->content.t);

	struct cg_ctx_t * cg = mui_drawable_get_cg(dr);

	mui_color_t decoColor 	= MUI_COLOR(mui_control_color[c->state].frame.value);
	cg_set_source_color(cg, &CG_COLOR(decoColor));
	cg_set_line_width(cg, 1.0);

	int step = 4;
	for (int i = step; i < c2_rect_width(&f); i += step) {
		cg_move_to(cg, f.r - i, f.b);
		cg_line_to(cg, f.r, f.b - i);
	}
	cg_stroke(cg);
}

static void
mui_textbox_draw(
		mui_window_t * 	win,
		mui_control_t * c,
		mui_drawable_t *dr )
{
	c2_rect_t f = c->frame;
	c2_rect_offset(&f, win->content.l, win->content.t);

	mui_textbox_control_t *tb = (mui_textbox_control_t *)c;

	c2_rect_t text_frame = f;
	mui_drawable_clip_push(dr, &f);
	mui_font_textbox(mui_control_get_font(c), dr,
			text_frame, c->title, strlen(c->title),
			mui_control_color[c->state].text,
			tb->flags);
	if (tb->flags & MUI_CONTROL_TEXTBOX_FRAME) {
		struct cg_ctx_t * cg = mui_drawable_get_cg(dr);
		cg_set_line_width(cg, 1);
		cg_set_source_color(cg, &CG_COLOR(mui_control_color[c->state].frame));
		cg_rectangle(cg, f.l, f.t,
						c2_rect_width(&f), c2_rect_height(&f));
		cg_stroke(cg);
	}
	mui_drawable_clip_pop(dr);
}

static void
mui_groupbox_draw(
		mui_window_t * 	win,
		mui_control_t * c,
		mui_drawable_t *dr )
{
	c2_rect_t f = c->frame;
	c2_rect_offset(&f, win->content.l, win->content.t);

	mui_textbox_control_t *tb = (mui_textbox_control_t *)c;

	c2_rect_t text_frame = f;
	c2_rect_t box_frame = f;

	mui_font_t * main = mui_control_get_font(c);
	stb_ttc_measure m = {};
	mui_font_text_measure(main, c->title, &m);
	float text_width = m.x1 + m.x0;
	float margin = main->size * 0.3;

	uint32_t h_align = tb->flags & (MUI_TEXT_ALIGN_LEFT | MUI_TEXT_ALIGN_CENTER | MUI_TEXT_ALIGN_RIGHT);
	switch (h_align) {
		case MUI_TEXT_ALIGN_CENTER:
			text_frame.l = box_frame.l + (c2_rect_width(&box_frame) - text_width) / 2;
			break;
		case MUI_TEXT_ALIGN_RIGHT:
			text_frame.l = box_frame.r - text_width - margin;
			break;
		default: // MUI_TEXT_ALIGN_LEFT
			text_frame.l += margin;
			break;
	}
	text_frame.b = text_frame.t + main->size;
	text_frame.r = text_frame.l + text_width + 1;
	box_frame.t += m.ascent * 0.85;

	mui_color_t contentFill = MUI_COLOR(0xf0f0f0ff);
	mui_color_t decoColor 	= MUI_COLOR(0x666666ff);

	struct cg_ctx_t * cg = mui_drawable_get_cg(dr);
	cg_set_line_width(cg, 1);
	cg_set_source_color(cg, &CG_COLOR(decoColor));
	cg_rectangle(cg, box_frame.l, box_frame.t,
					c2_rect_width(&box_frame), c2_rect_height(&box_frame));
	cg_stroke(cg);
	// now erase text background
	cg_set_source_color(cg, &CG_COLOR(contentFill));
	cg_rectangle(cg, text_frame.l, text_frame.t,
					c2_rect_width(&text_frame), c2_rect_height(&text_frame));
	cg_fill(cg);

//	mui_drawable_clip_push(dr, &f);
	mui_font_textbox(main, dr,
			text_frame, c->title, strlen(c->title),
			mui_control_color[c->state].text,
			tb->flags);
//	mui_drawable_clip_pop(dr);
}

static void
mui_separator_draw(
		mui_window_t * 	win,
		mui_control_t * c,
		mui_drawable_t *dr )
{
	c2_rect_t f = c->frame;
	c2_rect_offset(&f, win->content.l, win->content.t);
	mui_textbox_control_t *tb = (mui_textbox_control_t *)c;
	uint32_t flags = tb->flags;

	if (!flags) {
		if (c2_rect_width(&f) > c2_rect_height(&f))
			flags = MUI_SEPARATOR_H_MIDDLE;
		else
			flags = MUI_SEPARATOR_V_CENTER;
	}

//	mui_drawable_clip_push(dr, &f);
	struct cg_ctx_t * cg = mui_drawable_get_cg(dr);
	cg_set_line_width(cg, 1);

	mui_color_t decoColor 	= MUI_COLOR(0x666666ff);
	cg_set_source_color(cg, &CG_COLOR(decoColor));

	if (flags & (MUI_SEPARATOR_H_TOP | MUI_SEPARATOR_H_MIDDLE | MUI_SEPARATOR_H_BOTTOM)) {
		double y = f.t + 0.5;
		if (flags & MUI_SEPARATOR_H_MIDDLE)
			y = f.t + c2_rect_height(&f) / 2.0;
		else if (flags & MUI_SEPARATOR_H_BOTTOM)
			y = f.b - 0.5;
		cg_move_to(cg, f.l, y);
		cg_line_to(cg, f.r, y);
	} else if (flags & (MUI_SEPARATOR_V_LEFT | MUI_SEPARATOR_V_CENTER | MUI_SEPARATOR_V_RIGHT)) {
		double x = f.l + 0.5;
		if (flags & MUI_SEPARATOR_V_CENTER)
			x = f.l + c2_rect_width(&f) / 2.0;
		else if (flags & MUI_SEPARATOR_V_RIGHT)
			x = f.r - 0.5;
		cg_move_to(cg, x, f.t);
		cg_line_to(cg, x, f.b);
	}
	cg_stroke(cg);
//	mui_drawable_clip_pop(dr);
}

static bool
mui_cdef_boxes(
		struct mui_control_t * 	c,
		uint8_t 				what,
		void * 					param)
{
//	mui_textbox_control_t *tb = (mui_textbox_control_t *)c;
	switch (what) {
		case MUI_CDEF_GET_DESC: {
			mui_cdef_default(c, what, param);
			mui_cdef_desc_t *desc = param;
			switch (c->type) {
				case MUI_CONTROL_SEPARATOR:
					strcpy(desc->compatible, "mui,separator");
					break;
				case MUI_CONTROL_GROUPBOX:
					strcpy(desc->compatible, "mui,groupbox");
					break;
				case MUI_CONTROL_TEXTBOX:
					strcpy(desc->compatible, "mui,label");
					break;
				case MUI_CONTROL_GROWINGBOX:
					strcpy(desc->compatible, "mui,growbox");
					break;
			}
			return true;
		}
		case MUI_CDEF_SERIALIZE: {
			mui_cdef_default(c, what, param);
			mui_cdef_serialize_t *s = param;
			if (c->type != MUI_CONTROL_GROWINGBOX) {
				mui_textbox_control_t *tb = (mui_textbox_control_t *)c;
				if (tb->flags) {
					fdt_setprop_u32(s->fdt, s->node_offset, "flags", tb->flags);
				}
			}
			return true;
		}
		case MUI_CDEF_DRAW: {
			mui_drawable_t * dr = param;
			switch (c->type) {
				case MUI_CONTROL_SEPARATOR:
					mui_separator_draw(c->win, c, dr);
					break;
				case MUI_CONTROL_GROUPBOX:
					mui_groupbox_draw(c->win, c, dr);
					break;
				case MUI_CONTROL_TEXTBOX:
					mui_textbox_draw(c->win, c, dr);
					break;
				case MUI_CONTROL_GROWINGBOX:
					mui_growingbox_draw(c->win, c, dr);
					break;
				default:
					break;
			}
		}	break;
		case MUI_CDEF_EVENT: {
			if (c->type == MUI_CONTROL_GROWINGBOX) {
				mui_growingbox_control_t *gb = (mui_growingbox_control_t*)c;
				mui_event_t *ev = param;
				switch (ev->type) {
					case MUI_EVENT_BUTTONDOWN: {
						gb->drag_start = ev->mouse.where;
						gb->win_frame_start = c->win->frame;
						return true; // event handled, capture mouse
					} break;
					case MUI_EVENT_DRAG: {
						c2_pt_t delta = C2_PT(
							ev->mouse.where.x - gb->drag_start.x,
							ev->mouse.where.y - gb->drag_start.y);
						c2_pt_t new_size = C2_PT(
							c2_rect_width(&gb->win_frame_start) + delta.x,
							c2_rect_height(&gb->win_frame_start) + delta.y);
						if (new_size.x < gb->desc.min_size.x)
							new_size.x = gb->desc.min_size.x;
						if (new_size.y < gb->desc.min_size.y)
							new_size.y = gb->desc.min_size.y;

						mui_font_t * main = mui_font_find(c->win->ui, "main", 0);
						int title_height = main->size;
						int border = 4;
						c2_pt_t current_content_size = {{
							c2_rect_width(&c->win->content),
							c2_rect_height(&c->win->content)
						}};
						c2_pt_t proposed_content_size = {{
							new_size.x - border * 2,
							new_size.y - border * 2 - (title_height - 2)
						}};
						if (c->actions.stqh_first) { // check if there are any actions
							mui_window_resize_info_t resize_info = {
								.current_size = current_content_size,
								.proposed_size = proposed_content_size,
							};
							mui_control_action(c, MUI_WINDOW_ACTION_RESIZE, &resize_info);
							proposed_content_size = resize_info.proposed_size;
							// and now I have to recalculate `new_size` from `proposed_content_size`...
							new_size.x = proposed_content_size.x + border * 2;
							new_size.y = proposed_content_size.y + border * 2 + (title_height - 2);
						}
						mui_window_resize(c->win, new_size);
						return true;
					} break;
					case MUI_EVENT_BUTTONUP:
						return true;
					default:
						break;
				}
			}
		}	break;
	}
	return false;
}

mui_control_t *
mui_textbox_new(
		mui_window_t * 	win,
		c2_rect_t 		frame,
		const char *	text,
		const char * 	font,
		uint32_t		flags )
{
	mui_control_t * c = mui_control_new(
				win, MUI_CONTROL_TEXTBOX, mui_cdef_boxes,
				frame,  text, 0, sizeof(mui_textbox_control_t));
	mui_textbox_control_t *tb = (mui_textbox_control_t *)c;
	mui_control_set_font(c, mui_font_find(win->ui, font ? font : "main", flags));
	tb->flags = flags;
	return c;
}

mui_control_t *
mui_separator_new(
		mui_window_t * 	win,
		c2_rect_t 		frame,
		uint32_t		flags )
{
	mui_control_t * c = mui_control_new(
				win, MUI_CONTROL_SEPARATOR, mui_cdef_boxes,
				frame,  NULL, 0, sizeof(mui_textbox_control_t));
	mui_textbox_control_t *tb = (mui_textbox_control_t *)c;
	tb->flags = flags;
	return c;
}

mui_control_t *
mui_groupbox_new(
		mui_window_t * 	win,
		c2_rect_t 		frame,
		const char *	title,
		uint32_t		flags )
{
	mui_control_t * c = mui_control_new(
				win, MUI_CONTROL_GROUPBOX, mui_cdef_boxes,
				frame,  title, 0, sizeof(mui_textbox_control_t));
	mui_textbox_control_t *tb = (mui_textbox_control_t *)c;
	tb->flags = flags;
	return c;
}

mui_control_t *
mui_growingbox_new(
		mui_window_t * 	win,
		c2_rect_t 		frame,
		const mui_growingbox_desc_t * desc)
{
	mui_control_t * c = mui_control_new(
				win, MUI_CONTROL_GROWINGBOX, mui_cdef_boxes,
				frame,  NULL, 0, sizeof(mui_growingbox_control_t));
	mui_growingbox_control_t *gb = (mui_growingbox_control_t *)c;
	if (desc)
		gb->desc = *desc;
	return c;
}
