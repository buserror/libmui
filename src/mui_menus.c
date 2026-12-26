/*
 * mui_menus.c
 *
 * Copyright (C) 2023 Michel Pollet <buserror@gmail.com>
 *
 * SPDX-License-Identifier: MIT
 */

#include <stdio.h>
#include <stdlib.h>

#include "mui.h"
#include "mui_priv.h"
#include "mui_menus_priv.h" // Include private header
#include "mui/mui_control_group.h"
#include "cg.h"

#ifndef D
#define D(_x) // _x
#endif


struct mui_menu_control_t;
struct mui_menubar_t;



 mui_window_t *
_mui_menu_create(
		mui_t *					ui,
		mui_menubar_t * 		mbar,
		mui_menu_t * 			parent,
		c2_pt_t 				origin,
		mui_menu_item_t* 		items );
 void
mui_menu_close(
		mui_window_t * win );
static bool
mui_wdef_menu(
		struct mui_window_t * 	win,
		uint8_t 				what,
		void * 					param);
static bool
mui_wdef_menubar(
		struct mui_window_t * 	win,
		uint8_t 				what,
		void * 					param);


// The menu bar title is a control, reset it's state to normal, and close
// any open menus (and their submenus, if any)
 bool
_mui_menubar_close_menu(
		mui_menubar_t *mbar )
{
	if (mbar->delayed_closing)
		return false;
	mbar->click_inside = false;
	mui_menu_control_t * m = (mui_menu_control_t*)mbar->selected_title.control;
	D(printf("%s %s\n", __func__, m ? ((mui_control_t*)m)->title : "???");)
	mui_control_set_state((mui_control_t*)m, 0);
	if (m)
		mui_window_deref(&m->menu_window);
	if (!mbar->open_count)
		return false;
	mui_control_deref(&mbar->selected_title);
	for (uint i = 0; i < mbar->open_count; i++) {
		mui_menu_close(mbar->open[i].window);
		mui_window_deref(&mbar->open[i]);
	}
	mbar->open_count = 0;
	mui_window_action(&mbar->win, MUI_MENUBAR_ACTION_CLOSE, NULL);
	return true;
}

bool
mui_menubar_open_menu(
		mui_window_t *	win,
		mui_control_t * c )
{
	mui_menubar_t * mbar = (mui_menubar_t *)win;
	if (!c || c->type != MUI_CONTROL_MENUTITLE)
		return false;
	if (mbar->selected_title.control == c)
		return true;
	if (mbar->selected_title.control)
		_mui_menubar_close_menu(mbar);

	mui_control_ref(&mbar->selected_title, c, FCC('s','e','l','t'));
	mui_control_set_state(c, MUI_CONTROL_STATE_CLICKED);

	mui_menu_control_t *menu = (mui_menu_control_t*)c;
	c2_pt_t where = C2_PT(c->frame.l, win->content.b);
	mui_window_t *new = _mui_menu_create(
			win->ui, mbar, NULL, where,
			menu->menu.e);
	mui_window_ref(&mbar->open[mbar->open_count++], new,
			FCC('m','e','n','u'));
	mui_window_ref(&menu->menu_window, new,
			FCC('m','e','n','u'));
	mui_window_action(&mbar->win, MUI_MENUBAR_ACTION_OPEN, new);
	return true;
}

// close the submenu from a hierarchical menu item
bool
_mui_menu_close_submenu(
		mui_menu_t * menu )
{
	mui_menu_control_t * sub = (mui_menu_control_t*)menu->sub.control;
	if (!sub)
		return false;
	mui_control_deref(&menu->sub);
	mui_control_set_state((mui_control_t*)sub, 0);
	if (sub->menu_window.window) {
		mui_menu_close(sub->menu_window.window);
	}
	mui_window_deref(&sub->menu_window);

	return true;
}

/*
 * This does the blinking of the selected item, and closes the menu
 */
