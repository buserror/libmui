/*
 * mui_dlge_menus.h
 *
 * Copyright (C) 2024 Michel Pollet <buserror@gmail.com>
 *
 * SPDX-License-Identifier: MIT
 */
#pragma once


enum {
	MUI_EDIT_MENU_UNDO = 0,
	MUI_EDIT_MENU_REDO,
	MUI_EDIT_MENU_SEP1,
	MUI_EDIT_MENU_CUT,
	MUI_EDIT_MENU_COPY,
	MUI_EDIT_MENU_PASTE,
	MUI_EDIT_MENU_DELETE,
	MUI_EDIT_MENU_DUPLICATE,
	MUI_EDIT_MENU_SEP2,
	MUI_EDIT_MENU_SELECT_ALL,
};

enum {
	MUI_CONTROL_MENU_SELECT_TOOL,
	MUI_CONTROL_MENU_SEP_TOOL,
	MUI_CONTROL_MENU_PROPS,
	MUI_CONTROL_MENU_LABEL_ALIGN,
	MUI_CONTROL_MENU_ALIGN,
	MUI_CONTROL_MENU_SEP1,
	MUI_CONTROL_MENU_BRING_TO_FRONT,
	MUI_CONTROL_MENU_SEND_TO_BACK,
};

enum {
	MUI_DIALOG_MENU_NEW = 0,
	MUI_DIALOG_MENU_PROPS,
	MUI_DIALOG_MENU_SEP1,
	MUI_DIALOG_MENU_TEST,
	MUI_DIALOG_MENU_SEP2,
	MUI_DIALOG_MENU_GRID,
	MUI_DIALOG_MENU_OUTLINES,
	MUI_DIALOG_MENU_TAB_ORDER,
};

#ifdef MUI_DLGE_MENUS_DEFINE

#include "mui.h"
#include "mui_dialog_editor_cmds.h"
#define MUI_COLOR_APPLE_DEFINE
#include "mui_color_apple.h"

mui_menu_item_t m_color_apple_menu[] = {
	{ .color_icon = mui_color_apple, .is_menutitle = 1, },
	{ .title = "About…",
			.uid = MUI_CMD_ABOUT },
//	{ .title = "-", },
	{ },
};

mui_menu_item_t m_file_menu[] = {
	{ .title = "New…", .uid = MUI_CMD_NEW,
			.key_equ = MUI_KEY_EQU(MUI_MODIFIER_SUPER, 'N'),
			.kcombo = MUI_GLYPH_COMMAND "N" },
	{ .title = "Open…", .uid = MUI_CMD_OPEN,
			.key_equ = MUI_KEY_EQU(MUI_MODIFIER_SUPER, 'O'),
			.kcombo = MUI_GLYPH_COMMAND "O" },
	{ .title = "Close", .uid = MUI_CMD_CLOSE, .disabled = 1,
			.key_equ = MUI_KEY_EQU(MUI_MODIFIER_SUPER, 'W'),
			.kcombo = MUI_GLYPH_COMMAND "W" },
	{ .title = "-", },
	{ .title = "Revert", .uid = MUI_CMD_REVERT, .disabled = 1 },
	{ .title = "Save…", .uid = MUI_CMD_SAVE, .disabled = 1,
			.key_equ = MUI_KEY_EQU(MUI_MODIFIER_SUPER, 'S'),
			.kcombo = MUI_GLYPH_COMMAND "S" },
	{ .title = "Save As…", .uid = MUI_CMD_SAVE_AS, .disabled = 1 },
	{ .title = "-", },
	{ .title = "Quit",
			.uid = MUI_CMD_QUIT,
			.key_equ = MUI_KEY_EQU(MUI_MODIFIER_SUPER, 'Q'),
			.kcombo = MUI_GLYPH_COMMAND "Q" },
	{ },
};

mui_menu_item_t m_edit_menu[] = {
	{ .title = "Undo", .uid = MUI_CMD_UNDO, .disabled = 1,
			.key_equ = MUI_KEY_EQU(MUI_MODIFIER_CTRL, 'Z'),
			.kcombo = MUI_GLYPH_CONTROL "Z" },
	{ .title = "Redo", .uid = MUI_CMD_REDO, .disabled = 1,
			.key_equ = MUI_KEY_EQU(MUI_MODIFIER_CTRL, 'Y'),
			.kcombo = MUI_GLYPH_CONTROL "Y" },
	{ .title = "-", },
	{ .title = "Cut", .uid = MUI_CMD_CUT, .disabled = 1,
			.key_equ = MUI_KEY_EQU(MUI_MODIFIER_CTRL, 'X'),
			.kcombo = MUI_GLYPH_CONTROL "X" },
	{ .title = "Copy", .uid = MUI_CMD_COPY, .disabled = 1,
			.key_equ = MUI_KEY_EQU(MUI_MODIFIER_CTRL, 'C'),
			.kcombo = MUI_GLYPH_CONTROL "C" },
	{ .title = "Paste", .uid = MUI_CMD_PASTE, .disabled = 1,
			.key_equ = MUI_KEY_EQU(MUI_MODIFIER_CTRL, 'V'),
			.kcombo = MUI_GLYPH_CONTROL "V" },
	{ .title = "Delete", .uid = MUI_CMD_DELETE, .disabled = 1 },
	{ .title = "Duplicate", .uid = MUI_CMD_DUPLICATE, .disabled = 1,
			.key_equ = MUI_KEY_EQU(MUI_MODIFIER_SUPER, 'D'),
			.kcombo = MUI_GLYPH_COMMAND "D" },
	{ .title = "-", },
	{ .title = "Select All", .uid = MUI_CMD_SELECT_ALL, .disabled = 1,
			.key_equ = MUI_KEY_EQU(MUI_MODIFIER_CTRL, 'A'),
			.kcombo = MUI_GLYPH_CONTROL "A" },
	{ },
};

