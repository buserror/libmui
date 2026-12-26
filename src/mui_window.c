/*
 * mui_window.c
 *
 * Copyright (C) 2023 Michel Pollet <buserror@gmail.com>
 *
 * SPDX-License-Identifier: MIT
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mui_priv.h"
#include "mui/mui_text.h"
#include "cg.h"

enum mui_window_part_e {
	MUI_WINDOW_PART_NONE = 0,
	MUI_WINDOW_PART_CONTENT,
	MUI_WINDOW_PART_TITLE,
	MUI_WINDOW_PART_CLOSEBOX,
	MUI_WINDOW_PART_FRAME,
	MUI_WINDOW_PART_COUNT,
};

enum {
	MUI_WINDOW_CONTROL_CLICKED = FCC('E', 'V', 'C', 'C'),
	MUI_WINDOW_CONTROL_CAPTURE = FCC('E', 'V', 'C', 'P'),
};

static void
mui_window_update_rects(
		mui_window_t *win,
		mui_font_t * main,
		c2_rect_t parts[MUI_WINDOW_PART_COUNT] )
{
	int title_height = main->size;
	memset(parts, 0, sizeof(parts[0]) * MUI_WINDOW_PART_COUNT);
	parts[MUI_WINDOW_PART_CONTENT] = win->frame;
	c2_rect_inset(&parts[MUI_WINDOW_PART_CONTENT], 4, 4);
	parts[MUI_WINDOW_PART_CONTENT].t += title_height - 2;

	// Title text is laid out in the space left over by the title bar
	// decorations. Keep the left/right limits here; any new decoration
	// (e.g. a future zoom box) only needs to reserve its side of the bar.
	int title_left = win->frame.l + 4;
	int title_right = win->frame.r - 4;
	int title_top = win->frame.t + 1;
	int title_bottom = title_top + title_height;

	stb_ttc_measure m = {};
	if (win->flags.closebox) {
		mui_font_text_measure(main, MUI_GLYPH_CLOSEBOX, &m);
		parts[MUI_WINDOW_PART_CLOSEBOX] = win->frame;
		parts[MUI_WINDOW_PART_CLOSEBOX].t = title_top;
		// TODO fix that fudge factor
		parts[MUI_WINDOW_PART_CLOSEBOX].b = title_top + title_height - 4;
		parts[MUI_WINDOW_PART_CLOSEBOX].r =
					parts[MUI_WINDOW_PART_CLOSEBOX].l + (m.x1 - m.x0);
		c2_rect_offset(&parts[MUI_WINDOW_PART_CLOSEBOX],
				title_height / 2.5, 0);
		// Reserve the closebox (including its 2px highlighted border)
		// plus a small gap so the title never draws over it.
		title_left = PMAX(title_left,
				parts[MUI_WINDOW_PART_CLOSEBOX].r + 2 + 4);
	}

	if (win->title) {
		parts[MUI_WINDOW_PART_TITLE] = win->frame;
		parts[MUI_WINDOW_PART_TITLE].t = title_top;
		parts[MUI_WINDOW_PART_TITLE].b = title_bottom;
		parts[MUI_WINDOW_PART_TITLE].l = title_left;
		parts[MUI_WINDOW_PART_TITLE].r =
					PMAX(title_left, title_right);
	}
	win->content = parts[MUI_WINDOW_PART_CONTENT];
}

static int
_mui_window_measure_title(
		mui_font_t *font,
		const char *text,
		mui_text_e flags)
{
	if (!text || !*text)
		return 0;
	mui_glyph_line_array_t lines = {};
	// Measure unwrapped by using a very wide (single line) box.
	mui_font_measure(font, C2_RECT_WH(0, 0, 1 << 20, font->size),
			text, 0, &lines, flags & MUI_TEXT_STYLE_MASK);
	int width = 0;
	if (lines.count && lines.e[0].count)
		width = (int)(lines.e[0].w + 0.5f);
	mui_font_measure_clear(&lines);
	return width;
}

static char *
_mui_window_title_middle_ellipsis(
		mui_font_t *font,
		const char *title,
		int max_width,
		mui_text_e flags)
{
	static const char ellipsis[] = "\xe2\x80\xa6"; // UTF-8 U+2026
	size_t len = strlen(title);
	size_t *offsets = malloc(sizeof(*offsets) * (len + 1));
	size_t count = 0;
	for (size_t i = 0; i < len; ) {
		offsets[count++] = i;
		unsigned char c = (unsigned char)title[i];
		size_t clen = c < 0x80 ? 1 :
					(c & 0xe0) == 0xc0 ? 2 :
					(c & 0xf0) == 0xe0 ? 3 :
					(c & 0xf8) == 0xf0 ? 4 : 1;
		if (i + clen > len)
			clen = len - i;
		i += clen;
	}
	offsets[count] = len;

	size_t ellipsis_len = strlen(ellipsis);
	char *buf = malloc(len + ellipsis_len + 1);
	// Remove characters from the middle until the result fits, keeping
	// roughly half the text on each side of the ellipsis.
	int keep = (int)count - 1;
	for (; keep >= 0; keep--) {
		int left = (keep + 1) / 2;
		int right = (int)count - (keep - left);
		size_t plen = offsets[left];
		size_t slen = len - offsets[right];
		memcpy(buf, title, plen);
		memcpy(buf + plen, ellipsis, ellipsis_len);
		memcpy(buf + plen + ellipsis_len, title + offsets[right], slen);
		buf[plen + ellipsis_len + slen] = '\0';
		if (_mui_window_measure_title(font, buf, flags) <= max_width)
			break;
	}
	free(offsets);
	// If even the ellipsis didn't fit, buf still contains it and the
	// caller will clip it to the title area.
	return buf;
}

void
mui_titled_window_draw(
		struct mui_t *ui,
		mui_window_t *win,
		mui_drawable_t *dr)
{
	mui_font_t * main = mui_font_find(ui, "main", 0);
	if (!main)
		return;
	c2_rect_t parts[MUI_WINDOW_PART_COUNT];
	mui_window_update_rects(win, main, parts);
	int title_height = main->size;

	struct cg_ctx_t * cg 	= mui_drawable_get_cg(dr);
	mui_color_t frameFill 	= MUI_COLOR(0xbbbbbbff);
	mui_color_t contentFill = MUI_COLOR(0xf0f0f0ff);
	mui_color_t frameColor 	= MUI_COLOR(0x000000ff);
	mui_color_t decoColor 	= MUI_COLOR(0x999999ff);
	mui_color_t titleColor 	= MUI_COLOR(0x000000aa);
	mui_color_t dimTitleColor 	= MUI_COLOR(0x00000055);

	cg_set_line_width(cg, 1);
	cg_rectangle(cg, win->frame.l + 0.5f, win->frame.t + 0.5f,
					c2_rect_width(&win->frame) - 1,
					c2_rect_height(&win->frame) - 1);
	cg_rectangle(cg, win->content.l + 0.5f, win->content.t + 0.5f,
					c2_rect_width(&win->content) - 1,
					c2_rect_height(&win->content) - 1);
	cg_set_source_color(cg, &CG_COLOR(frameFill));
	cg_fill_preserve(cg);
	cg_set_source_color(cg, &CG_COLOR(frameColor));
	cg_stroke(cg);

	bool isFront = mui_window_front(ui) == win;
	if (isFront) {
		const int lrMargin = 6;
		const int steps = 6;
		struct cg_matrix_t m = cg->state->matrix;
		cg_set_line_width(cg, 2);
		for (int i = 1; i < (title_height + 4) / steps; i++) {
			cg_move_to(cg, win->frame.l + lrMargin, win->frame.t + i * steps);
			cg_line_to(cg, win->frame.r - lrMargin, win->frame.t + i * steps);
		}
		cg_translate(cg, 0.5, 0.5);
		cg_set_source_color(cg, &CG_COLOR(contentFill));
		cg_stroke_preserve(cg);
		cg_set_matrix(cg, &m);
		cg_set_source_color(cg, &CG_COLOR(decoColor));
		cg_stroke(cg);
	}
	if (win->flags.closebox && isFront) {
		c2_rect_t close = parts[MUI_WINDOW_PART_CLOSEBOX];
		c2_rect_t out = close;
		c2_rect_inset(&out, -2, -0);
		cg_rectangle(cg, out.l, out.t,
				c2_rect_width(&out), c2_rect_height(&out));
		cg_set_source_color(cg, &CG_COLOR(frameFill));
		cg_fill(cg);

		if (win->flags.in_part == MUI_WINDOW_PART_CLOSEBOX) {
			mui_font_text_draw(main, dr,
					C2_PT(close.l, close.t-2),
					MUI_GLYPH_CLICKBOX, strlen(MUI_GLYPH_CLICKBOX),
					isFront ? titleColor : dimTitleColor);
		} else {
			mui_font_text_draw(main, dr,
					C2_PT(close.l, close.t-2),
					MUI_GLYPH_CLOSEBOX, strlen(MUI_GLYPH_CLOSEBOX),
					isFront ? titleColor : decoColor);
		}
	}
	if (win->title && *win->title) {
		c2_rect_t title_area = parts[MUI_WINDOW_PART_TITLE];
		int area_width = c2_rect_width(&title_area);
		if (area_width > 0 && c2_rect_height(&title_area) > 0) {
			const char *title_text = win->title;
			char *fitted = NULL;
			mui_text_e flags = MUI_TEXT_ALIGN_CENTER;
			int title_width = _mui_window_measure_title(main, title_text, flags);
			if (title_width > area_width) {
				// First try the synthetic narrow style.
				flags |= MUI_TEXT_STYLE_NARROW;
				title_width = _mui_window_measure_title(main, title_text, flags);
				if (title_width > area_width) {
					// Still too wide: keep the ends, ellipsis in the middle.
					fitted = _mui_window_title_middle_ellipsis(main,
							title_text, area_width, flags);
					title_text = fitted;
					title_width = _mui_window_measure_title(main,
							title_text, flags);
				}
			}
			// Always clip to the title area, so even a pathological case
			// (window narrower than the ellipsis) cannot paint over the
			// decorations or outside the frame.
			mui_drawable_clip_push(dr, &title_area);
			cg = mui_drawable_get_cg(dr);
			int pill_width = PMIN(title_width, area_width);
			if (isFront && pill_width > 0) {
				c2_rect_t titleBack = C2_RECT_WH(
						title_area.l + (area_width - pill_width) / 2,
						title_area.t,
						pill_width,
						c2_rect_height(&title_area));
				c2_rect_inset(&titleBack, -8, 0);
				cg_round_rectangle(cg, titleBack.l, titleBack.t,
						c2_rect_width(&titleBack), c2_rect_height(&titleBack), 12, 12);
				cg_set_source_color(cg, &CG_COLOR(frameFill));
				cg_fill(cg);
			}
			mui_font_textbox(main, dr, title_area,
					title_text, strlen(title_text),
					isFront ? titleColor : dimTitleColor, flags);
			mui_drawable_clip_pop(dr);
			// Force the cg clip state to be refreshed back to the
			// window frame before drawing the content fill below.
			cg = mui_drawable_get_cg(dr);
			free(fitted);
		}
	}
	cg_set_source_color(cg, &CG_COLOR(contentFill));
	cg_rectangle(cg, win->content.l + 0.5f, win->content.t + 0.5f,
					c2_rect_width(&win->content) - 1, c2_rect_height(&win->content) - 1);
	cg_fill(cg);
}

static bool
mui_wdef_titlewindow(
		struct mui_window_t * win,
		uint8_t 		what,
		void * 			param)
{
	switch (what) {
		case MUI_WDEF_DRAW:
			mui_titled_window_draw(win->ui, win, param);
			break;
		case MUI_WDEF_SELECT:
//			mui_window_inval(win, NULL);
			if (win->control_focus.control) {
				int activate = 1;
				if (win->control_focus.control->cdef)
					win->control_focus.control->cdef(
								win->control_focus.control,
								MUI_CDEF_FOCUS, &activate);
			}
			break;
		case MUI_WDEF_DESELECT:
			if (win->control_focus.control) {
				int activate = 0;
				if (win->control_focus.control->cdef)
					win->control_focus.control->cdef(
								win->control_focus.control,
								MUI_CDEF_FOCUS, &activate);
			}
			break;
		case MUI_WDEF_DISPOSE:
			break;
	}
	return false;
}

mui_window_t *
mui_window_create(
		struct mui_t *ui,
		c2_rect_t frame,
		mui_wdef_p wdef,
		uint32_t layer_flags,
		const char *title,
		uint32_t instance_size)
{
	mui_window_t * w = calloc(1,
						instance_size >= sizeof(*w) ?
								instance_size : sizeof(*w));
	w->ui = ui;
	w->frame = frame;
	w->title = title ? strdup(title) : NULL;
	w->wdef = wdef ? wdef : mui_wdef_titlewindow;
	w->flags.layer = layer_flags;
	if (layer_flags & MUI_WINDOW_FLAGS_CLOSEBOX)
		w->flags.closebox = true;
	if (layer_flags & MUI_WINDOW_FLAGS_HIDDEN)
		w->flags.hidden = true;
	mui_refqueue_init(&w->refs);
	mui_controls_init(&w->controls);
	mui_control_group_init(&w->main_group, &w->controls);
	STAILQ_INIT(&w->actions);
	pixman_region32_init(&w->inval);
	TAILQ_INSERT_HEAD(&ui->windows, w, self);
	mui_window_select(w); // place it in it's own layer
	mui_font_t * main = mui_font_find(ui, "main", 0);
	// this is just to update content rects...
	c2_rect_t parts[MUI_WINDOW_PART_COUNT];
	mui_window_update_rects(w, main, parts);
	mui_window_inval(w, NULL); // just to mark the UI dirty

	return w;
}

void
_mui_window_free(
		mui_window_t *win)
{
	if (!win)
		return;
	pixman_region32_fini(&win->inval);
	mui_control_t * c;
	while ((c = mui_controls_first(&win->controls, MUI_CONTROLS_ALL))) {
		mui_control_dispose(c);
	}
	if (win->title)
		free(win->title);
	free(win);
}

void
mui_window_dispose_actions(
		mui_window_t * 	win)
{
	if (!win)
		return;
	mui_action_t *a;
	while ((a = STAILQ_FIRST(&win->actions)) != NULL) {
		STAILQ_REMOVE_HEAD(&win->actions, self);
		free(a);
	}
}

void
mui_window_dispose(
		mui_window_t *win)
{
	if (!win)
		return;
	if (!win->flags.disposed) {
		win->flags.disposed = true;
		bool was_front = mui_window_isfront(win);
		mui_window_action(win, MUI_WINDOW_ACTION_CLOSE, NULL);
		mui_window_inval(win, NULL); // just to mark the UI dirty
		if (win->wdef)
			win->wdef(win, MUI_WDEF_DISPOSE, NULL);
		win->flags.hidden = true;
		struct mui_t *ui = win->ui;
		TAILQ_REMOVE(&ui->windows, win, self);
		mui_window_dispose_actions(win);
		if (was_front) {
			mui_window_t * front = mui_window_front(ui);
			if (front) {
				mui_window_inval(front, NULL);
				if (front->wdef)
					front->wdef(front, MUI_WDEF_SELECT, NULL);
			}
		}
	}
	if (mui_refqueue_dispose(&win->refs) != 0) {
		// we have some references, we'll have to wait
	//	printf("%s Warning: window %s still has references\n",
	//			__func__, win->title);
		return;
	}
	_mui_window_free(win);
}

void
mui_window_resize(
		mui_window_t *	win,
		c2_pt_t 		size)
{
	if (!win)
		return;
	c2_rect_t frame = win->frame;
	frame.r = frame.l + size.x;
	frame.b = frame.t + size.y;
	mui_window_set_frame(win, frame);
}

void
mui_window_draw(
		mui_window_t *win,
		mui_drawable_t *dr)
{
	if (!win)
		return;
	if (win->flags.hidden)
		return;
	mui_drawable_clip_push(dr, &win->frame);
	if (win->wdef)
		win->wdef(win, MUI_WDEF_DRAW, dr);
	// Controls live in the window content: clip them so dragging or moving
	// them cannot paint over the title bar/frame decorations.
	mui_drawable_clip_push(dr, &win->content);
	struct cg_ctx_t * cg 	= mui_drawable_get_cg(dr);
	cg_save(cg);
//	cg_translate(cg, win->content.l, win->content.t);
	mui_control_t * c = mui_controls_first(&win->controls, MUI_CONTROLS_VISIBLE),
			*safe = NULL;
	for (; c; c = safe) {
		safe = mui_controls_next(c, MUI_CONTROLS_VISIBLE);
		mui_control_draw(win, c, dr);
	}
	cg_restore(cg);
	if (win->main_group.flags.debug_frame) {
		c = mui_controls_first(&win->controls, MUI_CONTROLS_VISIBLE);
		cg_save(cg);
		mui_color_t color = MUI_COLOR(0x0000ffaa);
		cg_set_source_color(cg, &CG_COLOR(color));
		cg_set_line_width(cg, 1);
		safe = NULL;
		for (; c; c = safe) {
			c2_rect_t f = c->frame;
			c2_rect_offset(&f, win->content.l, win->content.t);
			safe = mui_controls_next(c, MUI_CONTROLS_VISIBLE);
			cg_rectangle(cg, f.l, f.t,
							c2_rect_width(&f),
							c2_rect_height(&f));
			cg_stroke(cg);
		}
		cg_restore(cg);
	}
	if (win->wdef)
		win->wdef(win, MUI_WDEF_DRAW_POST, dr);

	mui_drawable_clip_pop(dr); // win->content
	mui_drawable_clip_pop(dr); // win->frame
}

/*
 * Keys are passed first to the control that is in focus (if any), then
 * to all the others in sequence until someone handles it (or not).
 */
