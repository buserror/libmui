/*
 * mui_dlge_control_props.c
 *
 * Copyright (C) 2024 Michel Pollet <buserror@gmail.com>
 *
 * SPDX-License-Identifier: MIT
 */
#define _GNU_SOURCE // for asprintf
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "libfdt.h"

#include "mui_dlge_control_props.h"
#include "mui_dlge_undo.h"
#include "mui_dlge_editor.h"

// Prototypes for functions in mui_document.c we'll need
bool mui_document_get_control_properties(
		mui_document_t *doc, const char *dialog_name, uint32_t seq_id,
		mui_control_properties_t *props);

static uint32_t
_get_props_hash(
		const mui_control_properties_t *props)
{
	char *str;
	// Note: compatible isn't included, it's not editable here.
	asprintf(&str, "L:%s|I:%s|F:%d,%d,%d,%d|D:%d|f:%u|d:%d|m:%u|fnt:%s|ke:%u",
		props->label, props->id,
		props->frame.l, props->frame.t,
		c2_rect_width(&props->frame), c2_rect_height(&props->frame),
		props->is_default, props->flags, props->disabled,
		props->uid_mask, props->font, props->key_equ.value);
	uint32_t hash = mui_hash(str);
	free(str);
	return hash;
}

enum {
	MUI_CP_OK = FCC('o','k',' ',' '),
	MUI_CP_CANCEL = FCC('c','a','n','c'),
	MUI_CP_LABEL = FCC('l','a','b','l'),
	MUI_CP_ID = FCC('i','d',' ',' '),
	MUI_CP_X = FCC('p','o','s','x'),
	MUI_CP_Y = FCC('p','o','s','y'),
	MUI_CP_W = FCC('s','i','z','w'),
	MUI_CP_H = FCC('s','i','z','h'),
	MUI_CP_ALIGN = FCC('a','l','i','g'),
	MUI_CP_DISABLED = FCC('d','i','s','a'),
	MUI_CP_SHORTCUT = FCC('s','c','u','t'),
	MUI_CP_CTRL = FCC('c','t','r','l'),
	MUI_CP_SHIFT = FCC('s','h','i','f'),
	MUI_CP_ALT = FCC('a','l','t',' '),
	MUI_CP_SUPER = FCC('s','u','p','e'),
	MUI_CP_MASK = FCC('m','a','s','k'),
	MUI_CP_FONT = FCC('f','o','n','t'),
};

bool
mui_cdef_align(
		struct mui_control_t * 	c,
		uint8_t 				what,
		void * 					param);

typedef struct mui_dlge_control_props_t {
	mui_window_t *		win;
	mui_document_t *	doc;
	uint32_t			seq_id;
	uint32_t			original_props_hash;
	mui_window_ref_t	editor_win;
	mui_control_t *		ok, *cancel;
	mui_control_t *		label, *id;
	mui_control_t *		x, *y, *width, *height;
	// control-specific properties
	mui_control_t *		default_cb, *disabled_cb;
	mui_control_t *		align;
	mui_control_t *		ctrl_cb, *shift_cb, *alt_cb, *super_cb;
	mui_control_t *		shortcut;
	mui_control_t *		uid_mask;
	mui_control_t *		font;
} mui_dlge_control_props_t;

static int
_control_props_window_action(
		mui_window_t * win,
		void * 			cb_param,
		uint32_t 		what,
		void * 			param)
{
	mui_dlge_control_props_t * cp = cb_param;
	if (what == MUI_WINDOW_ACTION_CLOSE) {
		mui_window_deref(&cp->editor_win);
		free(cp);
	}
	return 0;
}

