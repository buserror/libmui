/*
 * ui_tests.c
 *
 * Copyright (C) 2023 Michel Pollet <buserror@gmail.com>
 *
 * SPDX-License-Identifier: MIT
 */
#define _GNU_SOURCE // for asprintf
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <unistd.h>
#include "libfdt.h"

#include "mui.h"
#include "mui_shell_plugin.h"
#include "c2_geometry.h"
#include "cg.h"
#include "mui_dialog_editor_cmds.h"
#include "mui_document.h"
#include "mui_dlge_undo.h"
#include "mui_dialog_props.h"
#include "mui_dlge_palette.h"
#include "mui_dlge_editor.h"
#include "mui_dlge_select.h"
#include "mui_dlge_control_props.h"
#include "fonts/mui_geneva_font.h"
#define MUI_DLGE_MENUS_DEFINE
#include "mui_dlge_menus.h"
#include "mui/mui_resource_map.h"

bool g_grid_enabled = true;
bool g_show_outlines = true;
bool g_show_tab_order = false;

DECLARE_C_ARRAY(uint32_t, seq_id_array, 8);
IMPLEMENT_C_ARRAY(seq_id_array);

static mui_document_t *
_mui_dlge_get_front_document(
    mui_t *ui)
{
    mui_window_t *w = mui_window_front(ui);
    if (!w)
        return NULL;
    if (w->uid == MUI_DOCUMENT_WINDOW_UID_BASE)
        return (mui_document_t*)w;
    if (w->uid == MUI_DLGE_EDITOR_WINDOW_UID_BASE)
        return ((mui_dlge_editor_t*)w)->doc;
    return NULL;
}

typedef struct cg_ui_t {
        mui_t *ui;
} cg_ui_t;


static void
_test_show_about(
		cg_ui_t *g)
{
	mui_window_t *w = mui_window_get_by_id(g->ui, MUI_CMD_ABOUT);
	if (w) {
		mui_window_select(w);
		return;
	}
	w = mui_alert(g->ui, C2_PT(0,0),
					"Dialog Editor",
					"Version " "(dev)" "\n"
					"Build " __DATE__ " " __TIME__,
					MUI_ALERT_INFO);
	mui_window_set_id(w, MUI_CMD_ABOUT);
}


typedef struct {
	mui_document_t *doc;
} stdfile_save_cb_param_t;

static int
_stdfile_save_cb(
		mui_window_t *win,
		void * cb_param,
		uint32_t what,
		void * param)
{
	stdfile_save_cb_param_t *p = cb_param;
	switch (what) {
		case MUI_STDF_ACTION_SELECT: {
			char * path = mui_stdfile_get_selected_path(win);
			if (path) {
				mui_document_save(p->doc, path);
				free(path);
			}
			mui_window_dispose(win);
		} break;
		case MUI_STDF_ACTION_CANCEL: {
			mui_window_dispose(win);
		} break;
		case MUI_WINDOW_ACTION_CLOSE: {
			free(p);
		} break;
	}
	return 0;
}

