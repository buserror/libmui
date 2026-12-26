/*
 * mui_resource_map.c
 *
 * Copyright (C) 2024 Michel Pollet <buserror@gmail.com>
 *
 * SPDX-License-Identifier: MIT
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dlfcn.h>
#include <sys/queue.h>

#include "miniz.h"
#include "mui.h"
#include "mui/mui_resource_map.h"
#include "mui/mui_resource.h"
#include "libfdt.h"

#define V(x) // x

typedef struct mui_resource_map_item_t {
	TAILQ_ENTRY(mui_resource_map_item_t) self;
	char * path;
	void * data;
	size_t size;
} mui_resource_map_item_t;

struct mui_resource_map_t {
	mz_zip_archive zip;
	TAILQ_HEAD(, mui_resource_map_item_t) items;
};

mui_resource_map_t *
mui_resource_map_init_from_file(
		const char * path)
{
	if (!path) return NULL;

	mui_resource_map_t * res = calloc(1, sizeof(*res));
	TAILQ_INIT(&res->items);

	if (!mz_zip_reader_init_file(&res->zip, path, 0)) {
		fprintf(stderr, "%s: failed to open zip in %s\n", __func__, path);
		free(res);
		return NULL;
	}

	printf("%s: found resources in %s\n", __func__, path);

	int file_count = (int)mz_zip_reader_get_num_files(&res->zip);
	for (int i = 0; i < file_count; i++) {
		mz_zip_archive_file_stat file_stat;
		if (!mz_zip_reader_file_stat(&res->zip, i, &file_stat))
			continue;

		printf("  %s (%llu bytes)\n", file_stat.m_filename, (unsigned long long)file_stat.m_uncomp_size);
	}

	return res;
}

mui_resource_map_t *
mui_resource_map_init_from_address(
		void * address)
{
	Dl_info info;
	if (!address || !dladdr(address, &info)) {
		fprintf(stderr, "%s: failed to find module location for address %p\n", __func__, address);
		return NULL;
	}
	V(printf("%s: address %p is in %s\n", __func__, address, info.dli_fname);)
	return mui_resource_map_init_from_file(info.dli_fname);
}

void
mui_resource_map_free(
		mui_resource_map_t * res)
{
	if (!res) return;
	mui_resource_map_item_t * item;
	while ((item = TAILQ_FIRST(&res->items))) {
		TAILQ_REMOVE(&res->items, item, self);
		free(item->path);
		free(item->data);
		free(item);
	}
	mz_zip_reader_end(&res->zip);
	free(res);
}

const void *
mui_resource_map_get(
		mui_resource_map_t * res,
		const char * path,
		size_t * size,
		uint32_t flags)
{
	if (!res || !path) return NULL;

	if (!(flags & MUI_RES_MAP_NOCACHE)) {
		mui_resource_map_item_t * item;
		TAILQ_FOREACH(item, &res->items, self) {
			if (strcmp(item->path, path) == 0) {
				if (size) *size = item->size;
				return item->data;
			}
		}
	}

	int i = mz_zip_reader_locate_file(&res->zip, path, NULL, 0);
	if (i < 0) return NULL;

	mz_zip_archive_file_stat file_stat;
	if (!mz_zip_reader_file_stat(&res->zip, i, &file_stat))
		return NULL;

	size_t s = file_stat.m_uncomp_size;
	void * data = mz_zip_reader_extract_to_heap(&res->zip, i, &s, 0);
	if (!data) return NULL;

	if (!(flags & MUI_RES_MAP_NOCACHE)) {
		mui_resource_map_item_t * item = calloc(1, sizeof(*item));
		item->path = strdup(path);
		item->data = data;
		item->size = s;
		TAILQ_INSERT_TAIL(&res->items, item, self);
	}
	if (size) *size = s;
	return data;
}

int
mui_resource_map_load_all(
		struct mui_t * 			ui,
		mui_resource_map_t * res)
{
	if (!ui || !res) return -1;

	int count = 0;
	int file_count = (int)mz_zip_reader_get_num_files(&res->zip);
	for (int i = 0; i < file_count; i++) {
		if (mz_zip_reader_is_file_a_directory(&res->zip, i))
			continue;

		mz_zip_archive_file_stat file_stat;
		if (!mz_zip_reader_file_stat(&res->zip, i, &file_stat))
			continue;

		const char * filename = file_stat.m_filename;
		size_t len = strlen(filename);
		if (len > 4 && strcmp(filename + len - 4, ".dtb") == 0) {
			size_t s = file_stat.m_uncomp_size;
			void * data = mz_zip_reader_extract_to_heap(&res->zip, i, &s, 0);
			if (data) {
				printf("%s: loading resource '%s' (%zu bytes)\n",
						__func__, filename, s);
				mui_resource_load_from_mem(ui, data, s);
				free(data);
				count++;
			}
		}
	}

	if (count > 0) {
		mui_resource_file_t *rf = mui_get_resource(ui);
		const void *fdt = rf ? mui_resource_get_fdt(rf) : NULL;
		if (fdt) {
			int root = 0;
			int node;
			printf("Loaded resources dump:\n");
			fdt_for_each_subnode(node, fdt, root) {
				const char *name = fdt_get_name(fdt, node, NULL);
				printf("  /%s\n", name);
				int sub;
				fdt_for_each_subnode(sub, fdt, node) {
					const char *subname = fdt_get_name(fdt, sub, NULL);
					printf("    /%s\n", subname);
				}
			}
		}
	}
	return count;
}