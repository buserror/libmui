/*
 * mui_menus_mouse.c : Menu mouse event handling
 *
 * Copyright (C) 2024 Michel Pollet <buserror@gmail.com>
 *
 * SPDX-License-Identifier: MIT
 */
#include <stdio.h>
#include <stdlib.h>

#include "mui.h"
#include "mui_priv.h"
#include "mui_menus_priv.h"
#include "mui/mui_control_group.h"

#ifndef D
#define D(_x) // _x
#endif

void
_mui_menu_handle_hover(
		mui_menu_t * menu,
		mui_control_t * c,
		bool open_submenu)
{
	mui_window_t * win = &menu->win;

	if (c && mui_control_get_state(c) != MUI_CONTROL_STATE_DISABLED) {
		if (menu->sub.control && c != menu->sub.control)
			_mui_menu_close_submenu(menu);
		if (menu->highlighted.control &&
					c != menu->highlighted.control)
			mui_control_set_state(menu->highlighted.control, 0);
		mui_control_set_state(c, MUI_CONTROL_STATE_CLICKED);
		mui_control_deref(&menu->highlighted);
		mui_control_ref(&menu->highlighted, c, FCC('h','i','g','h'));
		if (c->type == MUI_CONTROL_SUBMENUITEM && open_submenu) {
			mui_menu_control_t *title = (mui_menu_control_t*)c;
			if (title->menu_window.window == NULL) {
				c2_pt_t where = C2_PT(c->frame.r, c->frame.t);
				c2_pt_offset(&where, win->content.l, win->content.t);
				mui_window_t *new = _mui_menu_create(
						win->ui,
						(mui_menubar_t*)menu->menubar.window, menu, where,
						title->menu.e);
				mui_window_ref(&title->menu_window, new,
						FCC('m','e','n','u'));
				mui_control_ref(&menu->sub, c,
						FCC('s','u','b','m'));
				menu->sub_open_stamp = mui_get_time();
				mui_window_action(&menu->win, MUI_MENU_ACTION_OPEN,
										title->menu_window.window);
				mui_window_set_action(title->menu_window.window,
										mui_submenu_action_cb, menu);
			}
		}
	} else {
		if (!menu->sub.control) {
			if (menu->highlighted.control)
				mui_control_set_state(menu->highlighted.control, 0);
			mui_control_deref(&menu->highlighted);
		}
	}
}

bool
mui_menubar_handle_mouse(
		mui_menubar_t * mbar,
		mui_event_t * ev )
{
	mui_window_t * win = &mbar->win;

	bool inside = c2_rect_contains_pt(&win->frame, &ev->mouse.where);
	mui_control_t * c = inside ?
							mui_control_locate(win, ev->mouse.where) : NULL;
	switch (ev->type) {
		case MUI_EVENT_MOUSEMOVE:
			if (mbar->selected_title.control && c && c != mbar->selected_title.control)
				goto menubar_buttondown;
			break;
		case MUI_EVENT_BUTTONUP: {
			D(printf("%s up drag %d click in:%d high:%d was:%d\n", __func__,
						mbar->drag_ev, mbar->click_inside,
						mbar->selected_title.control ? 1 : 0,
						mbar->was_highlighted);)
			if (mbar->drag_ev)
				return _mui_menubar_close_menu(mbar);
			if (mbar->click_inside) {
				if (mbar->was_highlighted) {
					return _mui_menubar_close_menu(mbar);
				}
				// this was a click that opened the menu, leave it sticky
				mbar->click_inside = false;
				return true;
			}
			// click outside menubar, close any open menu.
			if (mbar->selected_title.control)
				_mui_menubar_close_menu(mbar);
			return false;
		}	break;
		case MUI_EVENT_DRAG:
			if (!mbar->click_inside)
				break;
			mbar->drag_ev = 1;
			// fallthrough
		case MUI_EVENT_BUTTONDOWN:
menubar_buttondown:
		{
		//	printf("%s button %d\n", __func__, ev->mouse.button);
			if (ev->type != MUI_EVENT_MOUSEMOVE && ev->mouse.button > 1)
				break;
			// save click, for detecting click+drag vs sticky menus
			if (ev->type == MUI_EVENT_BUTTONDOWN) {
				D(printf("%s click inside %d\n", __func__, inside);)
				mbar->drag_ev = 0;
				mbar->click_inside = inside;
				mbar->was_highlighted = mbar->selected_title.control != NULL;
			}
			if (c && mui_control_get_state(c) != MUI_CONTROL_STATE_DISABLED) {
				if (mbar->selected_title.control &&
							c != mbar->selected_title.control) {
					_mui_menubar_close_menu(mbar);
				}
				mbar->click_inside = true;
				mui_control_set_state(c, MUI_CONTROL_STATE_CLICKED);
				mui_menu_control_t *title = (mui_menu_control_t*)c;
				mui_control_deref(&mbar->selected_title);
				mui_control_ref(&mbar->selected_title, c, FCC('s','e','l','t'));
				if (mui_control_get_type(c) == MUI_CONTROL_MENUTITLE) {
					if (title->menu_window.window == NULL) {
						mui_window_t *new = _mui_menu_create(
								win->ui, mbar, NULL, C2_PT(c->frame.l, c->frame.b),
								title->menu.e);
						mui_window_ref(&title->menu_window, new,
								FCC('m','e','n','u'));
					}
				}
				return true;
			}
		}	break;
		default:
			break;
	}
	// A drag that started in the menubar belongs to the menubar/menu stack,
	// even when the pointer has moved over an open menu outside the menubar
	// itself. Don't let it leak to windows underneath the menu.
	if (ev->type == MUI_EVENT_DRAG && mbar->click_inside)
		return true;
	return inside;
}