bool
mui_window_handle_keyboard(
		mui_window_t *win,
		mui_event_t *event)
{
	if (win->flags.hidden)
		return false;
	if (!mui_window_isfront(win))
		return false;
	if (win->wdef && win->wdef(win, MUI_WDEF_EVENT, event)) {
//		printf("%s  %s handled it\n", __func__, win->title);
		return true;
	}
//	printf("%s %s checking controls\n", __func__, win->title);
	/*
	 * Start with the control in focus, if there's any
	 */
	mui_control_t * first = win->control_focus.control ?
								win->control_focus.control :
								mui_controls_first(&win->controls,
											MUI_CONTROLS_VISIBLE);
	mui_control_t * c = first;
	while (c) {
		if (mui_control_event(c, event)) {
		//	printf("%s control %s handled it\n", __func__, c->title);
			return true;
		}
		c = mui_controls_next(c, MUI_CONTROLS_VISIBLE);
		if (!c)
			c = mui_controls_first(&win->controls, MUI_CONTROLS_VISIBLE);
		if (c == first)
			break;
	}
	return false;
}

bool
mui_window_handle_mouse(
		mui_window_t *win,
		mui_event_t *event)
{
	if (win->flags.hidden)
		return false;
	if (win->wdef && win->wdef(win, MUI_WDEF_EVENT, event))
		return true;
	switch (event->type) {
		case MUI_EVENT_WHEEL: {
			if (!c2_rect_contains_pt(&win->frame, &event->wheel.where))
				return false;
			mui_control_t * c = mui_control_locate(win, event->wheel.where);
			if (!c)
				return false;
			if (c->cdef && c->cdef(c, MUI_CDEF_EVENT, event)) {
				return true;
			}
		}	break;
		case MUI_EVENT_BUTTONDOWN: {
			if (!c2_rect_contains_pt(&win->frame, &event->mouse.where))
				return false;
			mui_control_t * c = mui_control_locate(win, event->mouse.where);
			/* if modifiers like control is down, don't select */
			if (!(event->modifiers & MUI_MODIFIER_CTRL))
				mui_window_select(win);
			if (mui_window_front(win->ui) != win)
				c = NULL;
			if (!c && !c2_rect_contains_pt(&win->content, &event->mouse.where)) {
				/* find where we clicked in the window */
				mui_window_ref(&win->ui->event_capture, win,
					MUI_WINDOW_CONTROL_CAPTURE);
				win->click_loc = event->mouse.where;
				c2_pt_offset(&win->click_loc, -win->frame.l, -win->frame.t);
				win->flags.hit_part = MUI_WINDOW_PART_FRAME;
				if (event->mouse.where.y < win->content.t) {
					win->flags.hit_part = MUI_WINDOW_PART_TITLE;
					// get the parts list now, apparently we need it
					mui_font_t * main = mui_font_find(win->ui, "main", 0);
					c2_rect_t parts[MUI_WINDOW_PART_COUNT];
					mui_window_update_rects(win, main, parts);
					if (c2_rect_contains_pt(&parts[MUI_WINDOW_PART_CLOSEBOX],
							&event->mouse.where)) {
						win->flags.hit_part = win->flags.in_part =
									MUI_WINDOW_PART_CLOSEBOX;
						// redraw the titlebar
						mui_window_inval(win, NULL);
					}
				}
			} else
				win->flags.hit_part = win->flags.in_part =
							MUI_WINDOW_PART_CONTENT;
			if (c) {
				if (c->cdef && c->cdef(c, MUI_CDEF_EVENT, event)) {
	//			c->state = MUI_CONTROL_STATE_CLICKED;
					mui_control_ref(&win->control_clicked, c,
							MUI_WINDOW_CONTROL_CLICKED);
				}
			}
			return true;
		}	break;
		case MUI_EVENT_DRAG:
			if (win->flags.hit_part) {
				c2_rect_t frame = win->frame;
				c2_rect_offset(&frame,
						-win->frame.l + event->mouse.where.x - win->click_loc.x,
						-win->frame.t + event->mouse.where.y - win->click_loc.y);
				if (win->flags.hit_part == MUI_WINDOW_PART_FRAME ||
						win->flags.hit_part == MUI_WINDOW_PART_TITLE) {
					// todo, get that visible rectangle from somewhere else
					c2_rect_t screen = { .br = win->ui->screen_size };
					screen.t += 35;
					c2_rect_t title_bar = frame;
					title_bar.b = title_bar.t + 35; // TODO fix that
					if (c2_rect_intersect_rect(&title_bar, &screen)) {
						c2_rect_t o;
						c2_rect_clip_rect(&title_bar, &screen, &o);
						if (c2_rect_width(&o) > 10 && c2_rect_height(&o) > 10)
							mui_window_set_frame(win, frame);
					}
					return true;
				} else if (win->flags.hit_part == MUI_WINDOW_PART_CLOSEBOX) {
					mui_font_t * main = mui_font_find(win->ui, "main", 0);
					c2_rect_t parts[MUI_WINDOW_PART_COUNT];
					mui_window_update_rects(win, main, parts);
					uint8_t inside = c2_rect_contains_pt(
										&parts[MUI_WINDOW_PART_CLOSEBOX],
										&event->mouse.where) ?
							MUI_WINDOW_PART_CLOSEBOX : MUI_WINDOW_PART_NONE;
					if (inside != win->flags.in_part) {
						win->flags.in_part = inside;
						mui_window_inval(win, NULL);
					}
					return true;
				}
			//	mui_window_inval(win, NULL);
			}
			if (win->control_clicked.control) {
				mui_control_t * c = win->control_clicked.control;
				if (c->cdef && c->cdef(c, MUI_CDEF_EVENT, event)) {
					return true;
				} else
					mui_control_deref(&win->control_clicked);
			}
			return win->flags.hit_part != MUI_WINDOW_PART_NONE;
			break;
		case MUI_EVENT_BUTTONUP: {
			int part = win->flags.hit_part;
			win->flags.hit_part = MUI_WINDOW_PART_NONE;
			mui_window_deref(&win->ui->event_capture);
			if (win->control_clicked.control) {
				mui_control_t * c = win->control_clicked.control;
				mui_control_deref(&win->control_clicked);
				if (c->cdef && c->cdef(c, MUI_CDEF_EVENT, event))
					part = MUI_WINDOW_PART_CONTENT;//return true;
			}
			if (win->flags.in_part == MUI_WINDOW_PART_CLOSEBOX) {
				mui_window_inval(win, NULL);
				bool close = true;
				mui_window_action(win, MUI_WINDOW_ACTION_CLOSEBOX, &close);
				if (close)
					mui_window_dispose(win);
			}
			win->flags.in_part = MUI_WINDOW_PART_NONE;
			return part != MUI_WINDOW_PART_NONE;
		}	break;
		case MUI_EVENT_MOUSEENTER:
		case MUI_EVENT_MOUSELEAVE:
			break;
		default:
			break;
	}
//	printf("MOUSE %s button %d\n", __func__, event->mouse.button);
//	printf("MOUSE %s %s\n", __func__, c->title);
	return false;
}

