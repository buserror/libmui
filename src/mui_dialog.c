/*
 * mui_dialog.c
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

#include "mui.h"
#include "mui_priv.h"
#include "mui/mui_dialog.h"
#include "libfdt.h"
#include "c2_geometry.h"

static const char *
_mui_fdt_get_string(
		const void *fdt,
		int node_offset,
		const char *name,
		char *fallback_buf,
		int fallback_len)
{
	int len;
	const char *val = fdt_getprop(fdt, node_offset, name, &len);
	if (!val)
		return NULL;
	if (len > 0 && val[len-1] == '\0')
		return val;
	if (len > 0 && len < fallback_len) {
		memcpy(fallback_buf, val, len);
		fallback_buf[len] = '\0';
		return fallback_buf;
	}
	return val;
}

int
mui_dialog_populate_controls(
		mui_window_t *win,
		const void *fdt,
		int controls_node_offset,
		mui_dialog_control_cb control_cb,
		void *cb_param)
{
	if (controls_node_offset < 0)
		return 0;

	int sub_off;
	fdt_for_each_subnode(sub_off, fdt, controls_node_offset) {
		int len;
		const char *compat = fdt_getprop(fdt, sub_off, "compatible", &len);
		if (!compat) continue;

		const fdt32_t *bounds_p = fdt_getprop(fdt, sub_off, "bounds", &len);
		c2_rect_t frame;
		if (bounds_p && len == sizeof(uint32_t) * 4) {
			frame = C2_RECT_WH(
				fdt32_to_cpu(bounds_p[0]),
				fdt32_to_cpu(bounds_p[1]),
				fdt32_to_cpu(bounds_p[2]),
				fdt32_to_cpu(bounds_p[3]));
		} else {
			// backward compatibility
			const fdt32_t *x_p = fdt_getprop(fdt, sub_off, "x", &len);
			const fdt32_t *y_p = fdt_getprop(fdt, sub_off, "y", &len);
			const fdt32_t *w_p = fdt_getprop(fdt, sub_off, "width", &len);
			const fdt32_t *h_p = fdt_getprop(fdt, sub_off, "height", &len);
			frame = C2_RECT_WH(
					x_p ? fdt32_to_cpu(*x_p) : 0, y_p ? fdt32_to_cpu(*y_p) : 0,
					w_p ? fdt32_to_cpu(*w_p) : 10, h_p ? fdt32_to_cpu(*h_p) : 10);
		}
		char l_buf[256];
		const char *label = _mui_fdt_get_string(fdt, sub_off, "label", l_buf, sizeof(l_buf));
		const fdt32_t *flags_p = fdt_getprop(fdt, sub_off, "flags", &len);
		uint32_t flags = flags_p ? fdt32_to_cpu(*flags_p) : 0;
		c2_rect_normalize(&frame);
		mui_control_t *new_c = NULL;
		if (strcmp(compat, "mui,button") == 0) {
			const fdt32_t *style_p = fdt_getprop(fdt, sub_off, "style", &len);
			uint8_t style = style_p ? fdt32_to_cpu(*style_p) : MUI_BUTTON_STYLE_NORMAL;
			const void *def_p = fdt_getprop(fdt, sub_off, "default", &len);
			if (def_p)
				style = MUI_BUTTON_STYLE_DEFAULT;
			new_c = mui_button_new(win, frame, style, label, 0);
		} else if (strcmp(compat, "mui,label") == 0) {
			new_c = mui_textbox_new(win, frame, label, NULL, flags);
		} else if (strcmp(compat, "mui,groupbox") == 0) {
			new_c = mui_groupbox_new(win, frame, label, flags);
		} else if (strcmp(compat, "mui,separator") == 0) {
			new_c = mui_separator_new(win, frame, flags);
		} else if (strcmp(compat, "mui,textedit") == 0) {
			new_c = mui_textedit_control_new(win, frame, MUI_CONTROL_TEXTBOX_FRAME);
			if (label)
				mui_textedit_set_text(new_c, label);
		} else if (strcmp(compat, "mui,popupmenu") == 0) {
			new_c = mui_popupmenu_new(win, frame, label, 0, MUI_TEXT_ALIGN_LEFT);
			// items will be loaded later
		} else if (strcmp(compat, "mui,scrollbar-h") == 0 ||
					strcmp(compat, "mui,scrollbar-v") == 0) {
			new_c = mui_scrollbar_new(win, frame, 0, 0, 0);
		} else if (strcmp(compat, "mui,listbox") == 0) {
			new_c = mui_listbox_new(win, frame, 0);
			// TODO load items from FDT
			mui_listbox_prepare(new_c);
		}
		if (new_c) {
			const char *id = fdt_getprop(fdt, sub_off, "id", &len);
			if (id && len > 0) {
				char id_copy[5] = {};
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wstringop-truncation"
				strncpy(id_copy, id, 4);
#pragma GCC diagnostic pop
				new_c->uid = FCC(id_copy[0], id_copy[1], id_copy[2], id_copy[3]);
			}
			if (fdt_getprop(fdt, sub_off, "disabled", &len))
				mui_control_set_state(new_c, MUI_CONTROL_STATE_DISABLED);

			const fdt32_t *key_equ_p = fdt_getprop(fdt, sub_off, "key_equ", &len);
			if (key_equ_p)
				new_c->key_equ.value = fdt32_to_cpu(*key_equ_p);

			const fdt32_t *uid_mask_p = fdt_getprop(fdt, sub_off, "uid_mask", &len);
			if (uid_mask_p)
				new_c->uid_mask = fdt32_to_cpu(*uid_mask_p);

			char f_buf[256];
			const char *font_name = _mui_fdt_get_string(fdt, sub_off, "font", f_buf, sizeof(f_buf));
			if (font_name)
				mui_control_set_font(new_c, mui_font_find(win->ui, font_name, flags));

			if (strcmp(compat, "mui,popupmenu") == 0) {
				mui_menu_items_t *items = mui_popupmenu_get_items(new_c);
				int items_node = fdt_subnode_offset(fdt, sub_off, "items");
				if (items_node >= 0) {
					int item_off;
					fdt_for_each_subnode(item_off, fdt, items_node) {
						mui_menu_item_t item = {};
						int item_len;
						char t_buf[256];
						const char *title = _mui_fdt_get_string(fdt, item_off, "title", t_buf, sizeof(t_buf));
						if (title)
							item.title = (char*)title;
						const char *id_str = fdt_getprop(fdt, item_off, "id", &item_len);
						if (id_str && item_len >= 4)
							item.uid = FCC(id_str[0], id_str[1], id_str[2], id_str[3]);
						const fdt32_t *item_key_equ_p = fdt_getprop(fdt, item_off, "key_equ", &item_len);
						if (item_key_equ_p)
							item.key_equ.value = fdt32_to_cpu(*item_key_equ_p);
						char m_buf[16], i_buf[16], k_buf[32];
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wstringop-truncation"
						const char *mark = _mui_fdt_get_string(fdt, item_off, "mark", m_buf, sizeof(m_buf));
						if (mark) strncpy(item.mark, mark, sizeof(item.mark)-1);
						const char *icon = _mui_fdt_get_string(fdt, item_off, "icon", i_buf, sizeof(i_buf));
						if (icon) strncpy(item.icon, icon, sizeof(item.icon)-1);
						const char *kcombo = _mui_fdt_get_string(fdt, item_off, "kcombo", k_buf, sizeof(k_buf));
						if (kcombo) strncpy(item.kcombo, kcombo, sizeof(item.kcombo)-1);
#pragma GCC diagnostic pop
						if (fdt_getprop(fdt, item_off, "disabled", &item_len))
							item.disabled = 1;
						mui_menu_items_push(items, item);
					}
				}
				mui_menu_items_push(items, (mui_menu_item_t){}); // NULL terminator
				mui_popupmenu_prepare(new_c);
			}

			if (control_cb)
				control_cb(new_c, sub_off, cb_param);
		}
	}
	return 0;
}

mui_window_t *
mui_dialog_load_from_fdt(
		mui_t *			ui,
		const void *	fdt,
		const char *	name,
		uint32_t 		flags,
		uint32_t 		instance_size)
{
	if (!fdt)
		return NULL;
	char *path;
	asprintf(&path, "/dialog/%s", name);
	int node_off = fdt_path_offset(fdt, path);
	free(path);

	if (node_off < 0) {
		fprintf(stderr, "mui: dialog '%s' not found\n", name);
		return NULL;
	}

	int len;
	const char *title = fdt_getprop(fdt, node_off, "label", &len);
	c2_rect_t frame;
	const fdt32_t *bounds_p = fdt_getprop(fdt, node_off, "bounds", &len);
	if (bounds_p && len == sizeof(uint32_t) * 4) {
		// we use 0,0 for dialog origin as it's positioned later
		frame = C2_RECT_WH(0, 0,
			fdt32_to_cpu(bounds_p[2]),
			fdt32_to_cpu(bounds_p[3]));
	} else {
		const fdt32_t *width_p = fdt_getprop(fdt, node_off, "width", &len);
		const fdt32_t *height_p = fdt_getprop(fdt, node_off, "height", &len);
		frame = C2_RECT_WH(0, 0,
				width_p ? fdt32_to_cpu(*width_p) : 100,
				height_p ? fdt32_to_cpu(*height_p) : 100);
	}

	uint32_t layer_flags = flags;
	if (!(layer_flags & MUI_WINDOW_LAYER_MASK)) { // if flags doesn't specify a layer
		const fdt32_t *modal_p = fdt_getprop(fdt, node_off, "modal", &len);
		if (modal_p && fdt32_to_cpu(*modal_p)) {
			layer_flags |= MUI_WINDOW_LAYER_MODAL;
		} else {
			layer_flags |= MUI_WINDOW_LAYER_NORMAL;
		}
	}

	mui_window_t *w = mui_window_create(ui, frame, NULL,
				layer_flags, title, instance_size);
	w->flags.hidden = 1;

	int controls_node = fdt_subnode_offset(fdt, node_off, "controls");
	if (controls_node >= 0)
		mui_dialog_populate_controls(w, fdt, controls_node, NULL, NULL);

	return w;
}

mui_window_t *
mui_dialog_load(
		mui_t *			ui,
		const char *	name,
		uint32_t 		flags,
		uint32_t 		instance_size)
{
	mui_resource_file_t *res = mui_get_resource(ui);
	if (!res) {
		fprintf(stderr, "mui: no resource file loaded\n");
		return NULL;
	}
	const void *fdt = mui_resource_get_fdt(res);
	return mui_dialog_load_from_fdt(ui, fdt, name, flags, instance_size);
}

void *
mui_dialog_save_to_fdt(
		struct mui_window_t *win,
		const char *dialog_name,
		size_t *size_p)
{
	// A bit arbitrary, we can resize if needed
	size_t fdt_size = 131072;
	void *fdt = malloc(fdt_size);
	int err = fdt_create_empty_tree(fdt, fdt_size);
	if (err) {
		free(fdt);
		return NULL;
	}

	int dialogs_node = fdt_add_subnode(fdt, 0, "dialog");
	if (dialogs_node < 0) goto error;

	int dialog_node = fdt_add_subnode(fdt, dialogs_node, dialog_name);
	if (dialog_node < 0) goto error;

	fdt_setprop_string(fdt, dialog_node, "compatible", "mui,dialog");
	if (win->title)
		fdt_setprop_string(fdt, dialog_node, "label", win->title);
	fdt32_t bounds[4] = {
		cpu_to_fdt32(0),
		cpu_to_fdt32(0),
		cpu_to_fdt32(c2_rect_width(&win->frame)),
		cpu_to_fdt32(c2_rect_height(&win->frame)),
	};
	fdt_setprop(fdt, dialog_node, "bounds", bounds, sizeof(bounds));
	if (win->flags.layer == MUI_WINDOW_LAYER_MODAL)
		fdt_setprop_u32(fdt, dialog_node, "modal", 1);

	int controls_node = fdt_add_subnode(fdt, dialog_node, "controls");
	if (controls_node < 0) goto error;

	mui_control_t *c = mui_controls_first(&win->controls, MUI_CONTROLS_ALL);
	while (c) {
		mui_cdef_serialize_t s = {};
		if (!c->cdef || !c->cdef(c, MUI_CDEF_GET_DESC, &s.desc)) {
			c = mui_controls_next(c, MUI_CONTROLS_ALL);
			continue;
		}

		const char *base_name = strrchr(s.desc.compatible, ',');
		if (base_name)
			base_name++;
		else
			base_name = s.desc.compatible;

		int addr = 1;
		char node_name[128];
		while (1) {
			bool used = false;
			int sub_off;
			fdt_for_each_subnode(sub_off, fdt, controls_node) {
				const char *name = fdt_get_name(fdt, sub_off, NULL);
				const char *at = strrchr(name, '@');
				if (at) {
					int existing_addr = strtol(at + 1, NULL, 10);
					if (existing_addr == addr) {
						used = true;
						break;
					}
				}
			}
			if (!used)
				break;
			addr++;
		}
		snprintf(node_name, sizeof(node_name), "%s@%d", base_name, addr);

		int node_offset = fdt_add_subnode(fdt, controls_node, node_name);
		if (node_offset < 0) {
			// for now, just fail. Resizing in the middle is too complex.
			fprintf(stderr, "mui: fdt blob too small during serialization\n");
			goto error;
		}
		s.fdt = fdt;
		s.node_offset = node_offset;

		c->cdef(c, MUI_CDEF_SERIALIZE, &s);

		c = mui_controls_next(c, MUI_CONTROLS_ALL);
	}

	fdt_pack(fdt);
	if (size_p)
		*size_p = fdt_totalsize(fdt);
	return fdt;
error:
	free(fdt);
	if (size_p) *size_p = 0;
	return NULL;
}

static void _fdt_to_dts_recursive(const void *fdt, int offset, FILE *f, int indent);

char *
mui_dialog_save_to_dts(
		struct mui_window_t *win,
		const char *dialog_name)
{
	size_t fdt_size;
	void *fdt = mui_dialog_save_to_fdt(win, dialog_name, &fdt_size);
	if (!fdt)
		return NULL;

	char *dts_str = NULL;
	size_t dts_size = 0;
	FILE *f = open_memstream(&dts_str, &dts_size);
	if (!f) {
		free(fdt);
		return NULL;
	}

	fprintf(f, "/dts-v1/;\n\n");
	_fdt_to_dts_recursive(fdt, 0, f, 0);

	fclose(f);
	free(fdt);

	return dts_str;
}

static void
_fdt_to_dts_recursive( //
	const void *fdt,
	int			offset,
	FILE	   *f,
	int			indent)
{
	const char *name = fdt_get_name(fdt, offset, NULL);
	fprintf(f, "%*s%s {\n", indent, "", (offset == 0) ? "/" : (name ? name : ""));

	int prop_off;
	bool has_properties = fdt_first_property_offset(fdt, offset) >= 0;
	fdt_for_each_property_offset(prop_off, fdt, offset) {
		int len;
		const char *prop_name;
		const void *val = fdt_getprop_by_offset(fdt, prop_off, &prop_name, &len);
		fprintf(f, "%*s%s", indent + 4, "", prop_name);
		if (len == 0) {
			fprintf(f, ";\n");
		} else {
			// check for string
			bool is_string = true;
			if (len > 0 && ((char*)val)[len-1] == '\0') {
				for (int i=0; i<len-1; i++) {
					unsigned char c = ((unsigned char*)val)[i];
					if (!isprint(c) && !isspace(c) && c < 128) {
						is_string = false;
						break;
					}
				}
			} else {
				is_string = false;
			}
			if (is_string) {
				fprintf(f, " = \"%s\";\n", (const char *)val);
			} else if (len == 4) {
				fprintf(f, " = <%u>;\n", fdt32_to_cpu(*(fdt32_t*)val));
			} else {
				fprintf(f, " = [");
				for (int i=0; i<len; i++)
					fprintf(f, "%02x%s", ((uint8_t*)val)[i], i < len - 1 ? " " : "");
				fprintf(f, "];\n");
			}
		}
	}

	if (has_properties && fdt_first_subnode(fdt, offset) >= 0)
		fprintf(f, "\n");
	int sub_off;
	fdt_for_each_subnode(sub_off, fdt, offset) {
		_fdt_to_dts_recursive(fdt, sub_off, f, indent + 4);
	}

	fprintf(f, "%*s};\n", indent, "");
}
