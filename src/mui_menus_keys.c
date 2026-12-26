/*
 * mui_menus_keys.c : Menu keyboard event handling
 *
 * Copyright (C) 2024 Michel Pollet <buserror@gmail.com>
 *
 * SPDX-License-Identifier: MIT
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mui.h"
#include "mui_priv.h"
#include "mui_menus_priv.h"
#include "mui/mui_control_group.h"

#ifndef D
#define D(_x) // _x
#endif

mui_control_t*
_mui_menu_find_next_item(
	mui_menu_t * menu,
	mui_control_t * current,
	int delta)
{
	if (!menu)
		return NULL;
	mui_control_t * c = current;
	if (c) {
		c = delta > 0 ? mui_controls_next(c, MUI_CONTROLS_ALL) :
						mui_controls_prev(c, MUI_CONTROLS_ALL);
	} else {
		c = delta > 0 ? mui_controls_first(&menu->win.controls, MUI_CONTROLS_ALL) :
						mui_controls_last(&menu->win.controls, MUI_CONTROLS_ALL);
	}
	while (c) {
		if ((c->type == MUI_CONTROL_MENUITEM || c->type == MUI_CONTROL_SUBMENUITEM) &&
				mui_control_get_state(c) != MUI_CONTROL_STATE_DISABLED &&
				strcmp(c->title, "-"))
			return c;
		c = delta > 0 ? mui_controls_next(c, MUI_CONTROLS_ALL) :
						mui_controls_prev(c, MUI_CONTROLS_ALL);
	}
	return NULL;
}

mui_control_t*
_mui_menubar_find_next_title(
	mui_menubar_t * mbar,
	mui_control_t * current,
	int delta)
{
	if (!mbar)
		return NULL;
	mui_control_t * c = current;
	if (c) {
		c = delta > 0 ? mui_controls_next(c, MUI_CONTROLS_ALL) :
						mui_controls_prev(c, MUI_CONTROLS_ALL);
	} else {
		c = delta > 0 ? mui_controls_first(&mbar->win.controls, MUI_CONTROLS_ALL) :
						mui_controls_last(&mbar->win.controls, MUI_CONTROLS_ALL);
	}
	while (c) {
		if (c->type == MUI_CONTROL_MENUTITLE &&
				mui_control_get_state(c) != MUI_CONTROL_STATE_DISABLED)
			return c;
		c = delta > 0 ? mui_controls_next(c, MUI_CONTROLS_ALL) :
						mui_controls_prev(c, MUI_CONTROLS_ALL);
	}
	return NULL;
}

bool
mui_menu_handle_keynav(
	mui_menu_t * menu,
	mui_event_t *ev)
{
	if (ev->type != MUI_EVENT_KEYDOWN)
		return false;

	mui_menubar_t * mbar = menu->menubar.window ?
					(mui_menubar_t*)menu->menubar.window : NULL;
	mui_control_t * sel = menu->highlighted.control;
	mui_menu_t * parent_menu = menu->parent_menu.window ?
						(mui_menu_t *)menu->parent_menu.window : NULL;

	switch (ev->key.key) {
		case MUI_KEY_ESCAPE:
			if (mbar)
				_mui_menubar_close_menu(mbar);
			else
				mui_menu_close(&menu->win);
			return true;

		case MUI_KEY_UP:
		case MUI_KEY_DOWN: {
			int delta = ev->key.key == MUI_KEY_DOWN ? 1 : -1;
			mui_control_t * next = _mui_menu_find_next_item(menu, sel, delta);
			if (!next) // wrap around
				next = _mui_menu_find_next_item(menu, NULL, delta > 0 ? 1 : -1);
			if (next)
				_mui_menu_handle_hover(menu, next, false);
			return true;
		}
		case MUI_KEY_RETURN:
			if (sel && sel->type != MUI_CONTROL_SUBMENUITEM) {
				if (mbar)
					mbar->delayed_closing = true;
				menu->timer_call_count = 0;
				mui_timer_register(menu->win.ui, mui_menu_close_timer_cb, menu,
						MUI_MENU_CLOSE_BLINK_DELAY);
				return true;
			}
			if (sel && sel->type == MUI_CONTROL_SUBMENUITEM)
				goto key_right;
			break;

		case MUI_KEY_RIGHT: {
		key_right:
			if (sel && sel->type == MUI_CONTROL_SUBMENUITEM) {
				_mui_menu_handle_hover(menu, sel, true); // This opens it
				mui_menu_control_t * sub_item = (mui_menu_control_t *)sel;
				if (sub_item->menu_window.window) {
					mui_menu_t * sub_menu = (mui_menu_t*)sub_item->menu_window.window;
					mui_control_t * first = _mui_menu_find_next_item(sub_menu, NULL, 1);
					if (first)
						_mui_menu_handle_hover(sub_menu, first, false);
				}
				return true;
			}
			// if no submenu, or not on a submenu item, switch to next menu
			if (mbar) {
				mui_control_t * current = mbar->selected_title.control;
				if (current) {
					mui_control_t * next = _mui_menubar_find_next_title(mbar, current, 1);
					if (next) {
						_mui_menubar_close_menu(mbar);
						mui_menubar_open(mbar->win.ui, next);
					}
				}
				return true;
			}
			break;
		}
		case MUI_KEY_LEFT: {
			if (mbar) {
				// is this a submenu?
				if (parent_menu) {
					// find which control this submenu is
					mui_control_t * parent_item = parent_menu->sub.control;
					_mui_menu_close_submenu(parent_menu);
					if (parent_item)
						_mui_menu_handle_hover(parent_menu, parent_item, false);
					return true;
				}
				// Not in a submenu, switch to previous menu
				mui_control_t * current = mbar->selected_title.control;
				if (current) {
					mui_control_t * next = _mui_menubar_find_next_title(mbar, current, -1);
					if (next) {
						_mui_menubar_close_menu(mbar);
						mui_menubar_open(mbar->win.ui, next);
					}
				}
				return true;
			}
			break; // not a menubar menu
		}
	}
	return false;
}

bool
mui_menubar_handle_keynav(
	mui_menubar_t * mbar,
	mui_event_t *ev )
{
	if (ev->type != MUI_EVENT_KEYDOWN)
		return false;

	mui_control_t * current_title = mbar->selected_title.control;
	switch (ev->key.key) {
		case MUI_KEY_ESCAPE:
			if (current_title) {
				_mui_menubar_close_menu(mbar);
				return true;
			}
			break;
		case MUI_KEY_LEFT:
		case MUI_KEY_RIGHT: {
			if (!current_title)
				break;
			int delta = ev->key.key == MUI_KEY_RIGHT ? 1 : -1;
			mui_control_t * next = _mui_menubar_find_next_title(
					mbar, current_title, delta);
			if (next) {
				_mui_menubar_close_menu(mbar);
				mui_menubar_open(mbar->win.ui, next);
			}
			return true;
		}
		case MUI_KEY_DOWN: {
			if (!current_title)
				break;
			mui_menu_control_t * title = (mui_menu_control_t *)current_title;
			if (title->menu_window.window) {
				mui_menu_t * menu = (mui_menu_t *)title->menu_window.window;
				mui_control_t * next_item = _mui_menu_find_next_item(
							menu, NULL, 1);
				if (next_item) {
					_mui_menu_handle_hover(menu, next_item, false);
					return true;
				}
			}
			break;
		}
	}
	return false;
}

/*
 * Look into a menu item list for a key_equ match -- also handle
 * recursive submenus, return true the match itself, if found
 */