void
mui_window_inval(
		mui_window_t *win,
		c2_rect_t * r)
{
	if (!win || win->flags.hidden)
		return;
	c2_rect_t frame = win->frame;
	c2_rect_t forward = {};

	if (!r) {
	//	printf("%s %s inval %s (whole)\n", __func__, win->title, c2_rect_as_str(&frame));
		pixman_region32_reset(&win->inval, (pixman_box32_t*)&frame);
		forward = frame;

		mui_window_t * w, *save;
		TAILQ_FOREACH_SAFE(w, &win->ui->windows, self, save) {
			if (w == win || !c2_rect_intersect_rect(&w->frame, &forward))
				continue;
			pixman_region32_union_rect(&w->inval, &w->inval,
				forward.l, forward.t,
				c2_rect_width(&forward), c2_rect_height(&forward));
		}
	} else {
		c2_rect_t local = *r;
		c2_rect_offset(&local, win->content.l, win->content.t);
		forward = local;

		pixman_region32_union_rect(&win->inval, &win->inval,
			forward.l, forward.t,
			c2_rect_width(&forward), c2_rect_height(&forward));
	}
	if (c2_rect_isempty(&forward))
		return;
	pixman_region32_union_rect(&win->ui->inval, &win->ui->inval,
			forward.l, forward.t,
			c2_rect_width(&forward), c2_rect_height(&forward));
}