mui_time_t
mui_menu_close_timer_cb(
		struct mui_t * mui,
		mui_time_t now,
		void * param)
{
	mui_menu_t * menu = param;
	if (!menu->highlighted.control) {
		D(printf("%s: no selected item, closing\n", __func__);)
		mui_window_dispose(&menu->win);
		return 0;
	}
	menu->timer_call_count++;
	mui_control_set_state(menu->highlighted.control,
			menu->highlighted.control->state == MUI_CONTROL_STATE_CLICKED ?
					MUI_CONTROL_STATE_NORMAL : MUI_CONTROL_STATE_CLICKED);
	if (menu->timer_call_count == 3) {
		// we are done!
		mui_menuitem_control_t * item =
				(mui_menuitem_control_t*)menu->highlighted.control;
		mui_window_action(&menu->win, MUI_MENU_ACTION_SELECT,  &item->item);
	//	mui_menu_close_all(&menu->win);
		if (menu->menubar.window) {
			mui_menubar_t * mbar = (mui_menubar_t*)menu->menubar.window;
			// Make sure delayed closing is reset *before* calling action/close
			mbar->delayed_closing = false;
			mui_window_action(&mbar->win,
						MUI_MENUBAR_ACTION_SELECT, &item->item);
			_mui_menubar_close_menu(mbar); // Close the whole stack
		} else {
			// This menu was likely a standalone popup
			mui_menu_close(&menu->win);
		}
		return 0;
	}
	return MUI_MENU_CLOSE_BLINK_DELAY;
}
/*
 * This restore the menubar to normal after a keystroke/menu equivalent was hit
 */
mui_time_t
mui_menubar_unhighlight_cb(
		struct mui_t * mui,
		mui_time_t now,
		void * param)
{
	mui_menubar_t * mbar = param;
	mui_menubar_highlight(&mbar->win, false);
	return 0;
}

static int
mui_menu_action_cb(
		mui_window_t *	win,
		void * 			cb_param,
		uint32_t 		what,
		void * 			param)	// menu item here
{
	mui_menubar_t * mbar = cb_param;
	D(printf("%s %s %4.4s\n", __func__, mbar->win.title, (char*)&what);)
	switch (what) {
		/*
		 * If a submenu is created, add ourselves as a callback to it as well,
		 * so we get notified when it is closed or an item is selected
		 */
		case MUI_MENU_ACTION_OPEN: {
			mui_menu_t * submenu = param;
			mui_window_set_action(&submenu->win, mui_menu_action_cb, mbar);
		}	break;
		case MUI_MENU_ACTION_SELECT: {
			mui_menu_item_t * item = param;
			D(printf("	%s calling menubar action: %s\n", __func__, item->title);)
			// this is typically application code!
			mui_window_action(&mbar->win, MUI_MENUBAR_ACTION_SELECT, item);
		}	break;
		case MUI_WINDOW_ACTION_CLOSE: {
			D(mui_menu_t * menu = (mui_menu_t*)win;)
			D(printf("%s closing %s\n", __func__, menu->win.title);)
//			mui_menu_close_all(&mbar->win);
		}	break;
	}
	return 0;
}

// Action callback for submenus (triggered by the submenu window)
int
mui_submenu_action_cb(
		mui_window_t *	win,
		void * 			cb_param,
		uint32_t 		what,
		void * 			param)	// menu item here
{
	mui_menu_t * menu = cb_param;
	D(printf("%s %s %4.4s\n", __func__, menu->win.title, (char*)&what);)
	switch (what) {
		case MUI_MENU_ACTION_SELECT: {
			mui_menu_item_t * item = param;
			D(printf("	%s calling menubar action: %s\n", __func__, item->title);)
			// this is typically application code!
			mui_window_action(&menu->win, MUI_MENUBAR_ACTION_SELECT, item);
		}	break;
	}
	return 0;
}

