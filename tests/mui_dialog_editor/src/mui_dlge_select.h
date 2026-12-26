/*
 * mui_dlge_select.h
 *
 * Copyright (C) 2024 Michel Pollet <buserror@gmail.com>
 *
 * SPDX-License-Identifier: MIT
 */
#pragma once

#include "mui.h"
#include "mui_document.h"
#include "mui_dlge_editor.h"
#include "mui_dialog_editor_cmds.h"

/*
 * This file contains functions related to control alignment and selection
 * in the dialog editor.
 */

/*
 * Align multiple controls based on a command
 * This is called from the main menubar action handler, it will
 * collect the selected controls from the front editor window and
 * align them.
 */
void
mui_dlge_do_control_align(
		mui_window_t *editor_win,
		uint32_t command);
/*
 * Change the text alignment of a control's label.
 * This is called from the main menubar action handler, it will
 * iterate over the selected controls and change the alignment of
 * their labels.
 */
void
mui_dlge_do_control_label_align(
		mui_window_t *editor_win,
		uint32_t command);

/*
 * Snap a point to the grid, if snap is enabled.
 */
void
mui_dlge_snap_pt(
		c2_pt_t *p,
		bool snap);
