/*
 * mui_resource.h
 *
 * Copyright (C) 2024 Michel Pollet <buserror@gmail.com>
 *
 * SPDX-License-Identifier: MIT
 */
#pragma once

#include <mui/mui_types.h>

/*
 * This is a generic resource file loader, based on Flattened Device Tree
 * (FDT) files.
 * This allows to store various resources in a single file, and to load
 * them on demand.
 * The file is loaded in memory, and the fdt blob is parsed to find
 * the resources.
 */

struct mui_resource_file_t {
	void *		fdt;
	size_t 		size;
};
typedef struct mui_resource_file_t mui_resource_file_t;

/*
 * Get the FDT blob from a resource file handle.
 * This is for internal use only, application should not need this.
 */
const void *
mui_resource_get_fdt(
		const mui_resource_file_t *res);

/*
 * Load a resource file from a memory buffer.
 * The buffer is NOT copied, so it must remain valid for the lifetime of
 * the returned mui_resource_file_t.
 * Returns NULL on error.
 */
mui_resource_file_t *
mui_resource_file_load_from_mem(
    const void *data,
    size_t size);

/*
 * Free a resource file handle. This does NOT free the memory buffer
 * passed to mui_resource_file_load_from_mem().
 */
void
mui_resource_file_free(
    mui_resource_file_t *res);

typedef bool (*mui_fdt_copy_prop_filter_p)(
		const char *prop_name);

int
mui_resource_copy_node_content_recursive_filtered(
		const void *fdt_src, void *fdt_dst, int src_offset, int dest_offset,
		mui_fdt_copy_prop_filter_p filter);

int
mui_resource_copy_node_content_recursive(
		const void *fdt_src, void *fdt_dst, int src_offset, int dest_offset);

/*
 * Iterator for nodes with a specific 'compatible' string.
 */
typedef struct mui_resource_node_iter_t {
    const mui_resource_file_t * res;
    int                         offset;
    const char *                compatible;
} mui_resource_node_iter_t;

/*
 * Initializes an iterator to find nodes with a given 'compatible' string.
 * Returns true if a first node is found, false otherwise.
 */
bool
mui_resource_node_iter_first(
    mui_resource_node_iter_t *iter,
    const mui_resource_file_t *res,
    const char *compatible);

/*
 * Advances iterator to the next node with the same 'compatible' string.
 * Returns true if another node is found, false otherwise.
 */
bool
mui_resource_node_iter_next(
    mui_resource_node_iter_t *iter);

/*
 * Get the name of the node currently pointed to by the iterator.
 * The returned string is valid as long as the resource file is loaded.
 */
const char *
mui_resource_node_iter_get_name(
    const mui_resource_node_iter_t *iter);