static bool
mui_wdef_menubar(
		struct mui_window_t * 	win,
		uint8_t 				what,
		void * 					param)
{
	mui_menubar_t * mbar = (mui_menubar_t*)win;
	switch (what) {
		case MUI_WDEF_DISPOSE: {
			mui_control_deref(&mbar->selected_title);
			for (uint i = 0; i < mbar->open_count; i++) {
				mui_menu_close(mbar->open[i].window);
				mui_window_deref(&mbar->open[i]);
			}
		}	break;
		case MUI_WDEF_DRAW: {
			mui_drawable_t * dr = param;
			mui_wdef_menubar_draw(win, dr);
		}	break;
		case MUI_WDEF_EVENT: {
			mui_event_t *ev = param;
			switch (ev->type) {
				case MUI_EVENT_BUTTONUP:
				case MUI_EVENT_DRAG:
				case MUI_EVENT_BUTTONDOWN:
				case MUI_EVENT_MOUSEMOVE: {
					if (mui_menubar_handle_mouse(mbar, ev)) {
					//	printf("%s handled\n", __func__);
						return true;
					}
				}	break;
				case MUI_EVENT_KEYDOWN: {
				//	printf("%s keydown %c\n", __func__, ev->key.key);
					if (mui_menubar_handle_keynav(mbar, ev))
						return true;
					if (mui_menubar_handle_keydown(mbar, ev))
						return true;
				}	break;
				default:
					break;
			}
		}	break;
	}
	return false;
}

static bool
mui_wdef_menu(
		struct mui_window_t * 	win,
		uint8_t 				what,
		void * 					param)
{
	mui_menu_t * menu = (mui_menu_t*)win;
	switch (what) {
		case MUI_WDEF_DISPOSE: {
			mui_window_deref(&menu->menubar);
			mui_window_deref(&menu->parent_menu);
			_mui_menu_close_submenu(menu);
		}	break;
		case MUI_WDEF_DRAW: {
			mui_drawable_t * dr = param;
			// shared drawing code for the menubar and menu
			mui_wdef_menubar_draw(win, dr);
		}	break;
		case MUI_WDEF_EVENT: {
			mui_event_t *ev = param;
			if (ev->type == MUI_EVENT_BUTTONDOWN) {
				bool inside = c2_rect_contains_pt(&win->frame, &ev->mouse.where);
				if (!inside) {
					// Check if click is on another menu or menubar
					if (menu->menubar.window) {
						mui_menubar_t * mbar = (mui_menubar_t *)menu->menubar.window;
						if (c2_rect_contains_pt(&mbar->win.frame, &ev->mouse.where))
							return false; // let menubar handle it
						for (uint i = 0; i < mbar->open_count; i++) {
							if (mbar->open[i].window && mbar->open[i].window != win &&
									c2_rect_contains_pt(&mbar->open[i].window->frame, &ev->mouse.where))
								return false; // click on another open menu
						}
					}
					// it wasn't on any other menu things, so close everything
					if (menu->menubar.window)
						_mui_menubar_close_menu((mui_menubar_t*)menu->menubar.window);
					else
						mui_menu_close(win);
					// Event *is* handled by us, we closed the menu.
					return true;
				}
			}
			switch (ev->type) {
				case MUI_EVENT_BUTTONUP:
				case MUI_EVENT_DRAG:
				case MUI_EVENT_BUTTONDOWN:
				case MUI_EVENT_MOUSEMOVE:
				{
					if (mui_menu_handle_mouse(menu, ev))
						return true;
				}	break;
				case MUI_EVENT_KEYDOWN: {
					if (mui_menu_handle_keynav(menu, ev))
						return true;
				}	break;
				default:
					break;
			}
		}	break;
	}
	return false;
}

// Create a new menubar window
mui_window_t *
mui_menubar_new(
		mui_t * ui )
{
	mui_font_t * main = mui_font_find(ui, "main", 0);
	c2_rect_t mbf = C2_RECT_WH(0, 0, ui->screen_size.x, main->size + 4);

//	printf("%s frame %s\n", __func__, c2_rect_as_str(&mbf));
	mui_menubar_t * mbar = (mui_menubar_t*)mui_window_create(
								ui, mbf,
								mui_wdef_menubar, MUI_WINDOW_MENUBAR_LAYER,
								"Menubar", sizeof(*mbar));
	mbar->win.flags.style = MUI_MENU_STYLE_MBAR;
	mui_window_ref(&ui->menubar, &mbar->win, FCC('m','b','a','r'));
	return &mbar->win;
}

// Get the global menubar window for a UI instance
mui_window_t *
mui_menubar_get(
		mui_t * ui )
{
	return ui->menubar.window;
}

// Check if a window is the menubar
bool
mui_menubar_window(
		mui_window_t * win)
{
	return win && win->wdef == mui_wdef_menubar;
}