mui_menu_item_t *
mui_menu_handle_keydown(
	mui_menu_item_t * items,
	mui_event_t *ev )
{
//	D(printf("%s\n", __func__);)
	for (int ii = 0; items[ii].title; ii++) {
		mui_menu_item_t * item = &items[ii];
		if (item->submenu) {
			mui_menu_item_t * sub = mui_menu_handle_keydown(item->submenu, ev);
			if (sub)
				return sub;
			continue;
		}
		if (!item->key_equ.value)
			continue;
		if (mui_event_match_key(ev, item->key_equ)) {
		//	printf("%s KEY MATCH %s\n", __func__, item->title);
			return item;
		}
	}
	return NULL;
}

bool
mui_menubar_handle_keydown(
	mui_menubar_t * mbar,
	mui_event_t *ev )
{
	// iterate all the menus, check any with a key_equ that is
	// non-zero, if would, highlight that menu (temporarily)
	// and call the action function witht that menu item. score!
	mui_window_t * win = &mbar->win;
	mui_control_t * c = mui_controls_first(&win->controls, MUI_CONTROLS_ALL);
	for (; c; c = mui_controls_next(c, MUI_CONTROLS_ALL)) {
		if (c->type != MUI_CONTROL_MENUTITLE)
			continue;
		mui_menu_control_t * title = (mui_menu_control_t*)c;
	//	printf("%s title %s\n", __func__, c->title);
		mui_menu_item_t * item = mui_menu_handle_keydown(
										title->menu.e, ev);
		if (item) {
		//	printf("%s KEY MATCH %s\n", __func__, item->title);
			mui_window_action(&mbar->win,
						MUI_MENUBAR_ACTION_PREPARE, title->menu.e);
			if (item->disabled)
				return true;
			mui_control_set_state(c, MUI_CONTROL_STATE_CLICKED);
			mui_window_action(&mbar->win,
						MUI_MENUBAR_ACTION_SELECT, item);
			mui_timer_register(win->ui, mui_menubar_unhighlight_cb, mbar,
					MUI_MENU_CLOSE_BLINK_DELAY);
			return true;
		}
	}
	return false;
}
