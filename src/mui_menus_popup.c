/*
 * mui_menus_popup.c : Popup menu implementation (control def, actions, helpers)
 *
 * Copyright (C) 2024 Michel Pollet <buserror@gmail.com>
 *
 * SPDX-License-Identifier: MIT
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h> // For strcmp

#include "mui.h"
#include "mui_priv.h"
#include "mui_menus_priv.h"
#include "cg.h" // For drawing
#include "mui/mui_control_group.h"

#ifndef D
#define D(_x) // _x
#endif

int
mui_popupmenu_action_cb(
		mui_window_t *	win,
		void * 			cb_param,
		uint32_t 		what,
		void * 			param)	// popup control here
{
	mui_menu_control_t * pop = cb_param;
	D(printf("%s %4.4s\n", __func__, (char*)&what);)
	switch (what) {
		case MUI_MENU_ACTION_SELECT: {
			mui_menu_item_t * item = param;
			pop->item.control.value = item->index;
			mui_control_inval(&pop->item.control);
			mui_control_action(&pop->item.control,
						MUI_CONTROL_ACTION_VALUE_CHANGED, NULL);
		}	break;
		case MUI_WINDOW_ACTION_CLOSE: {
			mui_control_set_state(&pop->item.control, 0);
		}	break;
	}
	return 0;
}

bool
mui_popupmenu_handle_mouse(
		mui_menu_control_t * pop,
		mui_event_t * ev )
{
	mui_control_t * c = &pop->item.control;
	switch (ev->type) {
		case MUI_EVENT_BUTTONUP: {
			if (pop->menu_window.window)
				break;
			mui_control_set_state(c, 0);
		}	break;
		case MUI_EVENT_BUTTONDOWN: {
			if (pop->menu_window.window) {
				mui_menu_close(pop->menu_window.window);
				mui_window_deref(&pop->menu_window);
				return true;
			}
			mui_control_set_state(c, MUI_CONTROL_STATE_CLICKED);
			if (!pop->menu_window.window && pop->menu.e) {
				c2_pt_t loc = pop->menu_frame.tl;
				c2_pt_offset(&loc, c->win->content.l, c->win->content.t);
				if (c->type == MUI_CONTROL_POPUP)
					c2_pt_offset(&loc, 0, -pop->menu.e[c->value].location);
				else if (c->type == MUI_CONTROL_POPUP_MARK)
					c2_pt_offset(&loc, 0, c2_rect_height(&c->frame));
				mui_window_t *new = _mui_menu_create(
						c->win->ui, NULL, NULL, loc,
						pop->menu.e);
				// override the default style to make it specific to a popup
				new->flags.style = MUI_MENU_STYLE_POPUP;
				mui_window_ref(&pop->menu_window, new,
						FCC('m','e','n','u'));
				mui_window_set_action(pop->menu_window.window,
						mui_popupmenu_action_cb, pop);
				// pass the mousedown to the new popup
		//		mui_window_handle_mouse(pop->menu_window, ev);
			}
			mui_control_inval(c);
		}	break;
		default:
			break;
	}
	return true;
}

bool
mui_cdef_popup(
		struct mui_control_t * 	c,
		uint8_t 				what,
		void * 					param)
{
	switch (what) {
		case MUI_CDEF_GET_DESC: {
			mui_cdef_default(c, what, param);
			mui_cdef_desc_t *desc = param;
			switch (c->type) {
				case MUI_CONTROL_POPUP:
				case MUI_CONTROL_POPUP_MARK:
					strcpy(desc->compatible, "mui,popupmenu");
					break;
				case MUI_CONTROL_MENUTITLE:
					strcpy(desc->compatible, "mui,menutitle");
					break;
				case MUI_CONTROL_MENUITEM:
					strcpy(desc->compatible, "mui,menuitem");
					break;
				case MUI_CONTROL_SUBMENUITEM:
					strcpy(desc->compatible, "mui,submenuitem");
					break;
			}
			return true;
		}
		case MUI_CDEF_SERIALIZE: {
			mui_cdef_default(c, what, param);
			mui_cdef_serialize_t *s = param;
			if (c->style != 0) {
				fdt_setprop_u32(s->fdt, s->node_offset, "style", c->style);
			}
			mui_menu_control_t *pop = (mui_menu_control_t*)c;
			if (pop->menu.count > 0) {
				int items_node = fdt_add_subnode(s->fdt, s->node_offset, "items");
				if (items_node >= 0) {
					for (int i = pop->menu.count - 1; i >= 0; i--) {
						mui_menu_item_t *item = &pop->menu.e[i];
						if (!item->title && !item->uid) continue; // End marker
						char node_name[32];
						snprintf(node_name, sizeof(node_name), "item@%d", i);
						int item_node = fdt_add_subnode(s->fdt, items_node, node_name);
						if (item_node >= 0) {
							if (item->title)
								fdt_setprop_string(s->fdt, item_node, "title", item->title);
							if (item->uid) {
								char id_str[5];
								snprintf(id_str, sizeof(id_str), "%4.4s", (char*)&item->uid);
								fdt_setprop_string(s->fdt, item_node, "id", id_str);
							}
							if (item->key_equ.value)
								fdt_setprop_u32(s->fdt, item_node, "key_equ", item->key_equ.value);
							if (item->mark[0])
								fdt_setprop_string(s->fdt, item_node, "mark", item->mark);
							if (item->icon[0])
								fdt_setprop_string(s->fdt, item_node, "icon", item->icon);
							if (item->kcombo[0])
								fdt_setprop_string(s->fdt, item_node, "kcombo", item->kcombo);
							if (item->disabled)
								fdt_setprop(s->fdt, item_node, "disabled", NULL, 0);
						}
					}
				}
			}
			return true;
		}
		case MUI_CDEF_INIT: {
		}	break;
		case MUI_CDEF_DISPOSE:
			switch (c->type) {
				case MUI_CONTROL_POPUP:
				case MUI_CONTROL_POPUP_MARK:
				case MUI_CONTROL_MENUTITLE: {
					mui_menu_control_t *pop = (mui_menu_control_t*)c;
					if (pop->menu_window.window) {
						mui_menu_close(pop->menu_window.window);
						mui_window_deref(&pop->menu_window);
					}
					mui_menu_items_clear(&pop->menu);
					if (!pop->menu.read_only)
						mui_menu_items_free(&pop->menu);
					if (pop->item.color_icon)
						mui_drawable_dispose(pop->item.color_icon);
				}	break;
				case MUI_CONTROL_MENUITEM:
				case MUI_CONTROL_SUBMENUITEM: {
					mui_menuitem_control_t *mic = (mui_menuitem_control_t*)c;
					if (mic->color_icon)
						mui_drawable_dispose(mic->color_icon);
				}	break;
			}
			break;
		case MUI_CDEF_DRAW: {
			mui_drawable_t * dr = param;
			switch (c->type) {
				case MUI_CONTROL_POPUP:
					mui_popuptitle_draw(c->win, c, dr);
					break;
				case MUI_CONTROL_POPUP_MARK:
					mui_popupmark_draw(c->win, c, dr);
					break;
				case MUI_CONTROL_MENUTITLE:
					mui_menutitle_draw(c->win, c, dr);
					break;
				case MUI_CONTROL_MENUITEM:
				case MUI_CONTROL_SUBMENUITEM:
					mui_menuitem_draw(c->win, c, dr);
					break;
			}
		}	break;
		case MUI_CDEF_EVENT: {
			mui_event_t *ev = param;
		//	printf("%s event %d\n", __func__, ev->type);
			switch (ev->type) {
				case MUI_EVENT_BUTTONUP:
				case MUI_EVENT_DRAG:
				case MUI_EVENT_BUTTONDOWN: {
					switch (c->type) {
						case MUI_CONTROL_POPUP_MARK:
						case MUI_CONTROL_POPUP: {
							mui_menu_control_t *pop = (mui_menu_control_t*)c;
							return mui_popupmenu_handle_mouse(pop, ev);
						}	break;
						case MUI_CONTROL_MENUTITLE:
					//		mui_menutitle_draw(c->win, c, dr);
							break;
					}
				}	break;
				default:
					break;
			}
		}	break;
	}
	return false;
}

mui_control_t *
mui_popupmenu_new(
	mui_window_t *	win,
	c2_rect_t 		frame,
	const char * 	title,
	uint32_t 		uid,
	uint32_t		flags )
{
	int kind = MUI_CONTROL_POPUP;
	if (!title || !strcmp(title, MUI_GLYPH_POPMARK))
		kind = MUI_CONTROL_POPUP_MARK;
	mui_control_t *c =  mui_control_new(
				win, kind, mui_cdef_popup,
				frame, title, uid, sizeof(mui_menu_control_t));
	c->style = flags;
	return c;
}

mui_menu_items_t *
mui_popupmenu_get_items(
		mui_control_t * c)
{
	if (!c)
		return NULL;
	if (c->type != MUI_CONTROL_POPUP &&
				c->type != MUI_CONTROL_POPUP_MARK &&
				c->type != MUI_CONTROL_MENUTITLE ) {
		D(printf("%s: not a popup or menutitle\n", __func__);)
		return NULL;
	}
	mui_menu_control_t *pop = (mui_menu_control_t*)c;
	return &pop->menu;
}

void
mui_popupmenu_prepare(
		mui_control_t * c)
{
	mui_menu_control_t *pop = (mui_menu_control_t*)c;
	c2_rect_t frame = mui_menu_get_enclosing_rect(c->win->ui, pop->menu.e);
//	pop->menu_frame = frame;
	c2_rect_offset(&frame, c->frame.l, c->frame.t);
	switch (c->type) {
		case MUI_CONTROL_POPUP:
			frame.r +=  32; // add the popup symbol width
			break;
		case MUI_CONTROL_POPUP_MARK:
			// little tweak so the popup appears over the bottom border of button
			c2_rect_offset(&frame, 0, -2);
			break;
	}
	if (c->style & MUI_TEXT_ALIGN_CENTER) {
		if (c2_rect_width(&frame) < c2_rect_width(&c->frame)) {
			c2_rect_offset(&frame, (c2_rect_width(&c->frame) / 2) -
									(c2_rect_width(&frame) / 2), 0);
		}
	} else if (c->style & MUI_TEXT_ALIGN_RIGHT) {
		c2_rect_offset(&frame, c2_rect_width(&c->frame) - c2_rect_width(&frame), 0);
	} else if (c->style & MUI_TEXT_ALIGN_FULL) {
		frame.l = c->frame.l;
		frame.r = c->frame.r;
	}
	pop->menu_frame = frame;
	if (pop->menu.count == 0)
		c->value = 0;
	else if (c->value >= pop->menu.count)
		c->value = pop->menu.count - 1;
	mui_control_inval(c);
}
