/*
 * mui_dialog_props.h
 *
 * Copyright (C) 2024 Michel Pollet <buserror@gmail.com>
 *
 * SPDX-License-Identifier: MIT
 */
#pragma once

#include "mui.h"
#include "mui_document.h"

void
mui_dialog_props_open(
		mui_t *ui,
		mui_document_t *doc,
		const char *dialog_name); // NULL to create new dialog