mui_menu_item_t m_select_tool_submenu[] = {
	{ .title = "None", .uid = MUI_TOOL_NONE,
			.key_equ = MUI_KEY_EQU(MUI_MODIFIER_SUPER, '0'),
			.kcombo = MUI_GLYPH_COMMAND "0" },
	{ .title = "Button", .uid = MUI_TOOL_BUTTON },
	{ .title = "Checkbox", .uid = MUI_TOOL_CHECKBOX },
	{ .title = "Radio Button", .uid = MUI_TOOL_RADIO },
	{ .title = "Static Text", .uid = MUI_TOOL_STATIC_TEXT },
	{ .title = "Group Box", .uid = MUI_TOOL_GROUPBOX },
	{ .title = "Separator", .uid = MUI_TOOL_SEPARATOR },
	{ .title = "Text Edit", .uid = MUI_TOOL_TEXTEDIT },
	{ .title = "Popup Menu", .uid = MUI_TOOL_POPUP },
	{ .title = "Scrollbar", .uid = MUI_TOOL_SCROLLBAR },
	{ .title = "Listbox", .uid = MUI_TOOL_LISTBOX },
	{ },
};


mui_menu_item_t m_label_align_submenu[] = {
	{ .title = "Left", .uid = MUI_CMD_CONTROL_ALIGN_LABEL_LEFT },
	{ .title = "Center", .uid = MUI_CMD_CONTROL_ALIGN_LABEL_CENTER },
	{ .title = "Right", .uid = MUI_CMD_CONTROL_ALIGN_LABEL_RIGHT },
	{ .title = "-", },
	{ .title = "Top", .uid = MUI_CMD_CONTROL_ALIGN_LABEL_TOP },
	{ .title = "Middle", .uid = MUI_CMD_CONTROL_ALIGN_LABEL_MIDDLE },
	{ .title = "Bottom", .uid = MUI_CMD_CONTROL_ALIGN_LABEL_BOTTOM },
	{ },
};

mui_menu_item_t m_align_submenu[] = {
	{ .title = "Left Edges", .uid = MUI_CMD_CONTROL_ALIGN_LEFT },
	{ .title = "Right Edges", .uid = MUI_CMD_CONTROL_ALIGN_RIGHT },
	{ .title = "Top Edges", .uid = MUI_CMD_CONTROL_ALIGN_TOP },
	{ .title = "Bottom Edges", .uid = MUI_CMD_CONTROL_ALIGN_BOTTOM },
	{ .title = "Horizontal Centers", .uid = MUI_CMD_CONTROL_ALIGN_HCENTER },
	{ .title = "Vertical Centers", .uid = MUI_CMD_CONTROL_ALIGN_VCENTER },
	{ },
};

mui_menu_item_t m_control_menu[] = {
	{ .title = "Select Tool",
			.kcombo = MUI_GLYPH_SUBMENU,
			.submenu = m_select_tool_submenu },
	{ .title = "-", },
	{ .title = "Properties...", .uid = MUI_CMD_CONTROL_PROPS, .disabled = 1,
			.key_equ = MUI_KEY_EQU(MUI_MODIFIER_SUPER, 'E'),
			.kcombo = MUI_GLYPH_COMMAND "E" },
	{ .title = "Label Align", .disabled = 1,
			.kcombo = MUI_GLYPH_SUBMENU,
			.submenu = m_label_align_submenu },
	{ .title = "Align", .disabled = 1,
			.kcombo = MUI_GLYPH_SUBMENU,
			.submenu = m_align_submenu },
	{ .title = "-", },
	{ .title = "Bring to Front", .uid = MUI_CMD_CONTROL_BRING_TO_FRONT, .disabled = 1 },
	{ .title = "Send to Back", .uid = MUI_CMD_CONTROL_SEND_TO_BACK, .disabled = 1 },
	{ },
};

mui_menu_item_t m_dialog_menu[] = {
	{ .title = "New...", .uid = MUI_CMD_DIALOG_NEW, .disabled = 1 },
	{ .title = "Properties...", .uid = MUI_CMD_DIALOG_PROPS, .disabled = 1,
			.key_equ = MUI_KEY_EQU(MUI_MODIFIER_SUPER, 'I'),
			.kcombo = MUI_GLYPH_COMMAND "I" },
	{ .title = "-", },
	{ .title = "Test Dialog", .uid = MUI_CMD_DIALOG_TEST, .disabled = 1,
			.key_equ = MUI_KEY_EQU(MUI_MODIFIER_SUPER, 'T'),
			.kcombo = MUI_GLYPH_COMMAND "T" },
	{ .title = "-", },
	{ .title = "Enable Grid", .uid = MUI_CMD_DIALOG_GRID },
	{ .title = "Show Outlines", .uid = MUI_CMD_DIALOG_OUTLINES },
	{ .title = "Show Tab Order", .uid = MUI_CMD_DIALOG_TAB_ORDER },
	{ },
};

mui_menu_item_t m_windows_menu[] = {
	{ .title = "Toolbox", .uid = MUI_CMD_TOOLBOX },
	{ .title = "-", },
	{ },
};

#else // MUI_DLGE_MENUS_DEFINE

extern mui_menu_item_t m_color_apple_menu[];
extern mui_menu_item_t m_file_menu[];
extern mui_menu_item_t m_edit_menu[];
extern mui_menu_item_t m_control_menu[];
extern mui_menu_item_t m_dialog_menu[];
extern mui_menu_item_t m_windows_menu[];

#endif // MUI_DLGE_MENUS_DEFINE