/* Open the menubar, for example if a certain keystroke is detected.
 * If target_title is provided and is a valid menu title control,
 * that specific menu will be opened. Otherwise, the first available
 * menu title is opened.
 */
bool
mui_menubar_open(
		mui_t * ui,
		mui_control_t *target_title )
{
	mui_window_t * win = ui->menubar.window;
	if (!win)
		return false;
	mui_menubar_t * mbar = (mui_menubar_t*)win;
	// If a menu is already open, do nothing (or maybe close it first?)
	if (mbar->selected_title.control) {
		// If the requested title is already open, do nothing successfully
		if (mbar->selected_title.control == target_title)
			return true;
		// Otherwise, close the current one before opening the new one
		_mui_menubar_close_menu(mbar);
	}

	mui_control_t * c = NULL;
	// Use the target title if provided and valid
	if (target_title && target_title->win == win &&
		target_title->type == MUI_CONTROL_MENUTITLE &&
		mui_control_get_state(target_title) != MUI_CONTROL_STATE_DISABLED)
	{
		c = target_title;
		D(printf("  %s: Opening target menu title '%s'\n", __func__, c->title);)
	} else {
		// Find the first enabled menu title if no valid target provided
		c = mui_controls_first(&win->controls, MUI_CONTROLS_VISIBLE);
		while (c && (c->type != MUI_CONTROL_MENUTITLE ||
					 mui_control_get_state(c) == MUI_CONTROL_STATE_DISABLED)) {
			c = mui_controls_next(c, MUI_CONTROLS_VISIBLE);
		}
		if (c) {
			D(printf("  %s: Opening first menu for title '%s'\n", __func__, c->title);)
		}
	}

	if (!c) { // No enabled menu titles found or provided
		D(printf("  %s: No valid menu title found/provided to open.\n", __func__);)
		return false;
	}

	// Open the menu for the selected title 'c'
	mui_control_set_state(c, MUI_CONTROL_STATE_CLICKED);
	mui_menu_control_t *title = (mui_menu_control_t*)c;
	mui_control_ref(&mbar->selected_title, c, FCC('s','e','l','t'));
	if (title->menu_window.window == NULL) {
		mui_window_t *new = _mui_menu_create(
				win->ui, mbar, NULL, C2_PT(c->frame.l, c->frame.b),
				title->menu.e);
		mui_window_ref(&title->menu_window, new, FCC('m','e','n','u'));
	}
	return true;
}


// Public function to close any open menus associated with the menubar
void
mui_menubar_close(
		mui_t * ui)
{
	mui_window_t * win = ui->menubar.window;
	if (!win)
		return;
	mui_menubar_t * mbar = (mui_menubar_t*)win;
	_mui_menubar_close_menu(mbar);
}


// Add a simple text menu title to the menubar
mui_control_t *
mui_menubar_add_simple(
		mui_window_t *win,
		const char * title,
		uint32_t menu_uid,
		mui_menu_item_t * items )
{
	mui_font_t * main = mui_font_find(win->ui, "main", 0);
	stb_ttc_measure m = {};
	mui_font_text_measure(main, title, &m);

	int title_width = m.x1 - m.x0 + (main->size / 2);
	c2_rect_t title_rect = { .t = 2 };

	mui_control_t * last = mui_controls_last(&win->controls, MUI_CONTROLS_ALL);
	if (last) {
		c2_rect_offset(&title_rect, last->frame.r, 0);
	} else
		title_rect.l = 4;
	title_rect.r = title_rect.l + title_width + 6;
	title_rect.b = title_rect.t + main->size;

	mui_control_t * c = mui_control_new(
				win, MUI_CONTROL_MENUTITLE, mui_cdef_popup,
				title_rect, title, menu_uid,
				sizeof(mui_menu_control_t));
	//printf("%s title %s rect %s\n", __func__, title, c2_rect_as_str(&title_rect));

	mui_menu_control_t *menu = (mui_menu_control_t*)c;
	mui_window_ref(&menu->menubar, win, FCC('m','b','a','r'));
	/*
	 * We do not clone the items, so they must be static
	 * from somewhere -- we do not free them either.
	 */
	int sub_count = 0;
	for (int ii = 0; items[ii].title || items[ii].color_icon || items[ii].icon[0]; ii++)
		sub_count++;
	menu->menu.count = sub_count;
	menu->menu.e = items;
	menu->menu.read_only = 1;

	mui_control_inval(c);
	return c;
}

