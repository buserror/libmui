/*
 * mui_dialog_props.c
 *
 * Copyright (C) 2024 Michel Pollet <buserror@gmail.com>
 *
 * SPDX-License-Identifier: MIT
 */
#define _GNU_SOURCE // for asprintf
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "libfdt.h"

#include "mui_dialog_props.h"
#include "mui_dlge_undo.h"
#include "mui_dlge_editor.h"

enum {
	MUI_DP_OK = FCC('o','k',' ',' '),
	MUI_DP_CANCEL = FCC('c','a','n','c'),
	MUI_DP_NAME = FCC('d','n','a','m'),
	MUI_DP_TITLE = FCC('d','t','i','t'),
	MUI_DP_WIDTH = FCC('d','w','i','d'),
	MUI_DP_HEIGHT = FCC('d','h','i','g'),
};

typedef struct mui_dialog_props_t {
	mui_window_t *		win;
	mui_document_t *	doc;
	char *				dialog_name; // if not NULL, we're editing
	mui_dialog_properties_t original_props;
	mui_control_t *		ok, *cancel;
	mui_control_t *		name, *title, *width, *height;
} mui_dialog_props_t;

static int
_dialog_props_window_action(
		mui_window_t * win,
		void * 			cb_param,
		uint32_t 		what,
		void * 			param)
{
	mui_dialog_props_t * dp = cb_param;

	if (what == MUI_WINDOW_ACTION_CLOSE) {
		if (dp->dialog_name) {
			free(dp->dialog_name);
			dp->dialog_name = NULL;
		}
		free(dp);
	}
	return 0;
}

static int
_dialog_props_action_cb(
		mui_control_t * c,
		void * 			cb_param,
		uint32_t 		what,
		void * 			param)
{
	mui_dialog_props_t * dp = cb_param;

	if (what != MUI_CONTROL_ACTION_SELECT)
		return 0;

	switch (mui_control_get_uid(c)) {
		case MUI_DP_OK: {
			char name[64], title[64], width_str[16], height_str[16];
			mui_textedit_get_text(dp->name, name, sizeof(name));
			mui_textedit_get_text(dp->title, title, sizeof(title));
			mui_textedit_get_text(dp->width, width_str, sizeof(width_str));
			mui_textedit_get_text(dp->height, height_str, sizeof(height_str));

			int width = atoi(width_str);
			int height = atoi(height_str);

			bool changed = false;
			if (dp->dialog_name) { // editing
				if (strcmp(dp->dialog_name, name) != 0 ||
					strcmp(dp->original_props.title, title) != 0 ||
					dp->original_props.width != (unsigned)width ||
					dp->original_props.height != (unsigned)height) {
					changed = true;
				}
			} else { // new dialog
				changed = true;
			}
			if (!changed) {
				mui_window_dispose(dp->win);
				break;
			}

			if (!name[0] || !title[0] || !width_str[0] || !height_str[0]) {
				mui_alert(dp->win->ui, C2_PT(0,0), "Error",
						"All fields must be filled.", MUI_ALERT_INFO);
				return 0;
			}
			for (int i = 0; name[i]; i++) {
				if (!isalnum(name[i]) && name[i] != '_') {
					mui_alert(dp->win->ui, C2_PT(0,0), "Error",
						"The dialog name can only contain alphanumeric characters and underscores.", MUI_ALERT_INFO);
					return 0;
				}
			}
			if (width <= 0 || height <= 0) {
				mui_alert(dp->win->ui, C2_PT(0,0), "Error",
						"Width and Height must be positive integers greater than zero.", MUI_ALERT_INFO);
				return 0;
			}

			bool ok = false;
			if (dp->dialog_name) {
				// if name has changed, check for existence
				if (strcmp(dp->dialog_name, name) != 0) {
					mui_dialog_properties_t props;
					if (mui_document_get_dialog_properties(dp->doc, name, &props)) {
						mui_alert(dp->win->ui, C2_PT(0,0), "Error",
								"A dialog with that name already exists. Please choose a different name.", MUI_ALERT_INFO);
						return 0;
					}
				}
				ok = mui_document_do_update_dialog(dp->doc, dp->dialog_name, name, title, width, height);
				if (ok) {
					mui_window_t *win;
					TAILQ_FOREACH(win, &dp->win->ui->windows, self) {
						if (win->uid == MUI_DLGE_EDITOR_WINDOW_UID_BASE) {
							mui_dlge_editor_t *ed = (mui_dlge_editor_t *)win;
							if (ed->doc == dp->doc && strcmp(ed->dialog_name, dp->dialog_name) == 0) {
								if (strcmp(ed->dialog_name, name) != 0) {
									free(ed->dialog_name);
									ed->dialog_name = strdup(name);
								}
								mui_window_set_title(win, title);
								c2_rect_t f = win->frame;
								f.r = f.l + width;
								f.b = f.t + height;
								mui_window_set_frame(win, f);
							}
						}
					}
				}
			} else {
				mui_dialog_properties_t props;
				if (mui_document_get_dialog_properties(dp->doc, name, &props)) {
					mui_alert(dp->win->ui, C2_PT(0,0), "Error",
							"A dialog with that name already exists. Please choose a different name.", MUI_ALERT_INFO);
					return 0;
				}
				ok = mui_document_do_add_dialog(dp->doc, name, title, width, height);
				if (ok)
					mui_dlge_editor_open(dp->win->ui, dp->doc, name);
			}
			if (ok)
				mui_window_dispose(dp->win);
		} break;
		case MUI_DP_CANCEL:
			mui_window_dispose(dp->win);
			break;
	}
	return 0;
}

