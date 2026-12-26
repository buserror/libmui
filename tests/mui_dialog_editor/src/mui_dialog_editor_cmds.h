/*
 * mui_dialog_editor_cmds.h
 *
 * Copyright (C) 2024 Michel Pollet <buserror@gmail.com>
 *
 * SPDX-License-Identifier: MIT
 */
#pragma once
#include <mui/mui_types.h>

enum {
	// App commands
	MUI_CMD_ABOUT = FCC('a','b','o','t'),
	MUI_CMD_NEW = FCC('n','e','w',' '),
	MUI_CMD_OPEN = FCC('o','p','e','n'),
	MUI_CMD_CLOSE = FCC('c','l','o','s'),
	MUI_CMD_REVERT = FCC('r','e','v','t'),
	MUI_CMD_SAVE = FCC('s','a','v','e'),
	MUI_CMD_SAVE_AS = FCC('s','a','v','a'),
	MUI_CMD_QUIT = FCC('q','u','i','t'),
	MUI_CMD_UNDO = FCC('u','n','d','o'),
	MUI_CMD_REDO = FCC('r','e','d','o'),
	MUI_CMD_CUT = FCC('c','u','t',' '),
	MUI_CMD_COPY = FCC('c','o','p','y'),
	MUI_CMD_PASTE = FCC('p','a','s','t'),
	MUI_CMD_DELETE = FCC('d','e','l',' '),
	MUI_CMD_DUPLICATE = FCC('d','u','p','e'),
	MUI_CMD_SELECT_ALL = FCC('s','e','l','a'),
	MUI_CMD_TOOLBOX = FCC('w','t','b','x'),

	// Tools
	MUI_TOOL_NONE = 0,
	MUI_TOOL_BUTTON = FCC('t','b','u','t'),
	MUI_TOOL_CHECKBOX = FCC('t','c','h','k'),
	MUI_TOOL_RADIO = FCC('t','r','a','d'),
	MUI_TOOL_STATIC_TEXT = FCC('t','s','t','x'),
	MUI_TOOL_GROUPBOX = FCC('t','g','b','x'),
	MUI_TOOL_SEPARATOR = FCC('t','s','e','p'),
	MUI_TOOL_TEXTEDIT = FCC('t','t','x','e'),
	MUI_TOOL_POPUP = FCC('t','p','o','p'),
	MUI_TOOL_SCROLLBAR = FCC('t','s','c','r'),
	MUI_TOOL_LISTBOX = FCC('t','l','b','x'),

	// Dialog editing commands
	MUI_CMD_DIALOG_NEW = FCC('d','n','e','w'),
	MUI_CMD_DIALOG_PROPS = FCC('d','p','r','p'),

	MUI_CMD_DIALOG_GRID = FCC('d','g','r','d'),
	MUI_CMD_DIALOG_OUTLINES = FCC('d','o','u','t'),
	MUI_CMD_DIALOG_TAB_ORDER = FCC('d','t','a','b'),
	MUI_CMD_DIALOG_TEST = FCC('d','t','s','t'),

	// Control editing commands
	MUI_CMD_CONTROL_PROPS = FCC('c','p','r','p'),
	MUI_CMD_CONTROL_ALIGN_LABEL_LEFT = FCC('c','a','l','l'),
	MUI_CMD_CONTROL_ALIGN_LABEL_CENTER = FCC('c','a','l','c'),
	MUI_CMD_CONTROL_ALIGN_LABEL_RIGHT = FCC('c','a','l','r'),
	MUI_CMD_CONTROL_ALIGN_LABEL_TOP = FCC('c','a','l','t'),
	MUI_CMD_CONTROL_ALIGN_LABEL_MIDDLE = FCC('c','a','l','m'),
	MUI_CMD_CONTROL_ALIGN_LABEL_BOTTOM = FCC('c','a','l','b'),
	MUI_CMD_CONTROL_ALIGN_LEFT = FCC('c','a','L','t'),
	MUI_CMD_CONTROL_ALIGN_RIGHT = FCC('c','a','R','t'),
	MUI_CMD_CONTROL_ALIGN_TOP = FCC('c','a','T','p'),
	MUI_CMD_CONTROL_ALIGN_BOTTOM = FCC('c','a','B','t'),
	MUI_CMD_CONTROL_ALIGN_HCENTER = FCC('c','a','H','c'),
	MUI_CMD_CONTROL_ALIGN_VCENTER = FCC('c','a','V','c'),

	MUI_CMD_CONTROL_BRING_TO_FRONT = FCC('c','o','r','f'),
	MUI_CMD_CONTROL_SEND_TO_BACK = FCC('c','o','r','b'),
};
