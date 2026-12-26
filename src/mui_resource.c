/*
 * mui_resource.c
 *
 * Copyright (C) 2024 Michel Pollet <buserror@gmail.com>
 *
 * SPDX-License-Identifier: MIT
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "mui/mui_resource.h"
#include "libfdt.h"

DECLARE_C_ARRAY(int, fdt_offset_array, 16);
IMPLEMENT_C_ARRAY(fdt_offset_array);

#define V(x) // x

const void *
mui_resource_get_fdt(
		const mui_resource_file_t *res)
{
	return res ? res->fdt : NULL;
}

mui_resource_file_t *
mui_resource_file_load_from_mem(
    const void *data,
    size_t size)
{
    if (fdt_check_header(data) != 0) {
        fprintf(stderr, "mui: invalid fdt header\n");
        return NULL;
    }
    mui_resource_file_t *res = calloc(1, sizeof(*res));
	res->size = size;
	res->fdt = malloc(res->size);
	memcpy(res->fdt, data, res->size);
    return res;
}

void
mui_resource_file_free(
    mui_resource_file_t *res)
{
	V(printf("%s %p\n", __func__, res);)
    if (res) {
		if (res->fdt)
			free(res->fdt);
        free(res);
	}
}

bool
mui_resource_node_iter_first(
    mui_resource_node_iter_t *iter,
    const mui_resource_file_t *res,
    const char *compatible)
{
    iter->res = res;
    iter->compatible = compatible;
    iter->offset = fdt_node_offset_by_compatible(res->fdt, -1, compatible);
    return iter->offset >= 0;
}

bool
mui_resource_node_iter_next(
    mui_resource_node_iter_t *iter)
{
    iter->offset = fdt_node_offset_by_compatible(
                        iter->res->fdt, iter->offset, iter->compatible);
    return iter->offset >= 0;
}

const char *
mui_resource_node_iter_get_name(
    const mui_resource_node_iter_t *iter)
{
    return fdt_get_name(iter->res->fdt, iter->offset, NULL);
}

int
mui_resource_copy_node_content_recursive_filtered( //
	const void *fdt_src,
	void	   *fdt_dst,
	int			src_offset,
	int			dest_offset,
	mui_fdt_copy_prop_filter_p filter)
{
	// Try to convert legacy geometry to 'bounds' property if 'bounds' doesn't exist.
	if (fdt_getprop(fdt_src, src_offset, "bounds", NULL) == NULL) {
		int len;
		const fdt32_t *w = fdt_getprop(fdt_src, src_offset, "width", &len);
		const fdt32_t *h = fdt_getprop(fdt_src, src_offset, "height", &len);
		const char *compat = fdt_getprop(fdt_src, src_offset, "compatible", &len);

		if (compat && strcmp(compat, "mui,dialog") == 0) {
			if (w && h) {
				fdt32_t bounds[4] = { cpu_to_fdt32(0), cpu_to_fdt32(0), *w, *h };
				fdt_setprop(fdt_dst, dest_offset, "bounds", bounds, sizeof(bounds));
			}
		} else {
			const fdt32_t *x = fdt_getprop(fdt_src, src_offset, "x", &len);
			const fdt32_t *y = fdt_getprop(fdt_src, src_offset, "y", &len);
			if (x && y && w && h) {
				fdt32_t bounds[4] = { *x, *y, *w, *h };
				int res = fdt_setprop(fdt_dst, dest_offset, "bounds", bounds, sizeof(bounds));
				if (res < 0) {
					fprintf(stderr, "fdt_setprop failed for bounds: %s\n", fdt_strerror(res));
					return res;
				}
			}
		}
	}
	// Copy properties
	int prop_off;
	fdt_for_each_property_offset(prop_off, fdt_src, src_offset)
	{
		int			len;
		const char *prop_name;
		const void *val =
			fdt_getprop_by_offset(fdt_src, prop_off, &prop_name, &len);
		if (val) {
			if (filter && !filter(prop_name))
				continue;
			int res = fdt_setprop(fdt_dst, dest_offset, prop_name, val, len);
			if (res < 0) {
				fprintf(stderr,
						"fdt_setprop failed for property '%s' on node '%s': %s\n",
						prop_name, fdt_get_name(fdt_dst, dest_offset, NULL),
						fdt_strerror(res));
				return res;
			}
		}
	}
	// Copy subnodes
	int sub_off;
	fdt_offset_array_t subnodes;
	fdt_offset_array_init(&subnodes);

	fdt_for_each_subnode(sub_off, fdt_src, src_offset) {
		fdt_offset_array_add(&subnodes, sub_off);
	}
	for (int i = subnodes.count - 1; i >= 0; i--) {
		sub_off = subnodes.e[i];
		const char *name = fdt_get_name(fdt_src, sub_off, NULL);
		int			new_sub_off = fdt_add_subnode(fdt_dst, dest_offset, name);
		if (new_sub_off < 0) {
			// Ignore if it exists already, we might be merging
			if (new_sub_off != -FDT_ERR_EXISTS) {
				fprintf(stderr,
						"fdt_add_subnode failed for %s: %s\n",
						name,
						fdt_strerror(new_sub_off));
				fdt_offset_array_free(&subnodes);
				return new_sub_off;
			}
			new_sub_off = fdt_subnode_offset(fdt_dst, dest_offset, name);
		}
		int res = mui_resource_copy_node_content_recursive_filtered(
			fdt_src, fdt_dst, sub_off, new_sub_off, filter);
		if (res < 0) {
			fdt_offset_array_free(&subnodes);
			return res;
		}
	}
	fdt_offset_array_free(&subnodes);
	return 0;
}

int
mui_resource_copy_node_content_recursive( //
	const void *fdt_src,
	void	   *fdt_dst,
	int			src_offset,
	int			dest_offset)
{
	return mui_resource_copy_node_content_recursive_filtered(
		fdt_src, fdt_dst, src_offset, dest_offset, NULL);
}