mui_window_t *
mui_window_front(
		struct mui_t *ui)
{
	if (!ui)
		return NULL;
	mui_window_t * w, *save;
	TAILQ_FOREACH_REVERSE_SAFE(w, &ui->windows, windows, self, save) {
		if (w->flags.hidden)
			continue;
		if (w->flags.layer < MUI_WINDOW_MENUBAR_LAYER)
			return w;
	}
	return NULL;
}

bool
mui_window_isfront(
		mui_window_t *win)
{
	if (!win || win->flags.hidden)
		return false;
	mui_window_t * next = TAILQ_NEXT(win, self);
	while (next && next->flags.hidden)
		next = TAILQ_NEXT(next, self);
	if (!next)
		return true;
	if (next->flags.layer > win->flags.layer)
		return true;
	return false;
}

bool
mui_window_select(
		mui_window_t *win)
{
	bool res = false;
	if (!win || win->flags.hidden)
		return false;
	mui_window_t *last = NULL;
	if (mui_window_isfront(win))
		goto done;
	res = true;
	mui_window_inval(win, NULL);
	TAILQ_REMOVE(&win->ui->windows, win, self);
	mui_window_t *w, *save;
	TAILQ_FOREACH_SAFE(w, &win->ui->windows, self, save) {
		if (w->flags.layer > win->flags.layer) {
			TAILQ_INSERT_BEFORE(w, win, self);
			goto done;
		}
		last = w;
	}
	TAILQ_INSERT_TAIL(&win->ui->windows, win, self);
	if (win->wdef)
		win->wdef(win, MUI_WDEF_SELECT, NULL);
done:
	if (last) {// we are deselecting this one, so redraw it
		mui_window_inval(last, NULL);
		if (last->wdef)
			win->wdef(last, MUI_WDEF_DESELECT, NULL);
	}
#if 0
	printf("%s %s res:%d stack is now:\n", __func__, win->title, res);
	TAILQ_FOREACH(w, &win->ui->windows, self) {
		printf("  L:%2d T:%s\n", w->flags.layer, w->title);
	}
#endif
	return res;
}