void
mui_dialog_props_open(
		mui_t *ui,
		mui_document_t *doc,
		const char *dialog_name) // NULL for new dialog
{
	mui_window_t *w = NULL;
	printf("%s: Attempting to load dialog 'dialog_properties' from resources...\n", __func__);
	w = mui_dialog_load(ui, "dialog_properties", MUI_WINDOW_LAYER_MODAL, 0);

	if (!w) {
		printf("%s: Failed to load dialog 'dialog_properties'\n", __func__);
		return;
	}

	mui_dialog_props_t *dp = calloc(1, sizeof(*dp));
	dp->win = w;

	printf("%s: Loaded dialog from resources!\n", __func__);
	// Center it
	c2_rect_t wpos = w->frame;
	c2_coord_t width = c2_rect_width(&wpos);
	c2_coord_t height = c2_rect_height(&wpos);
	wpos.l = (ui->screen_size.x / 2) - (width / 2);
	wpos.t = (ui->screen_size.y * 0.4) - (height / 2);
	wpos.r = wpos.l + width;
	wpos.b = wpos.t + height;
	mui_window_set_frame(w, wpos);
	
	mui_window_set_visible(w, true);

	dp->name = mui_control_get_by_id(w, MUI_DP_NAME);
	dp->title = mui_control_get_by_id(w, MUI_DP_TITLE);
	dp->width = mui_control_get_by_id(w, MUI_DP_WIDTH);
	dp->height = mui_control_get_by_id(w, MUI_DP_HEIGHT);
	dp->ok = mui_control_get_by_id(w, MUI_DP_OK);
	dp->cancel = mui_control_get_by_id(w, MUI_DP_CANCEL);

	if (w && dialog_name)
		mui_window_set_title(w, "Dialog Properties");
	else if (w)
		mui_window_set_title(w, "New Dialog");

	dp->doc = doc;
	dp->dialog_name = dialog_name ? strdup(dialog_name) : NULL;
	mui_window_set_action(w, _dialog_props_window_action, dp);

	if (dp->dialog_name) {
		if (mui_document_get_dialog_properties(doc, dp->dialog_name, &dp->original_props)) {
			mui_dialog_properties_t *props = &dp->original_props;
			if (dp->name) mui_textedit_set_text(dp->name, dp->dialog_name);
			if (dp->title) mui_textedit_set_text(dp->title, props->title);
			char str[16];
			snprintf(str, sizeof(str), "%u", props->width);
			if (dp->width) mui_textedit_set_text(dp->width, str);
			snprintf(str, sizeof(str), "%u", props->height);
			if (dp->height) mui_textedit_set_text(dp->height, str);
		}
	} else {
		if (dp->width) mui_textedit_set_text(dp->width, "400");
		if (dp->height) mui_textedit_set_text(dp->height, "300");
	}

	if (dp->ok) {
		dp->ok->key_equ = MUI_KEY_EQU(0, MUI_KEY_RETURN);
		mui_control_set_action(dp->ok, _dialog_props_action_cb, dp);
	}
	if (dp->cancel) {
		dp->cancel->key_equ = MUI_KEY_EQU(0, MUI_KEY_ESCAPE);
		mui_control_set_action(dp->cancel, _dialog_props_action_cb, dp);
	}
}