/* Add a menu title with an icon/complex definition to the menubar.
 * 'count' can be zero, in which case *requires* NULL termination */
mui_control_t *
mui_menubar_add_menu(
		mui_window_t *		win,
		uint32_t 			menu_uid,
		mui_menu_item_t * 	items,
		uint 				count  )
{
	c2_rect_t parts[MUI_MENUTITLE_PART_COUNT];
	mui_menutitle_get_part_locations(win->ui, NULL, items, parts);

	mui_font_t * main = mui_font_find(win->ui, "main", 0);
	int title_width = c2_rect_width(&parts[MUI_MENUTITLE_PART_ALL]);
	c2_rect_t title_rect = { .t = 2 };

	mui_control_t * last = mui_controls_last(&win->controls, MUI_CONTROLS_ALL);
	if (last) {
		c2_rect_offset(&title_rect, last->frame.r, 0);
	} else
		title_rect.l = 4;
	title_rect.r = title_rect.l + title_width + 6;
	title_rect.b = title_rect.t + main->size;

	mui_control_t * c = mui_control_new(
				win, MUI_CONTROL_MENUTITLE, mui_cdef_popup,
				title_rect, items[0].title, menu_uid,
				sizeof(mui_menu_control_t));
	//printf("%s title %s rect %s\n", __func__, title, c2_rect_as_str(&title_rect));

	mui_menu_control_t *menu = (mui_menu_control_t*)c;
	mui_window_ref(&menu->menubar, win, FCC('m','b','a','r'));
	menu->item.item = items[0];
	/*
	 * We do not clone the items, so they must be static
	 * from somewhere -- we do not free them either.
	 */
	int sub_count = 0;
	for (int ii = 1; items[ii].title || items[ii].color_icon || items[ii].icon[0]; ii++)
		sub_count++;
	menu->menu.count = count ? count - 1 : (uint)sub_count;
	menu->menu.e = items + 1;
	menu->menu.read_only = 1;

	mui_control_inval(c);
	return c;
}

#if 0
void
mui_menu_set_title(
		mui_control_t * c,
		const mui_menu_item_t *title )
{
	mui_menu_control_t * menu = (mui_menu_control_t*)c;
	mui_control_set_title(c, title);
	mui_window_set_title(&menu->menu_window, title);
}
#endif
// Reset the highlight state of all menu titles in the menubar
mui_window_t *
mui_menubar_highlight(
		mui_window_t * win,
		bool ignored )
{
//	mui_menubar_t * mbar = (mui_menubar_t*)win;
	mui_control_t * c = mui_controls_first(&win->controls, MUI_CONTROLS_ALL);
	for (; c; c = mui_controls_next(c, MUI_CONTROLS_ALL)) {
		if (c->type == MUI_CONTROL_MENUTITLE ||
						mui_control_get_state(c)) {
			mui_control_set_state(c, 0);
		}
	}
	return win;
}


c2_rect_t
mui_menu_get_enclosing_rect(
	mui_t * ui,
	mui_menu_item_t * items)
{
	c2_rect_t frame = {};
	if (!items)
		return frame;
	frame.b = 1;	// space for outside frame
	mui_font_t * main = mui_font_find(ui, "main", 0);
	stb_ttc_measure m = {};
	for (int i = 0; items[i].title || items[i].color_icon || items[i].icon[0]; i++) {
		items[i].location = frame.b;
		if (items[i].title && items[i].title[0] != '-') {
			mui_font_text_measure(main, items[i].title, &m);
			m.x0 = 0;
			int title_width = main->size + m.x1 - m.x0 ;

			if (items[i].kcombo[0]) {
				mui_font_text_measure(main, items[i].kcombo, &m);
				title_width += m.x1 - m.x0 + main->size;
			} else
				title_width += main->size;

			if (title_width > frame.r)
				frame.r = title_width;
			items[i].height = main->size + 4;
		} else {
			items[i].height = main->size / 4;
		}
		frame.b += items[i].height;
	}
	frame.b += 1;	// space for outside frame
	return frame;
}

