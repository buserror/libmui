/*
 * mui_dlge_palette.h
 *
 * Copyright (C) 2024 Michel Pollet <buserror@gmail.com>
 *
 * SPDX-License-Identifier: MIT
 */
#pragma once

#include "mui.h"

mui_window_t *
mui_dlge_get_palette(
		mui_t *mui);

uint32_t
mui_dlge_palette_get_selected_tool(
		mui_window_t *win);

void
mui_dlge_palette_set_selected_tool(
		mui_window_t *win,
		uint32_t tool_uid);
