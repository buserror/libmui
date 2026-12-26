/*
 * mui_debug.c
 *
 * Copyright (C) 2024 Michel Pollet <buserror@gmail.com>
 *
 * SPDX-License-Identifier: MIT
 */

#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#include "mui.h"
#include "mui/mui_debug.h"
#include "mui_priv.h"
#include "mui_menus_priv.h"
#include "libfdt.h"

enum {
	MUI_DEBUG_CMD_DUMP_FRONT_DIALOG = FCC('d','d','m','p'),
	MUI_DEBUG_MENU_UID = FCC('d','b','u','g'),
};

static mui_menu_item_t m_mui_debug_menu[] = {
	{ .title = "Save Front Dialog...", .uid = MUI_DEBUG_CMD_DUMP_FRONT_DIALOG },
	{ },
};

static int
_debug_stdfile_save_dialog_cb(
		mui_window_t *win,
		void * cb_param,
		uint32_t what,
		void * param)
{
	mui_window_t *target_win = cb_param;
	switch (what) {
		case MUI_STDF_ACTION_SELECT: {
			char * path = mui_stdfile_get_selected_path(win);
			if (path) {
				size_t fdt_size = 0;
				char *name = strdup(target_win->title ? target_win->title : "dialog");
				for (int i = 0; name[i]; i++) {
					if (!isalnum(name[i]) && name[i] != '_')
						name[i] = '_';
				}
				void *fdt = mui_dialog_save_to_fdt(target_win, name, &fdt_size);
				free(name);

				if (fdt) {
					FILE *f = fopen(path, "wb");
					if (f) {
						fwrite(fdt, 1, fdt_size, f);
						fclose(f);
						printf("Saved dialog to %s\n", path);
					} else {
						perror("Failed to save dialog");
					}
					free(fdt);
				}
				free(path);
			}
			mui_window_dispose(win);
		} break;
		case MUI_STDF_ACTION_CANCEL: {
			mui_window_dispose(win);
		} break;
	}
	return 0;
}

static int
_debug_menu_action_cb(
		mui_window_t *win,
		void * cb_param,
		uint32_t what,
		void * param)
{
	mui_t *ui = cb_param;
	if (what == MUI_MENUBAR_ACTION_SELECT) {
		mui_menu_item_t * item = param;
		if (item->uid == MUI_DEBUG_CMD_DUMP_FRONT_DIALOG) {
			mui_window_t *front = NULL;
			mui_window_t *w, *save;
			TAILQ_FOREACH_REVERSE_SAFE(w, &ui->windows, windows, self, save) {
				if (w->flags.hidden)
					continue;
				// Skip menubar and menus (though mui_window_front already skips them)
				if (w->flags.layer >= MUI_WINDOW_MENUBAR_LAYER)
					continue;
				// Skip alerts and standard file dialogs
				if (w->uid == FCC('a','l','r','t') ||
					w->uid == FCC('s','t','d','f'))
					continue;
				front = w;
				break;
			}
			if (front) {
				char *default_name;
				asprintf(&default_name, "%s.dtb", front->title ? front->title : "dialog");
				mui_window_t *sf = mui_stdfile_put(ui,
						C2_PT(0, 0),
						"Save Dialog As...",
						"dtb",
						NULL, default_name, 0);
				free(default_name);
				mui_window_set_action(sf, _debug_stdfile_save_dialog_cb, front);
			}
		}
	}
	return 0;
}

void
mui_debug_init(
		mui_t *ui)
{
}

bool
mui_debug_handle_event( //
	mui_t		*ui,
	mui_event_t *ev)
{
	if (ev->type == MUI_EVENT_KEYDOWN) {
		if ((ev->modifiers & MUI_MODIFIER_SUPER) &&
			(ev->modifiers & MUI_MODIFIER_SHIFT) &&
			(toupper(ev->key.key) == 'D' || ev->key.key == MUI_KEY_F7)) {

			mui_window_t *mbar_win = mui_menubar_get(ui);
			if (!mbar_win)
				return false;

			mui_control_t *debug_menu_c =
				mui_control_get_by_id(mbar_win, MUI_DEBUG_MENU_UID);
			if (!debug_menu_c) {
				debug_menu_c = mui_menubar_add_simple(
					mbar_win, "MUI", MUI_DEBUG_MENU_UID, m_mui_debug_menu);
				mui_window_set_action(mbar_win, _debug_menu_action_cb, ui);
			}
			if (debug_menu_c) {
				//	mui_menubar_open(ui, debug_menu_c);
			}
			return true;
		}
	}
	return false;
}