/*
 * Given a list of items, create the actual windows & controls to show
 * it onscreen
 */
mui_window_t *
_mui_menu_create(
		mui_t *					ui,
		mui_menubar_t * 		mbar,
		mui_menu_t * 			parent,
		c2_pt_t 				origin,
		mui_menu_item_t * 		items )
{
	if (mbar)
		mui_window_action(&mbar->win,
							MUI_MENUBAR_ACTION_PREPARE,
							items);

	c2_rect_t frame = mui_menu_get_enclosing_rect(ui, items);
	c2_rect_t on_screen = frame;
	c2_rect_offset(&on_screen, origin.x, origin.y);

	/* Make sure the whole popup is on screen */
	/* TODO: handle very large popups, that'll be considerably more
	 * complicated to do, with the arrows, scrolling and stuff */
	c2_rect_t screen = C2_RECT_WH(0, 0, ui->screen_size.x, ui->screen_size.y);
	if (on_screen.r > screen.r)
		c2_rect_offset(&on_screen, screen.r - on_screen.r, 0);
	if (on_screen.b > screen.b)
		c2_rect_offset(&on_screen, 0, screen.b - on_screen.b);
	if (on_screen.t < screen.t)
		c2_rect_offset(&on_screen, 0, screen.t - on_screen.t);
	if (on_screen.l < screen.l)
		c2_rect_offset(&on_screen, screen.l - on_screen.l, 0);

	mui_menu_t * menu = (mui_menu_t*)mui_window_create(
								ui, on_screen,
								mui_wdef_menu, MUI_WINDOW_MENU_LAYER,
								items[0].title, sizeof(*menu));
	menu->ignore_up = 1;
	menu->win.flags.style = MUI_MENU_STYLE_MENU;
	if (mbar) {
		mui_window_ref(&mbar->open[mbar->open_count], &menu->win,
				FCC('m','e','n','u'));
		mbar->open_count++;
		mui_window_ref(&menu->menubar, &mbar->win, FCC('m','b','a','r'));
	}
	if (parent) {
		mui_window_ref(&menu->parent_menu, &parent->win, FCC('p','m','e','n'));
	}
	/* Walk all the items in out static structure, and create the controls
	 * for each of them with their own corresponding item */
	for (int i = 0; items[i].title || items[i].color_icon || items[i].icon[0]; i++) {
		mui_menu_item_t * item = &items[i];
		item->index = i;
		c2_rect_t title_rect = frame;
		title_rect.t = item->location;
		title_rect.b = title_rect.t + item->height;

		mui_control_t * c = NULL;
		if (item->submenu) {
		//	printf("%s submenu %s\n", __func__, item->title);
			c = mui_control_new(
					&menu->win,
						MUI_CONTROL_SUBMENUITEM,
					mui_cdef_popup,
					title_rect, item->title, item->uid,
					sizeof(mui_menu_control_t));
			mui_menu_control_t *sub = (mui_menu_control_t*)c;
			/* Note: menuitems aren't copied, we use the same static structure */
			sub->menu.count = 0;
			for (int i = 0; item->submenu[i].title; i++)
				sub->menu.count++;
			sub->menu.e = item->submenu;
			sub->menu.read_only = 1;
		} else {
			c = mui_control_new(
					&menu->win,
						MUI_CONTROL_MENUITEM,
					mui_cdef_popup,
					title_rect, item->title, item->uid,
					sizeof(mui_menuitem_control_t));
		}
		if (item->disabled)
			mui_control_set_state(c, MUI_CONTROL_STATE_DISABLED);
		// both item and submenu share a menuitem control
		mui_menuitem_control_t *mic = (mui_menuitem_control_t*)c;
		mic->item = *item;
	}
	return &menu->win;
}

void
mui_menu_close(
		mui_window_t * win )
{
	if (!win)
		return;
	mui_menu_t * menu = (mui_menu_t*)win;
	mui_menubar_t * mbar = (mui_menubar_t*)menu->menubar.window; // can be NULL

	mui_control_deref(&menu->highlighted);
	if (mbar && mbar->open_count) {
		mbar->open_count--;
		mui_window_deref(&mbar->open[mbar->open_count]);
	}
	mui_window_dispose(win);
}