static int
_control_props_action_cb(
		mui_control_t * c,
		void * 			cb_param,
		uint32_t 		what,
		void * 			param)
{
	mui_dlge_control_props_t * cp = cb_param;
	mui_dlge_editor_t *ed = (mui_dlge_editor_t*)cp->editor_win.window;

	switch (mui_control_get_uid(c)) {
		case MUI_CP_OK: {
			mui_control_properties_t props = {};
			// Read current properties first to fill in the compatible string etc
			mui_document_get_control_properties(cp->doc, ed->dialog_name, cp->seq_id, &props);

			char label[64], id[16], x_str[8], y_str[8], w_str[8], h_str[8];
			mui_textedit_get_text(cp->label, label, sizeof(label));
			mui_textedit_get_text(cp->id, id, sizeof(id));
			mui_textedit_get_text(cp->x, x_str, sizeof(x_str));
			mui_textedit_get_text(cp->y, y_str, sizeof(y_str));
			mui_textedit_get_text(cp->width, w_str, sizeof(w_str));
			mui_textedit_get_text(cp->height, h_str, sizeof(h_str));

			strncpy(props.label, label, sizeof(props.label)-1);
			strncpy(props.id, id, sizeof(props.id)-1);
			props.id[4] = 0; // trim to 4 chars
			props.frame.l = atoi(x_str);
			props.frame.t = atoi(y_str);
			props.frame.r = props.frame.l + atoi(w_str);
			props.frame.b = props.frame.t + atoi(h_str);

			if (cp->default_cb)
				props.is_default = mui_control_get_value(cp->default_cb);
			if (cp->disabled_cb)
				props.disabled = mui_control_get_value(cp->disabled_cb);
			if (cp->align)
				props.flags = mui_control_get_value(cp->align);

			if (cp->shortcut) {
				char sc[16];
				mui_textedit_get_text(cp->shortcut, sc, sizeof(sc));
				props.key_equ.key = sc[0];
				props.key_equ.mod = 0;
				if (mui_control_get_value(cp->ctrl_cb)) props.key_equ.mod |= MUI_MODIFIER_CTRL;
				if (mui_control_get_value(cp->shift_cb)) props.key_equ.mod |= MUI_MODIFIER_SHIFT;
				if (mui_control_get_value(cp->alt_cb)) props.key_equ.mod |= MUI_MODIFIER_ALT;
				if (mui_control_get_value(cp->super_cb)) props.key_equ.mod |= MUI_MODIFIER_SUPER;
			}
			if (cp->uid_mask) {
				char mask[16];
				mui_textedit_get_text(cp->uid_mask, mask, sizeof(mask));
				uint32_t val = strtoul(mask, NULL, 16);
				props.uid_mask = FCC(
					(val >> 24) & 0xff,
					(val >> 16) & 0xff,
					(val >> 8) & 0xff,
					(val >> 0) & 0xff
				);
			}
			if (cp->font) {
				mui_textedit_get_text(cp->font, props.font, sizeof(props.font));
			}

			if (_get_props_hash(&props) == cp->original_props_hash) {
				mui_window_dispose(cp->win);
				break;
			}
			// Add validation if needed here

			if (mui_document_do_update_control_properties(
						cp->doc, ed->dialog_name, cp->seq_id, &props)) {
				if (cp->editor_win.window)
					mui_dlge_editor_repopulate_controls(cp->editor_win.window);
				mui_window_dispose(cp->win);
			}
		} break;
		case MUI_CP_CANCEL:
			mui_window_dispose(cp->win);
			break;
	}
	return 0;
}

