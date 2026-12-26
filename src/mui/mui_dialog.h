/*
 * mui_dialog.h
 *
 * Copyright (C) 2024 Michel Pollet <buserror@gmail.com>
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <mui/mui_types.h>

struct mui_t;
struct mui_window_t;
struct mui_control_t;

/*
 * This is the 'production' side of creating dialogs from resources.
 * The editor creates the resources, this loads them.
 */

/*
 * Loads a dialog from the resource file in the mui_t instance.
 * The dialog is created hidden. The caller is responsible for showing it.
 * 'name' is the name of the dialog in the resource file.
 * 'flags' is reserved for future use.
 * 'instance_size' is the size of the instance to allocate (0 for default).
 */
mui_window_t *
mui_dialog_load(
		struct mui_t *	ui,
		const char *	name,
		uint32_t 		flags,
		uint32_t 		instance_size);

/*
 * Loads a dialog from a FDT blob.
 * The dialog is created hidden. The caller is responsible for showing it.
 * 'fdt' is the fdt blob.
 * 'name' is the name of the dialog in the resource file.
 * 'flags' can be used to override window flags, e.g. to make it modal.
 * 'instance_size' is the size of the instance to allocate (0 for default).
 */
mui_window_t *
mui_dialog_load_from_fdt(
		struct mui_t *	ui,
		const void *	fdt,
		const char *	name,
		uint32_t 		flags,
		uint32_t 		instance_size);

/*
 * Serialize a window and its controls to a FDT blob.
 * The returned blob must be freed by the caller.
 * The size of the blob is returned in size_p.
 */
void *
mui_dialog_save_to_fdt(
		struct mui_window_t *win,
		const char *dialog_name,
		size_t *size_p);
/*
 * Serialize a window and its controls to a DTS source string.
 * The returned string must be freed by the caller.
 */
char *
mui_dialog_save_to_dts(
		struct mui_window_t *win,
		const char *dialog_name);

/*
 * This is a helper function to populate a window with controls from a
 * FDT blob. It is used by the dialog editor and the dialog loader.
 * 'win' is the window to populate.
 * 'fdt' is the FDT blob.
 * 'controls_node_offset' is the offset of the 'controls' node in the FDT.
 * 'control_cb' is an optional callback that is called for each control created.
 * 'cb_param' is an optional parameter for the callback.
 */
typedef void (*mui_dialog_control_cb)(
				mui_control_t *c, int fdt_offset, void *param);
int
mui_dialog_populate_controls(
		struct mui_window_t *win,
		const void *fdt,
		int controls_node_offset,
		mui_dialog_control_cb control_cb,
		void *cb_param);
