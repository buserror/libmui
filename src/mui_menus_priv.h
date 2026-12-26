#pragma once
/*
 * mui_menus_priv.h: Private definitions shared between menu implementation files
 *
 * Copyright (C) 2023-2024 Michel Pollet <buserror@gmail.com>
 *
 * SPDX-License-Identifier: MIT
 */
#include "mui_priv.h" // Include main private header first

// Forward declarations
struct mui_menu_t;
struct mui_menubar_t;
struct mui_menu_control_t;
struct mui_menuitem_control_t;

/* These are *window action* -- parameter 'target' is a mui_menu_t* */
typedef enum {
	MUI_MENU_ACTION_NONE 			= 0,
	MUI_MENU_ACTION_OPEN			= FCC('m','e','n','o'),
	MUI_MENU_ACTION_CLOSE			= FCC('m','e','n','c'),
	MUI_MENU_ACTION_SELECT			= FCC('m','e','n','s'),
	// BEFORE a menu/submenu get opened/created
	MUI_MENU_ACTION_PREPARE 		= FCC('m','e','p','r'),
} mui_menu_action_e;

/* These are *control action* -- parameter is a menu title or popup,
 * parameter is a mui_menu_control_t*
 */
typedef enum mui_menu_control_action_e {
	MUI_MENU_CONTROL_ACTION_NONE 		= 0,
	// called *before* the window is opened, you can change the items state/list
	MUI_MENU_CONTROL_ACTION_PREPARE 	= FCC('m','c','p','r'),
	// when an item is selected.
	MUI_MENU_CONTROL_ACTION_SELECT		= FCC('m','c','s','l'),
} mui_menu_control_action_e;

typedef enum {
	MUI_CONTROL_MENUTITLE			= FCC('m','t','i','t'),
	MUI_CONTROL_MENUITEM			= FCC('m','i','t','m'),
	MUI_CONTROL_SUBMENUITEM			= FCC('s','m','i','t'),
	MUI_CONTROL_POPUP				= FCC('p','o','p','u'),
	MUI_CONTROL_POPUP_MARK			= FCC('p','o','p','m'),
} mui_menu_control_type_e;

typedef struct mui_menu_t {
	mui_window_t 			win;
	uint					click_inside : 1,
							drag_ev : 1,
							ignore_up: 1,
							timer_call_count : 2; 	// used by mui_menu_close_timer_cb
	mui_control_ref_t		highlighted;	// mui_menuitem_control_t *
	mui_time_t				sub_open_stamp;
	// currently open menu, if any
	mui_control_ref_t 		sub;		// mui_menu_control_t *
	mui_window_ref_t		menubar;	// mui_menubar_t * window
	mui_window_ref_t		parent_menu; // mui_menu_t * window
} mui_menu_t;

typedef struct mui_menubar_t {
	mui_window_t 			win;
	uint					click_inside : 1,
							drag_ev : 1,
							was_highlighted : 1,
							timer_call_count : 2; 	// used by mui_menu_close_timer_cb

	// currently open menu title
	mui_control_ref_t		selected_title;		// mui_menu_control_t *
	// keep track of the menus, and their own submenus as they are being opened
	// this is to keep track of the 'hierarchy' of menus, so that we can close
	// them all when the user clicks outside of them, or release the mouse.
	mui_window_ref_t 		open[8];
	uint 					open_count;
	bool 					delayed_closing;
} mui_menubar_t;

// Internal functions shared between menu files
bool
_mui_menubar_close_menu(
		mui_menubar_t *mbar );
bool
_mui_menu_close_submenu(
		mui_menu_t * menu );
mui_time_t
mui_menu_close_timer_cb(
		struct mui_t * mui,
		mui_time_t now,
		void * param);
mui_time_t
mui_menubar_unhighlight_cb(
		struct mui_t * mui,
		mui_time_t now,
		void * param);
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
int
mui_submenu_action_cb( // Declared here as it's called from mouse handling
		mui_window_t *	win,
		void * 			cb_param,
		uint32_t 		what,
		void * 			param);
int
mui_popupmenu_action_cb( // Declared here as it's called from mouse handling
		mui_window_t *	win,
		void * 			cb_param,
		uint32_t 		what,
		void * 			param);
bool
mui_cdef_popup(
		struct mui_control_t * 	c,
		uint8_t 				what,
		void * 					param);

c2_rect_t
mui_menu_get_enclosing_rect(
		mui_t * ui,
		mui_menu_item_t * items);

// Mouse handling functions (defined in mui_menus_mouse.c)
bool
mui_menubar_handle_mouse(
		mui_menubar_t * mbar,
		mui_event_t * ev );
bool
mui_menu_handle_mouse(
		mui_menu_t * menu,
		mui_event_t * ev );
void
_mui_menu_handle_hover(
		mui_menu_t * menu,
		mui_control_t * ctrl,
		bool open_submenu);
bool
mui_popupmenu_handle_mouse(
		mui_menu_control_t * pop,
		mui_event_t * ev );

// Key handling functions (defined in mui_menus_keys.c)
mui_menu_item_t *
mui_menu_handle_keydown(
	mui_menu_item_t * items,
	mui_event_t *ev );
bool
mui_menubar_handle_keydown(
	mui_menubar_t * mbar,
	mui_event_t *ev );
bool
mui_menu_handle_keynav(
	mui_menu_t * menu,
	mui_event_t *ev );
bool
mui_menubar_handle_keynav(
	mui_menubar_t * mbar,
	mui_event_t *ev );
mui_control_t*
_mui_menu_find_next_item(
	mui_menu_t * menu,
	mui_control_t * current,
	int delta);
mui_control_t*
_mui_menubar_find_next_title(
	mui_menubar_t * mbar,
	mui_control_t * current,
	int delta);

#define MUI_MENU_CLOSE_BLINK_DELAY 	(MUI_TIME_SECOND / 20)