void
mui_dlge_control_props_open(
		mui_t *ui,
		mui_window_t *editor_win,
		uint32_t seq_id)
{
	mui_dlge_editor_t *ed = (mui_dlge_editor_t*)editor_win;
	mui_document_t *doc = ed->doc;

	mui_control_properties_t props;
	if (!mui_document_get_control_properties(doc, ed->dialog_name, seq_id, &props)) {
		mui_alert(ui, C2_PT(0,0), "Error", "Could not read control properties.", MUI_ALERT_INFO);
		return;
	}

	char title[64];
	snprintf(title, sizeof(title), "%s Properties", props.compatible);

	mui_window_t *w = NULL;
	printf("%s: Attempting to load dialog 'control_properties' from resources...\n", __func__);
	w = mui_dialog_load(ui, "control_properties", MUI_WINDOW_LAYER_MODAL, 0);

	if (!w) {
		printf("%s: Failed to load dialog 'control_properties'\n", __func__);
		return;
	}

	mui_dlge_control_props_t *cp = calloc(1, sizeof(*cp));
	cp->win = w;

	printf("%s: Loaded dialog from resources!\n", __func__);
	mui_window_set_title(w, title);

	c2_rect_t wpos = w->frame;
	c2_coord_t width = c2_rect_width(&wpos);
	c2_coord_t height = c2_rect_height(&wpos);
	wpos.l = (ui->screen_size.x / 2) - (width / 2);
	wpos.t = (ui->screen_size.y * 0.4) - (height / 2);
	wpos.r = wpos.l + width;
	wpos.b = wpos.t + height;
	mui_window_set_frame(w, wpos);

	mui_window_set_visible(w, true);

	// Hook up controls
	cp->ok = mui_control_get_by_id(w, MUI_CP_OK);
	cp->cancel = mui_control_get_by_id(w, MUI_CP_CANCEL);
	cp->label = mui_control_get_by_id(w, MUI_CP_LABEL);
	cp->id = mui_control_get_by_id(w, MUI_CP_ID);
	cp->x = mui_control_get_by_id(w, MUI_CP_X);
	cp->y = mui_control_get_by_id(w, MUI_CP_Y);
	cp->width = mui_control_get_by_id(w, MUI_CP_W);
	cp->height = mui_control_get_by_id(w, MUI_CP_H);
	cp->align = mui_control_get_by_id(w, MUI_CP_ALIGN);
	if (cp->align) {
		cp->align->cdef = mui_cdef_align;
	}
	cp->disabled_cb = mui_control_get_by_id(w, MUI_CP_DISABLED);
	cp->shortcut = mui_control_get_by_id(w, MUI_CP_SHORTCUT);
	cp->ctrl_cb = mui_control_get_by_id(w, MUI_CP_CTRL);
	cp->shift_cb = mui_control_get_by_id(w, MUI_CP_SHIFT);
	cp->alt_cb = mui_control_get_by_id(w, MUI_CP_ALT);
	cp->super_cb = mui_control_get_by_id(w, MUI_CP_SUPER);
	cp->uid_mask = mui_control_get_by_id(w, MUI_CP_MASK);
	cp->font = mui_control_get_by_id(w, MUI_CP_FONT);

	// Common initialization
	cp->doc = doc;
	mui_window_ref(&cp->editor_win, editor_win, 0);
	cp->seq_id = seq_id;
	cp->original_props_hash = _get_props_hash(&props);
	mui_window_set_action(w, _control_props_window_action, cp);

	if (cp->ok) {
		cp->ok->key_equ = MUI_KEY_EQU(0, MUI_KEY_RETURN);
		mui_control_set_action(cp->ok, _control_props_action_cb, cp);
	}
	if (cp->cancel) {
		cp->cancel->key_equ = MUI_KEY_EQU(0, MUI_KEY_ESCAPE);
		mui_control_set_action(cp->cancel, _control_props_action_cb, cp);
	}

	if (cp->label) mui_textedit_set_text(cp->label, props.label);
	if (cp->id) mui_textedit_set_text(cp->id, props.id);
	char str[16];
	snprintf(str, sizeof(str), "%d", props.frame.l);
	if (cp->x) mui_textedit_set_text(cp->x, str);
	snprintf(str, sizeof(str), "%d", props.frame.t);
	if (cp->y) mui_textedit_set_text(cp->y, str);
	snprintf(str, sizeof(str), "%d", c2_rect_width(&props.frame));
	if (cp->width) mui_textedit_set_text(cp->width, str);
	snprintf(str, sizeof(str), "%d", c2_rect_height(&props.frame));
	if (cp->height) mui_textedit_set_text(cp->height, str);

	if (cp->default_cb)
		mui_control_set_value(cp->default_cb, props.is_default);
	if (cp->disabled_cb)
		mui_control_set_value(cp->disabled_cb, props.disabled);
	if (cp->align)
		mui_control_set_value(cp->align, props.flags);

	if (cp->shortcut) {
		str[0] = props.key_equ.key;
		str[1] = 0;
		mui_textedit_set_text(cp->shortcut, str);
	}
	if (cp->ctrl_cb) mui_control_set_value(cp->ctrl_cb, !!(props.key_equ.mod & MUI_MODIFIER_CTRL));
	if (cp->shift_cb) mui_control_set_value(cp->shift_cb, !!(props.key_equ.mod & MUI_MODIFIER_SHIFT));
	if (cp->alt_cb) mui_control_set_value(cp->alt_cb, !!(props.key_equ.mod & MUI_MODIFIER_ALT));
	if (cp->super_cb) mui_control_set_value(cp->super_cb, !!(props.key_equ.mod & MUI_MODIFIER_SUPER));

	if (cp->uid_mask) {
		snprintf(str, sizeof(str), "%02X%02X%02X%02X",
			(props.uid_mask >> 0) & 0xff,
			(props.uid_mask >> 8) & 0xff,
			(props.uid_mask >> 16) & 0xff,
			(props.uid_mask >> 24) & 0xff);
		mui_textedit_set_text(cp->uid_mask, str);
	}
	if (cp->font) {
		mui_textedit_set_text(cp->font, props.font);
	}
}
