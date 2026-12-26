/*
 * mui_debug.h
 *
 * Copyright (C) 2024 Michel Pollet <buserror@gmail.com>
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include "mui/mui_types.h"

struct mui_t;

/*
 * Initialize the debug subsystem. This will register a hotkey
 * (SUPER-SHIFT-F7) that opens a debug popup menu.
 */
void
mui_debug_init(
		struct mui_t *ui);

/*
 * Handle debug-related events. Returns true if the event was handled.
 */
bool
mui_debug_handle_event(
		struct mui_t *ui,
		mui_event_t *ev);