void
mui_window_lock(
		mui_window_t *win)
{
	if (!win)
		return;
	if (!win->lock.window) {
		mui_window_ref(&win->lock, win, FCC('l', 'o', 'c', 'k'));
		win->lock.ref.count = 10; // prevent it from being deleted
	} else {
		win->lock.ref.count += 10;
	}
//	printf("%s: window %s locked %2d\n",
//			__func__, win->title, win->lock.ref.count);
}

mui_window_t*
mui_window_unlock(
		mui_window_t *win)
{
	if (!win)
		return NULL;
	if (win->lock.window) {
		if (win->lock.ref.trace)
			printf("%s: window %s was locked\n",
				__func__, win->title);
		if (win->lock.ref.count > 10) {
			win->lock.ref.count -= 10;
		} else {	// window was disposed of
			int delete = win->lock.ref.count < 10;
			// we are the last one, remove the lock
			if (win->lock.ref.trace)
				printf("%s: window %s unlocked delete %d\n",
					__func__, win->title, delete);
			mui_window_deref(&win->lock);
			if (delete) {
				mui_window_dispose(win);
				win = NULL;
			}
		}
	} else {
	//	if (win->lock.ref.trace)
			printf("%s: window %s was not locked\n", __func__, win->title);
	}
	return win;
}

