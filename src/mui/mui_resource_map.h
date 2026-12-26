/*
 * mui_resource_map.h
 *
 * Copyright (C) 2024 Michel Pollet <buserror@gmail.com>
 *
 * SPDX-License-Identifier: MIT
 */

#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>

struct mui_t;
typedef struct mui_resource_map_t mui_resource_map_t;

enum {
	MUI_RES_MAP_NOCACHE = (1 << 0),
};

/*
 * Load resources (ZIP file) attached to the specified file.
 * Returns a resource map handle, or NULL on error.
 */
mui_resource_map_t *
mui_resource_map_init_from_file(
		const char * path);

/*
 * Load resources (ZIP file) attached to the shared object/executable containing
 * the given address (typically a function pointer like plugin's _init or main).
 */
mui_resource_map_t *
mui_resource_map_init_from_address(
		void * address);

void
mui_resource_map_free(
		mui_resource_map_t * map);

/*
 * Get a resource from the map.
 * 'path' is the filename in the zip.
 * 'size' is a pointer to receive the size of the resource.
 * 'flags' can be MUI_RES_MAP_NOCACHE.
 * Returns a pointer to the resource data, or NULL if not found.
 * If cached, the pointer is valid until the map is freed.
 * If NOCACHE, the pointer must be freed by the caller.
 */
const void *
mui_resource_map_get(
		mui_resource_map_t * map,
		const char * path,
		size_t * size,
		uint32_t flags);

/*
 * Load all .dtb files found in the resource map into the mui_t instance.
 * This merges them with any existing resources.
 * Returns the number of files loaded.
 */
int
mui_resource_map_load_all(
		struct mui_t * 			ui,
		mui_resource_map_t * map);