bool
mui_menu_handle_mouse(
		mui_menu_t * menu,
		mui_event_t * ev )
{
	mui_window_t * win = &menu->win;

//	bool inside = c2_rect_contains_pt(&win->frame, &ev->mouse.where);
	bool is_front = mui_window_isfront(win);
	mui_control_t * c = mui_control_locate(win, ev->mouse.where);
	switch (ev->type) {
		case MUI_EVENT_MOUSEMOVE:
			// sticky menu or dragging
			_mui_menu_handle_hover(menu, c, true);
			break;
		case MUI_EVENT_BUTTONUP: {
			bool ignore = menu->ignore_up;
			menu->ignore_up = 0;
			bool inside = c2_rect_contains_pt(&win->frame, &ev->mouse.where);
			if (!inside) {
				if (ignore)
					return false;
				if (menu->menubar.window)
					_mui_menubar_close_menu((mui_menubar_t*)menu->menubar.window);
				else
					mui_menu_close(win);
				return true;
			}
			D(printf("%s (%s) up drag %d\n", __func__, win->title, menu->drag_ev);)
			if (menu->drag_ev == 0) {
				// This is a popup menu being opened, the button up is from the
				// same click, we want to ignore it and keep the menu open.
				// For menubar menus, this is the first click on an item, we
				// want to select it.
				if (ignore && menu->menubar.window == NULL)
					return true;
		//		return true;
			}
			mui_menubar_t * mbar = (mui_menubar_t*)menu->menubar.window;
			if (menu->highlighted.control &&
					menu->highlighted.control->type != MUI_CONTROL_SUBMENUITEM) {
				/*
				 * This tells the normal closing code that we are
				 * taking care of the closing with the timer, and not *now*
				 */
				if (mbar)
					mbar->delayed_closing = true;
				menu->timer_call_count = 0;
				mui_timer_register(win->ui, mui_menu_close_timer_cb, menu,
						MUI_MENU_CLOSE_BLINK_DELAY);
			} else {
				mui_control_deref(&menu->highlighted);
				if (mbar)
					_mui_menubar_close_menu(mbar);
				else
					mui_menu_close(win);
			}
		}	break;
		case MUI_EVENT_DRAG:
			/*
			 * if we've just opened a submenu, make it 'sticky' for a while
			 * so that the user can drag the mouse to it without it closing
			 */
			if (!is_front &&
					(mui_get_time() - menu->sub_open_stamp) < (MUI_TIME_SECOND / 2))
				return false;
			menu->drag_ev = 1;
			// fallthrough
		case MUI_EVENT_BUTTONDOWN: {
			// save click, for detecting click+drag vs sticky menus
			if (ev->type == MUI_EVENT_BUTTONDOWN) {
				menu->drag_ev = 0;
			}
			_mui_menu_handle_hover(menu, c, true);
		}	break;
		default:
			break;
	}
	return false;
}