void
mui_window_action(
		mui_window_t * 	win,
		uint32_t 		what,
		void * 			param )
{
	if (!win)
		return;
	mui_window_lock(win);
	mui_action_t *a, *safe;
	STAILQ_FOREACH_SAFE(a, &win->actions, self, safe) {
		if (!a->window_cb)
			continue;
		a->window_cb(win, a->cb_param, what, param);
	}
	mui_window_unlock(win);
}

void
mui_window_set_action(
		mui_window_t * 	win,
		mui_window_action_p 	cb,
		void * 			param )
{
	if (!win || !cb)
		return;

	mui_action_t *a;
	STAILQ_FOREACH(a, &win->actions, self) {
		if (a->window_cb == cb && a->cb_param == param)
			return;
	}
	a = calloc(1, sizeof(*a));
	a->window_cb = cb;
	a->cb_param = param;
	STAILQ_INSERT_TAIL(&win->actions, a, self);
}

mui_window_t *
mui_window_get_by_id(
		struct mui_t *ui,
		uint32_t uid )
{
	mui_window_t *w;
	TAILQ_FOREACH(w, &ui->windows, self) {
		if (w->uid == uid)
			return w;
	}
	return NULL;
}

void
mui_window_show(
		mui_window_t *	win)
{
	if (!win || !win->flags.hidden)
		return;
	if (win->wdef) {
		bool visible = true;
		win->wdef(win, MUI_WDEF_SET_VISIBLE, &visible);
	}
	win->flags.hidden = false;
	mui_window_select(win);
	mui_window_inval(win, NULL);
}