static int
_stdfile_open_cb(
		mui_window_t *win,
		void * cb_param,
		uint32_t what,
		void * param)
{
	cg_ui_t *g = cb_param;
	switch (what) {
		case MUI_STDF_ACTION_SELECT: {
			char * path = mui_stdfile_get_selected_path(win);
			if (path) {
				bool found = false;
				int count = mui_document_count(g->ui);
				for (int i = 0; i < count; i++) {
					mui_document_t *doc = mui_document_get_by_index(g->ui, i);
					const char *doc_path = mui_document_get_pathname(doc);
					if (doc_path && strcmp(doc_path, path) == 0) {
						mui_window_select(&doc->win);
						found = true;
						break;
					}
				}
				if (!found)
					mui_document_open(g->ui, path);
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
_close_alert_cb(
		mui_window_t *win,
		void * cb_param,
		uint32_t what,
		void * param)
{
	mui_document_t *doc = cb_param;
	if (what != MUI_CONTROL_ACTION_SELECT)
		return 0;

	mui_control_t * c = param;
	uint32_t uid = mui_control_get_uid(c);
	switch (uid) {
		case MUI_ALERT_BUTTON_OK: // "Save"
			printf("Simulating save for '%s'\n", doc->win.title);
			mui_document_set_dirty(doc, false);
			mui_window_dispose(&doc->win);
			break;
		case MUI_ALERT_BUTTON_OTHER: // "Don't Save"
			mui_window_dispose(&doc->win);
			break;
		case MUI_ALERT_BUTTON_CANCEL: // "Cancel"
			// do nothing
			break;
	}
	mui_window_dispose(win); // dispose alert
	return 0;
}

static int
_revert_alert_cb(
		mui_window_t *win,
		void * cb_param,
		uint32_t what,
		void * param)
{
	mui_document_t *doc = cb_param;
	if (what != MUI_CONTROL_ACTION_SELECT)
		return 0;

	mui_control_t * c = param;
	uint32_t uid = mui_control_get_uid(c);
	if (uid == MUI_ALERT_BUTTON_OK) { // OK
		mui_document_revert(doc);
	}
	mui_window_dispose(win); // dispose alert
	return 0;
}

typedef struct {
	mui_document_t *doc;
	char *name;
} delete_dialog_cb_param_t;

static int
_delete_dialog_alert_cb(
		mui_window_t *win,
		void * cb_param,
		uint32_t what,
		void * param)
{
	delete_dialog_cb_param_t *p = cb_param;
	if (what != MUI_CONTROL_ACTION_SELECT)
		return 0;

	mui_control_t * c = param;
	uint32_t uid = mui_control_get_uid(c);
	if (uid == MUI_ALERT_BUTTON_OK) { // OK
		mui_document_do_delete_dialog(p->doc, p->name);
	}
	free(p->name);
	free(p);
	mui_window_dispose(win); // dispose alert
	return 0;
}


static void
_mui_dlge_menu_close_window(
		mui_t *ui)
{
	mui_window_t *w = mui_window_front(ui);
	if (!w)
		return;
	if (w->uid == MUI_DOCUMENT_WINDOW_UID_BASE) {
		mui_document_t *doc = (mui_document_t*)w;
		if (mui_document_is_dirty(doc)) {
			char *msg;
			asprintf(&msg, "Document \"%s\" has unsaved changes.",
				w->title);
			mui_window_t *alert = mui_alert(ui, C2_PT(0,0),
				"Unsaved Changes", msg,
				MUI_ALERT_FLAG_OK | MUI_ALERT_FLAG_CANCEL | MUI_ALERT_FLAG_OTHER_BUTTON);
			free(msg);
			mui_control_t *ok_btn = mui_control_get_by_id(alert, MUI_ALERT_BUTTON_OK);
			if (ok_btn)
				mui_control_set_title(ok_btn, "Save");
			mui_window_set_action(alert, _close_alert_cb, doc);
		} else {
			mui_window_dispose(w);
		}
	} else if (w->uid == MUI_DLGE_EDITOR_WINDOW_UID_BASE) {
		mui_window_dispose(w);
	}
}

static void
_mui_dlge_menu_revert_document(
		mui_t *ui)
{
	mui_document_t *doc = _mui_dlge_get_front_document(ui);
	if (!doc)
		return;
	if (mui_document_is_dirty(doc) && mui_document_get_pathname(doc)) {
		mui_window_t *w = &doc->win;
		char *msg;
		asprintf(&msg, "Revert document \"%s\" to last saved version?",
			w->title);
		mui_window_t *alert = mui_alert(ui, C2_PT(0,0),
			"Revert Document", msg,
			MUI_ALERT_WARN);
		free(msg);
		mui_window_set_action(alert, _revert_alert_cb, doc);
	}
}

static void
_mui_dlge_menu_save_document(
		mui_t *ui,
		mui_menu_item_t *item)
{
	mui_document_t *doc = _mui_dlge_get_front_document(ui);
	if (!doc)
		return;
	const char *pathname = mui_document_get_pathname(doc);
	if (item->uid == MUI_CMD_SAVE && pathname) {
		mui_document_save(doc, pathname);
	} else {
		char *save_filename_str;
		if (pathname) {
			const char *b_name = strrchr(pathname, '/');
			b_name = b_name ? b_name + 1 : pathname;
			save_filename_str = strdup(b_name);
		} else {
			save_filename_str = strdup("Untitled.dtb");
		}
		mui_window_t *sf = mui_stdfile_put(ui,
				C2_PT(0, 0),
				"Save document as…",
				"dtb",
				NULL, save_filename_str, 0);
		free(save_filename_str);

		stdfile_save_cb_param_t *p = malloc(sizeof(*p));
		p->doc = doc;
		mui_window_set_action(sf, _stdfile_save_cb, p);
	}
}

static void
_mui_dlge_menu_delete_selection(
		mui_t *ui)
{
	mui_window_t *w = mui_window_front(ui);
	if (!w || w->uid != MUI_DLGE_EDITOR_WINDOW_UID_BASE)
		return;
	mui_dlge_editor_t *ed = (mui_dlge_editor_t*)w;

	seq_id_array_t selected_seq_ids;
	seq_id_array_init(&selected_seq_ids);
	mui_control_t *c = mui_controls_first(&ed->win.controls, MUI_CONTROLS_ALL);
	while(c) {
		mui_dlge_control_state_t *s = mui_dlge_editor_get_control_state(c);
		if (s && s->is_selected)
			seq_id_array_add(&selected_seq_ids, s->seq_id);
		c = mui_controls_next(c, MUI_CONTROLS_ALL);
	}
	if (selected_seq_ids.count > 0) {
		mui_document_do_delete_controls(ed->doc, ed->dialog_name,
				selected_seq_ids.e, selected_seq_ids.count);
		mui_dlge_editor_repopulate_controls(w);
	}
	seq_id_array_free(&selected_seq_ids);
}

static void
_mui_dlge_menu_copy(
		mui_t *ui)
{
	mui_window_t *w = mui_window_front(ui);
	if (!w) return;

	if (w->uid == MUI_DLGE_EDITOR_WINDOW_UID_BASE) {
		mui_dlge_editor_t *ed = (mui_dlge_editor_t*)w;
		seq_id_array_t selected_seq_ids;
		seq_id_array_init(&selected_seq_ids);
		mui_control_t *c = mui_controls_first(&ed->win.controls, MUI_CONTROLS_ALL);
		while(c) {
			mui_dlge_control_state_t *s = mui_dlge_editor_get_control_state(c);
			if (s && s->is_selected)
				seq_id_array_add(&selected_seq_ids, s->seq_id);
			c = mui_controls_next(c, MUI_CONTROLS_ALL);
		}
		if (selected_seq_ids.count > 0) {
			size_t size = 4096 + selected_seq_ids.count * 1024;
			void *fdt_buf = malloc(size);
			fdt_create_empty_tree(fdt_buf, size);
			int clip_node = fdt_add_subnode(fdt_buf, 0, "clipboard");
			fdt_setprop_string(fdt_buf, clip_node, "type", "controls");

			void *fdt = ed->doc->content_blob.data;
			for (uint i = 0; i < selected_seq_ids.count; i++) {
				int src_offset = mui_document_get_offset_from_seq_id(fdt, ed->dialog_name, selected_seq_ids.e[i]);
				if (src_offset >= 0) {
					const char *name = fdt_get_name(fdt, src_offset, NULL);
					int new_node = fdt_add_subnode(fdt_buf, clip_node, name);
					mui_resource_copy_node_content_recursive(fdt, fdt_buf, src_offset, new_node);
				}
			}
			fdt_pack(fdt_buf);
			mui_clipboard_set_flavor(ui, FCC('d','l','g','e'), fdt_buf, fdt_totalsize(fdt_buf));
			free(fdt_buf);
		}
		seq_id_array_free(&selected_seq_ids);
	} else if (w->uid == MUI_DOCUMENT_WINDOW_UID_BASE) {
		mui_document_t *doc = (mui_document_t*)w;
		int sel = mui_control_get_value(doc->listbox);
		if (sel < 0) return;

		mui_listbox_elems_t *elems = mui_listbox_get_elems(doc->listbox);
		char *name = (char*)elems->e[sel].elem;

		void *fdt = doc->content_blob.data;
		char *path;
		asprintf(&path, "/dialog/%s", name);
		int src_offset = fdt_path_offset(fdt, path);
		free(path);
		if (src_offset < 0) return;

		size_t size = 4096 + fdt_totalsize(fdt); // generous
		void *fdt_buf = malloc(size);
		fdt_create_empty_tree(fdt_buf, size);
		int clip_node = fdt_add_subnode(fdt_buf, 0, "clipboard");
		fdt_setprop_string(fdt_buf, clip_node, "type", "dialog");
		int new_node = fdt_add_subnode(fdt_buf, clip_node, name);
		mui_resource_copy_node_content_recursive(fdt, fdt_buf, src_offset, new_node);
		fdt_pack(fdt_buf);
		mui_clipboard_set_flavor(ui, FCC('d','l','g','e'), fdt_buf, fdt_totalsize(fdt_buf));
		free(fdt_buf);
	}
}

static void
_mui_dlge_menu_delete(
		mui_t *ui);

static void
_mui_dlge_menu_cut(
		mui_t *ui)
{
	_mui_dlge_menu_copy(ui);
	_mui_dlge_menu_delete(ui);
}

static void
_mui_dlge_menu_paste(
		mui_t *ui)
{
	size_t size = 0;
	const void *fdt_buf = mui_clipboard_get_flavor(ui, FCC('d','l','g','e'), &size);
	if (!fdt_buf) return;

	int clip_node = fdt_path_offset(fdt_buf, "/clipboard");
	if (clip_node < 0) return;

	int len;
	const char *type = fdt_getprop(fdt_buf, clip_node, "type", &len);
	if (!type) return;

	mui_window_t *w = mui_window_front(ui);
	if (!w) return;

	if (strcmp(type, "dialog") == 0) {
		mui_document_t *doc = NULL;
		if (w->uid == MUI_DOCUMENT_WINDOW_UID_BASE)
			doc = (mui_document_t*)w;
		else if (w->uid == MUI_DLGE_EDITOR_WINDOW_UID_BASE)
			doc = ((mui_dlge_editor_t*)w)->doc;

		if (doc) {
			mui_document_do_paste_dialogs(doc, (void*)fdt_buf);
		}
	} else if (strcmp(type, "controls") == 0) {
		if (w->uid == MUI_DLGE_EDITOR_WINDOW_UID_BASE) {
			mui_dlge_editor_t *ed = (mui_dlge_editor_t*)w;
			mui_document_do_paste_controls(ed->doc, ed->dialog_name, (void*)fdt_buf);
			mui_dlge_editor_repopulate_controls(w);
		}
	}
}

static void
_mui_dlge_menu_delete(
		mui_t *ui)
{
	mui_window_t *w = mui_window_front(ui);
	if (!w) return;
	if (w->uid == MUI_DLGE_EDITOR_WINDOW_UID_BASE) {
		_mui_dlge_menu_delete_selection(ui);
	} else if (w->uid == MUI_DOCUMENT_WINDOW_UID_BASE) {
		mui_document_t *doc = (mui_document_t*)w;
		int sel = mui_control_get_value(doc->listbox);
		if (sel < 0) return;

		mui_listbox_elems_t *elems = mui_listbox_get_elems(doc->listbox);
		char *name = (char*)elems->e[sel].elem;

		char *msg;
		asprintf(&msg, "Are you sure you want to delete the dialog \"%s\"?", name);
		mui_window_t *alert = mui_alert(ui, C2_PT(0,0),
			"Confirm Deletion", msg,
			MUI_ALERT_WARN);
		free(msg);

		delete_dialog_cb_param_t *p = malloc(sizeof(*p));
		p->doc = doc;
		p->name = strdup(name);
		mui_window_set_action(alert, _delete_dialog_alert_cb, p);
	}
}

static void
_mui_dlge_menu_dialog_props(
		mui_t *ui)
{
	mui_window_t *w = mui_window_front(ui);
	if (!w) return;

	if (w->uid == MUI_DOCUMENT_WINDOW_UID_BASE) {
		mui_document_t *doc = (mui_document_t*)w;
		int sel = mui_control_get_value(doc->listbox);
		if (sel < 0) return;

		mui_listbox_elems_t *elems = mui_listbox_get_elems(doc->listbox);
		if ((uint32_t)sel >= elems->count) return;
		char *name = (char*)elems->e[sel].elem;

		mui_dialog_props_open(ui, doc, name);
	}
}

static void
_mui_dlge_menu_duplicate_selection(
		mui_t *ui)
{
	mui_window_t *w = mui_window_front(ui);
	if (!w || w->uid != MUI_DLGE_EDITOR_WINDOW_UID_BASE)
		return;
	mui_dlge_editor_t *ed = (mui_dlge_editor_t*)w;

	seq_id_array_t selected_seq_ids;
	seq_id_array_init(&selected_seq_ids);
	mui_control_t *c = mui_controls_first(&ed->win.controls, MUI_CONTROLS_ALL);
	while(c) {
		mui_dlge_control_state_t *s = mui_dlge_editor_get_control_state(c);
		if (s && s->is_selected)
			seq_id_array_add(&selected_seq_ids, s->seq_id);
		c = mui_controls_next(c, MUI_CONTROLS_ALL);
	}
	if (selected_seq_ids.count > 0) {
		mui_document_do_duplicate_controls(ed->doc, ed->dialog_name,
				selected_seq_ids.e, selected_seq_ids.count);
		mui_dlge_editor_repopulate_controls(w);
	}
	seq_id_array_free(&selected_seq_ids);
}

static void
_mui_dlge_menu_duplicate(
		mui_t *ui)
{
	mui_window_t *w = mui_window_front(ui);
	if (!w) return;

	if (w->uid == MUI_DLGE_EDITOR_WINDOW_UID_BASE) {
		_mui_dlge_menu_duplicate_selection(ui);
	} else if (w->uid == MUI_DOCUMENT_WINDOW_UID_BASE) {
		mui_document_t *doc = (mui_document_t*)w;
		int sel = mui_control_get_value(doc->listbox);
		if (sel < 0) return;

		mui_listbox_elems_t *elems = mui_listbox_get_elems(doc->listbox);
		char *name = (char*)elems->e[sel].elem;

		mui_document_do_duplicate_dialog(doc, name);
	}
}

static int
_test_dialog_action_cb(
		mui_window_t * win,
		void * 			cb_param,
		uint32_t 		what,
		void * 			param)
{
	if (what == MUI_WINDOW_ACTION_CLOSEBOX) {
		// The default wdef will dispose the window, so we just
		// let it do its thing.
	}
	return 0;
}


static void
_mui_dlge_menu_control_reorder(
		mui_t *ui,
		mui_menu_item_t *item)
{
	mui_window_t *w = mui_window_front(ui);
	if (w && w->uid == MUI_DLGE_EDITOR_WINDOW_UID_BASE) {
		mui_dlge_editor_t *ed = (mui_dlge_editor_t*)w;
		uint32_t seq_id = mui_dlge_editor_get_first_selected_seq_id(w);
		if (seq_id != 0) {
			mui_document_do_reorder_control(ed->doc, ed->dialog_name, seq_id,
					item->uid == MUI_CMD_CONTROL_BRING_TO_FRONT);
		}
	}
}


int
_test_menubar_action(
		mui_window_t *win,
		void * cb_param,
		uint32_t what,
		void * param)
{
	cg_ui_t *g = cb_param;

//	printf("%s %4.4s\n", __func__, (char*)&what);

	switch (what) {
		case MUI_MENUBAR_ACTION_PREPARE: {
			mui_document_t *doc = _mui_dlge_get_front_document(g->ui);
			mui_window_t *w = mui_window_front(g->ui);

			bool doc_is_front = doc != NULL;
			bool doc_is_dirty = doc_is_front && mui_document_is_dirty(doc);

			static char undo_title[64];
			static char redo_title[64];
			const char *undo_name = mui_dlge_undo_get_undo_action_name(doc ? doc->undo_stack : NULL);
			if (undo_name) {
				snprintf(undo_title, sizeof(undo_title), "Undo %s", undo_name);
				m_edit_menu[MUI_EDIT_MENU_UNDO].title = undo_title;
			} else {
				m_edit_menu[MUI_EDIT_MENU_UNDO].title = "Undo";
			}
			m_edit_menu[MUI_EDIT_MENU_UNDO].disabled = !undo_name;

			const char *redo_name = mui_dlge_undo_get_redo_action_name(doc ? doc->undo_stack : NULL);
			if (redo_name) {
				snprintf(redo_title, sizeof(redo_title), "Redo %s", redo_name);
				m_edit_menu[MUI_EDIT_MENU_REDO].title = redo_title;
			} else {
				m_edit_menu[MUI_EDIT_MENU_REDO].title = "Redo";
			}
			m_edit_menu[MUI_EDIT_MENU_REDO].disabled = !redo_name;

			m_file_menu[2].disabled = !doc_is_front; // Close
			m_file_menu[4].disabled = !doc_is_dirty || !doc->pathname; // Revert
			m_file_menu[5].disabled = !doc_is_dirty; // Save
			m_file_menu[6].disabled = !doc_is_front; // Save As

			m_dialog_menu[MUI_DIALOG_MENU_NEW].disabled = !doc_is_front;

			bool dialog_item_selected = false;
			if (w && w->uid == MUI_DOCUMENT_WINDOW_UID_BASE) {
		if (mui_control_get_value(doc->listbox) >= 0 &&
				mui_listbox_get_elems(doc->listbox)->count > 0)
			dialog_item_selected = true;
	}
			m_dialog_menu[MUI_DIALOG_MENU_PROPS].disabled = !dialog_item_selected;
			m_dialog_menu[MUI_DIALOG_MENU_TEST].disabled = !(w && w->uid == MUI_DLGE_EDITOR_WINDOW_UID_BASE);

			int selection_count = 0;
			mui_control_t *selected_control = NULL;
			if (w && w->uid == MUI_DLGE_EDITOR_WINDOW_UID_BASE) {
				mui_dlge_editor_t *ed = (mui_dlge_editor_t*)w;
				mui_control_t *c = mui_controls_first(&ed->win.controls, MUI_CONTROLS_ALL);
				while (c) {
					if (c != ed->growbox) {
						mui_dlge_control_state_t *s = mui_dlge_editor_get_control_state(c);
						if (s && s->is_selected) {
							selection_count++;
							selected_control = c;
						}
					}
					c = mui_controls_next(c, MUI_CONTROLS_ALL);
				}
			}
			m_control_menu[MUI_CONTROL_MENU_PROPS].disabled = selection_count != 1;
			m_control_menu[MUI_CONTROL_MENU_LABEL_ALIGN].disabled = selection_count == 0;
			m_control_menu[MUI_CONTROL_MENU_ALIGN].disabled = selection_count < 2;
			if (selection_count == 1) {
				mui_dlge_editor_t *ed = (mui_dlge_editor_t*)w;
				// find first non-growbox
				mui_control_t *first_c = mui_controls_first(&ed->win.controls, MUI_CONTROLS_ALL);
				while (first_c && first_c == ed->growbox)
					first_c = mui_controls_next(first_c, MUI_CONTROLS_ALL);

				// find last non-growbox
				mui_control_t *last_c = mui_controls_last(&ed->win.controls, MUI_CONTROLS_ALL);
				while(last_c && last_c == ed->growbox)
					last_c = mui_controls_prev(last_c, MUI_CONTROLS_ALL);

				m_control_menu[MUI_CONTROL_MENU_BRING_TO_FRONT].disabled = (selected_control == last_c);
				m_control_menu[MUI_CONTROL_MENU_SEND_TO_BACK].disabled = (selected_control == first_c);
			} else {
				m_control_menu[MUI_CONTROL_MENU_BRING_TO_FRONT].disabled = selection_count != 1;
				m_control_menu[MUI_CONTROL_MENU_SEND_TO_BACK].disabled = selection_count != 1;
			}
			bool delete_enabled = (w && w->uid == MUI_DLGE_EDITOR_WINDOW_UID_BASE && selection_count > 0) ||
						(w && w->uid == MUI_DOCUMENT_WINDOW_UID_BASE && dialog_item_selected);
			m_edit_menu[MUI_EDIT_MENU_DELETE].disabled = !delete_enabled;
			m_edit_menu[MUI_EDIT_MENU_CUT].disabled = !delete_enabled;
			m_edit_menu[MUI_EDIT_MENU_COPY].disabled = !delete_enabled;

			bool paste_enabled = false;
			size_t clip_size = 0;
			const void *fdt_buf = mui_clipboard_get_flavor(g->ui, FCC('d','l','g','e'), &clip_size);
			if (fdt_buf && doc) {
				int clip_node = fdt_path_offset(fdt_buf, "/clipboard");
				if (clip_node >= 0) {
					int len;
					const char *type = fdt_getprop(fdt_buf, clip_node, "type", &len);
					if (type) {
						if (strcmp(type, "dialog") == 0)
							paste_enabled = true; // can paste dialog anywhere as long as doc is front
						else if (strcmp(type, "controls") == 0)
							paste_enabled = (w && w->uid == MUI_DLGE_EDITOR_WINDOW_UID_BASE);
					}
				}
			}
			m_edit_menu[MUI_EDIT_MENU_PASTE].disabled = !paste_enabled;

			bool duplicate_enabled = false;
			if (w) {
				if (w->uid == MUI_DOCUMENT_WINDOW_UID_BASE) {
					duplicate_enabled = dialog_item_selected;
				} else if (w->uid == MUI_DLGE_EDITOR_WINDOW_UID_BASE) {
					duplicate_enabled = selection_count > 0;
				}
			}
			m_edit_menu[MUI_EDIT_MENU_DUPLICATE].disabled = !duplicate_enabled;

			m_edit_menu[MUI_EDIT_MENU_SELECT_ALL].disabled = !(w && w->uid == MUI_DLGE_EDITOR_WINDOW_UID_BASE);
			if (g_grid_enabled)
				strcpy(m_dialog_menu[MUI_DIALOG_MENU_GRID].mark, MUI_GLYPH_TICK);
			else
				m_dialog_menu[MUI_DIALOG_MENU_GRID].mark[0] = 0;
			if (g_show_outlines)
				strcpy(m_dialog_menu[MUI_DIALOG_MENU_OUTLINES].mark, MUI_GLYPH_TICK);
			else
				m_dialog_menu[MUI_DIALOG_MENU_OUTLINES].mark[0] = 0;
			if (g_show_tab_order)
				strcpy(m_dialog_menu[MUI_DIALOG_MENU_TAB_ORDER].mark, MUI_GLYPH_TICK);
			else
				m_dialog_menu[MUI_DIALOG_MENU_TAB_ORDER].mark[0] = 0;


			mui_window_t *palette_w = mui_window_get_by_id(g->ui, FCC('d','l','g','p'));
			if (palette_w) {
				uint32_t selected_tool_uid = mui_dlge_palette_get_selected_tool(palette_w);
				for (int i = 0; m_select_tool_submenu[i].title; i++) {
					if (m_select_tool_submenu[i].uid == selected_tool_uid)
						strcpy(m_select_tool_submenu[i].mark, MUI_GLYPH_TICK);
					else
						m_select_tool_submenu[i].mark[0] = 0;
				}
			}
			mui_window_t *mbar = mui_menubar_get(g->ui);
			mui_control_t *win_menu_c = mui_control_get_by_id(
					mbar, FCC('w','i','n','d'));
			if (win_menu_c) {
				mui_menu_items_t *items = mui_popupmenu_get_items(win_menu_c);
				if (items->read_only) {
					// We need to make a copy of the items to be able to modify them
					mui_menu_item_t * new_e = malloc(sizeof(mui_menu_item_t) * (items->count + 16));
					memcpy(new_e, items->e, sizeof(mui_menu_item_t) * items->count);
					items->e = new_e;
					items->size = items->count + 16;
					items->read_only = false;
				}
				for (unsigned int i = 2; i < items->count; i++) {
					if (items->e[i].title)
						free(items->e[i].title);
				}
				items->count = 2;

				mui_window_t *win;
				TAILQ_FOREACH(win, &g->ui->windows, self) {
					if (!win->flags.hidden && win->title && *win->title &&
							win->flags.layer < MUI_WINDOW_MENUBAR_LAYER) {
						if (win->uid == FCC('d','l','g','p'))
							continue;
						mui_menu_item_t new_item = {
							.title = strdup(win->title),
							.uid = win->uid,
						};
						if (mui_window_isfront(win))
							strcpy(new_item.mark, MUI_GLYPH_TICK);
						mui_menu_items_add(items, new_item);
					}
				}
				mui_menu_items_add(items, (mui_menu_item_t){});
				mui_popupmenu_prepare(win_menu_c);
			}
		}	break;
		case MUI_MENUBAR_ACTION_SELECT: {
			mui_menu_item_t * item = param;
			printf("%s Selected %4.4s '%s'\n", __func__,
					(char*)&item->uid, item->title);
			switch (item->uid) {
				case MUI_CMD_ABOUT: {
					_test_show_about(g);
				}	break;
				case MUI_CMD_NEW: {
					mui_document_new(g->ui);
				} break;
				case MUI_CMD_OPEN: {
					mui_window_t *w = mui_stdfile_get(g->ui,
								C2_PT(0, 0),
								"Open Dialog ToolBox file",
								"dtb",
								NULL, 0);
					mui_window_set_action(w, _stdfile_open_cb, g);
				} break;
				case MUI_CMD_CLOSE: {
					_mui_dlge_menu_close_window(g->ui);
				} break;
				case MUI_CMD_REVERT: {
					_mui_dlge_menu_revert_document(g->ui);
				} break;
				case MUI_CMD_SAVE:
				case MUI_CMD_SAVE_AS: {
					_mui_dlge_menu_save_document(g->ui, item);
				} break;
				case MUI_CMD_UNDO: {
					mui_document_t *doc = _mui_dlge_get_front_document(g->ui);
					if (doc)
						mui_dlge_undo_undo(doc->undo_stack);
				} break;
				case MUI_CMD_REDO: {
					mui_document_t *doc = _mui_dlge_get_front_document(g->ui);
					if (doc)
						mui_dlge_undo_redo(doc->undo_stack);
				} break;
				case MUI_CMD_CUT: {
					_mui_dlge_menu_cut(g->ui);
				} break;
				case MUI_CMD_COPY: {
					_mui_dlge_menu_copy(g->ui);
				} break;
				case MUI_CMD_PASTE: {
					_mui_dlge_menu_paste(g->ui);
				} break;
				case MUI_CMD_DELETE: {
					_mui_dlge_menu_delete(g->ui);
				} break;
				case MUI_CMD_SELECT_ALL: {
					mui_window_t *w = mui_window_front(g->ui);
					if (w && w->uid == MUI_DLGE_EDITOR_WINDOW_UID_BASE)
						mui_dlge_editor_select_all(w);
				} break;
				case MUI_CMD_QUIT: {
					printf("%s Quit\n", __func__);
					g->ui->quit_request = 1;
				}	break;
				case MUI_CMD_TOOLBOX: {
					mui_window_t *p = mui_dlge_get_palette(g->ui);
					if (p)
						mui_window_select(p);
				} break;
				case MUI_CMD_DIALOG_NEW: {
					mui_window_t *w = mui_window_front(g->ui);
					if (!w || (w->uid != MUI_DOCUMENT_WINDOW_UID_BASE))
						break;
					mui_document_t *doc = (mui_document_t*)w;
					mui_dialog_props_open(g->ui, doc, NULL);
				} break;
				case MUI_CMD_DIALOG_PROPS: {
					_mui_dlge_menu_dialog_props(g->ui);
				} break;
				case MUI_CMD_CONTROL_PROPS: {
					mui_window_t *w = mui_window_front(g->ui);
					if (w && w->uid == MUI_DLGE_EDITOR_WINDOW_UID_BASE) {
						uint32_t seq_id = mui_dlge_editor_get_first_selected_seq_id(w);
						if (seq_id != 0) {
							mui_dlge_control_props_open(g->ui, w, seq_id);
						}
					}
				} break;
				case MUI_CMD_DUPLICATE: {
					_mui_dlge_menu_duplicate(g->ui);
				} break;
				case MUI_CMD_DIALOG_TEST: {
					mui_window_t *w = mui_window_front(g->ui);
					if (w && w->uid == MUI_DLGE_EDITOR_WINDOW_UID_BASE) {
						mui_dlge_editor_t *ed = (mui_dlge_editor_t*)w;
						mui_window_t *test_w = mui_dialog_load_from_fdt(g->ui,
								ed->doc->content_blob.data, ed->dialog_name,
								MUI_WINDOW_LAYER_MODAL | MUI_WINDOW_FLAGS_CLOSEBOX, 0);
						if (test_w) {
							c2_rect_t frame = test_w->frame;
							c2_coord_t dx = (g->ui->screen_size.x - c2_rect_width(&frame)) / 2;
							c2_coord_t dy = (g->ui->screen_size.y - c2_rect_height(&frame)) / 2;
							c2_rect_offset(&frame, dx, dy);
							mui_window_set_frame(test_w, frame);
							mui_window_set_action(test_w, _test_dialog_action_cb, NULL);
							test_w->flags.hidden = 0;
							mui_window_select(test_w);
						}
					}
				} break;
				case MUI_CMD_DIALOG_GRID: {
					g_grid_enabled = !g_grid_enabled;
				} break;
				case MUI_CMD_DIALOG_OUTLINES: {
					g_show_outlines = !g_show_outlines;
					mui_window_t *w;
					TAILQ_FOREACH(w, &g->ui->windows, self) {
						if (w->uid == MUI_DLGE_EDITOR_WINDOW_UID_BASE)
							mui_window_inval(w, NULL);
					}
				} break;
				case MUI_CMD_DIALOG_TAB_ORDER: {
					g_show_tab_order = !g_show_tab_order;
					mui_window_t *w;
					TAILQ_FOREACH(w, &g->ui->windows, self) {
						if (w->uid == MUI_DLGE_EDITOR_WINDOW_UID_BASE)
							mui_window_inval(w, NULL);
					}
				} break;

				case MUI_CMD_CONTROL_ALIGN_LEFT:
				case MUI_CMD_CONTROL_ALIGN_RIGHT:
				case MUI_CMD_CONTROL_ALIGN_TOP:
				case MUI_CMD_CONTROL_ALIGN_BOTTOM:
				case MUI_CMD_CONTROL_ALIGN_HCENTER:
				case MUI_CMD_CONTROL_ALIGN_VCENTER:
					mui_dlge_do_control_align(mui_window_front(g->ui), item->uid);
					break;
				case MUI_CMD_CONTROL_ALIGN_LABEL_LEFT:
				case MUI_CMD_CONTROL_ALIGN_LABEL_CENTER:
				case MUI_CMD_CONTROL_ALIGN_LABEL_RIGHT:
				case MUI_CMD_CONTROL_ALIGN_LABEL_TOP:
				case MUI_CMD_CONTROL_ALIGN_LABEL_MIDDLE:
				case MUI_CMD_CONTROL_ALIGN_LABEL_BOTTOM:
					mui_dlge_do_control_label_align(mui_window_front(g->ui), item->uid);
					break;

				case MUI_CMD_CONTROL_BRING_TO_FRONT:
				case MUI_CMD_CONTROL_SEND_TO_BACK: {
					_mui_dlge_menu_control_reorder(g->ui, item);
				} break;

				case MUI_TOOL_NONE:
				case MUI_TOOL_BUTTON:
				case MUI_TOOL_CHECKBOX:
				case MUI_TOOL_RADIO:
				case MUI_TOOL_STATIC_TEXT:
				case MUI_TOOL_GROUPBOX:
				case MUI_TOOL_SEPARATOR:
				case MUI_TOOL_TEXTEDIT:
				case MUI_TOOL_POPUP:
				case MUI_TOOL_SCROLLBAR:
				case MUI_TOOL_LISTBOX: {
					mui_window_t *w = mui_window_get_by_id(g->ui, FCC('d','l','g','p'));
					if (!w) break;
					mui_dlge_palette_set_selected_tool(w, item->uid);
					if (item->uid != MUI_TOOL_NONE) {
						mui_window_t *front_win = mui_window_front(g->ui);
						if (front_win && front_win->uid == MUI_DLGE_EDITOR_WINDOW_UID_BASE) {
							mui_dlge_editor_deselect_all(front_win);
						}
					}
				} break;
				default: {
					mui_window_t *w = mui_window_get_by_id(g->ui, item->uid);
					if (w) {
						mui_window_select(w);
					} else {
						printf("%s menu item %4.4s %s IGNORED\n",
								__func__, (char*)&item->uid, item->title);
					}
				}	break;
			}
		}	break;
		case MUI_MENUBAR_ACTION_CLOSE:
			// this is sent when a menu is closed, even if no item was selected
			break;
		default:
			printf("%s %4.4s IGNORED?\n", __func__, (char*)&what);
			break;
	}

	return 0;
}



static void *
_init(
		struct mui_t * ui,
		struct mui_plug_t * plug,
		mui_drawable_t * pix)
{
	mui_resource_map_t * map = mui_resource_map_init_from_address((void*)_init);
	mui_init_with_map(ui, map);
	ui->screen_size = pix->pix.size;
	asprintf(&ui->pref_directory, "%s/.local/share/mui/dialog_editor", getenv("HOME"));

	cg_ui_t *g = calloc(1, sizeof(*g));
	g->ui = ui;
	printf("%s\n", __func__);
	mui_window_t * mbar = mui_menubar_new(ui);
	mui_window_set_action(mbar, _test_menubar_action, g);

	mui_menubar_add_menu(mbar, FCC('a','p','p','l'), m_color_apple_menu, 2);
	mui_menubar_add_simple(mbar, "File",
								FCC('f','i','l','e'),
								m_file_menu);
	mui_menubar_add_simple(mbar, "Edit",
								FCC('e','d','i','t'),
								m_edit_menu);
	mui_menubar_add_simple(mbar, "Dialog",
								FCC('d','i','a','l'),
								m_dialog_menu);
	mui_menubar_add_simple(mbar, "Control",
								FCC('c','t','r','l'),
								m_control_menu);
	mui_menubar_add_simple(mbar, "Windows",
								FCC('w','i','n','d'),
								m_windows_menu);
	mui_dlge_get_palette(ui);

	return g;
}

static void
_dispose(
		void *_ui)
{
	cg_ui_t *ui = _ui;
	printf("%s\n", __func__);
	mui_dispose(ui->ui);
	free(ui);
}

static int
_draw(
		struct mui_t *ui,
		void *param,
		mui_drawable_t *dr,
		uint16_t all)
{
	mui_draw(ui, dr, all);
	return 1;
}

static int
_event(
		struct mui_t *ui,
		void *param,
		mui_event_t *event)
{
	mui_handle_event(ui, event);
	return 0;
}

const mui_plug_t mui_plug = {
	.params.suggested_width = 1400,
	.params.suggested_height = 900,
	.name 		= "MUI Dialog Editor",
	.init 		= _init,
	.dispose 	= _dispose,
	.draw 		= _draw,
	.event 		= _event,
};