void
mui_window_hide(
		mui_window_t *	win)
{
	if (!win || win->flags.hidden)
		return;
	if (win->wdef) {
		bool visible = false;
		win->wdef(win, MUI_WDEF_SET_VISIBLE, &visible);
	}
	bool was_front = mui_window_isfront(win);
	// invalidate before hiding
	mui_window_inval(win, NULL); // inval old area
	win->flags.hidden = true;

	if (was_front) {
		mui_window_t * front = mui_window_front(win->ui);
		if (front) {
			mui_window_inval(front, NULL);
			if (front->wdef)
				front->wdef(front, MUI_WDEF_SELECT, NULL);
		}
	}
}

void
mui_window_set_visible(
		mui_window_t *	win,
		bool			visible)
{
	if (!win)
		return;
	if (visible)
		mui_window_show(win);
	else
		mui_window_hide(win);
}

void
mui_window_set_id(
		mui_window_t *win,
		uint32_t uid)
{
	if (!win)
		return;
	win->uid = uid;
}

void
mui_window_set_title(
		mui_window_t *	win,
		const char *	title)
{
	if (!win)
		return;
	if (win->title)
		free(win->title);
	win->title = title ? strdup(title) : NULL;
	mui_window_inval(win, NULL);
}

void
mui_window_set_frame(
		mui_window_t *	win,
		c2_rect_t 		frame)
{
	if (!win)
		return;

	// Ensure title bar is somewhat on screen for dragging (except for the menubar)
	if (win != mui_menubar_get(win->ui)) {
		int title_height = 35; // approx menubar height
		if (frame.t < title_height)
			c2_rect_offset(&frame, 0, title_height - frame.t);
		if (frame.t > win->ui->screen_size.y - title_height)
			c2_rect_offset(&frame, 0, win->ui->screen_size.y - title_height - frame.t);
		if (frame.l > win->ui->screen_size.x - 50)
			c2_rect_offset(&frame, win->ui->screen_size.x - 50 - frame.l, 0);
		if (frame.r < 50)
			c2_rect_offset(&frame, 50 - frame.r, 0);
	}

	c2_rect_t old_frame = win->frame;
	if (win->wdef)
		win->wdef(win, MUI_WDEF_RESIZE, &frame);
	if (c2_rect_equal(&frame, &old_frame))
		return;
	mui_window_inval(win, NULL);
	win->frame = frame;
	mui_font_t * main = mui_font_find(win->ui, "main", 0);
	c2_rect_t parts[MUI_WINDOW_PART_COUNT];
	mui_window_update_rects(win, main, parts);
	mui_window_inval(win, NULL);
}
