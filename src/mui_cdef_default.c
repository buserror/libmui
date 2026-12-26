/*
 * mui_cdef_default.c
 *
 * Copyright (C) 2024 Michel Pollet <buserror@gmail.com>
 *
 * SPDX-License-Identifier: MIT
 */
#include <stdio.h>
#include <string.h>
#include "mui.h"
#include "mui_priv.h"

bool
mui_cdef_default(
		struct mui_control_t * 	c,
		uint8_t 	what,
		void * 		param)
{
	switch (what) {
		case MUI_CDEF_GET_DESC: {
			mui_cdef_desc_t *desc = param;
			strcpy(desc->compatible, "mui,control");
			uint32_t uid = mui_control_get_uid(c);
			if (uid)
				snprintf(desc->id, sizeof(desc->id), "%4.4s", (char*)&uid);
			else
				desc->id[0] = 0;
			desc->bounds = c->frame;
			return true;
		}
		case MUI_CDEF_SERIALIZE: {
			mui_cdef_serialize_t *s = param;
			int res;
			res = fdt_setprop_string(s->fdt, s->node_offset, "compatible", s->desc.compatible);
			if (res < 0) return false;
			if (c->title) {
				res = fdt_setprop_string(s->fdt, s->node_offset, "label", c->title);
				if (res < 0) return false;
			}
			if (s->desc.id[0] && strncmp(s->desc.id, "____", 4) != 0) {
				res = fdt_setprop_string(s->fdt, s->node_offset, "id", s->desc.id);
				if (res < 0) return false;
			}
			if (c->key_equ.value) {
				res = fdt_setprop_u32(s->fdt, s->node_offset, "key_equ", c->key_equ.value);
				if (res < 0) return false;
			}
			if (c->uid_mask) {
				res = fdt_setprop_u32(s->fdt, s->node_offset, "uid_mask", c->uid_mask);
				if (res < 0) return false;
			}
			if (c->font && c->font->name) {
				res = fdt_setprop_string(s->fdt, s->node_offset, "font", c->font->name);
				if (res < 0) return false;
			}
			fdt32_t bounds[4] = {
				cpu_to_fdt32(s->desc.bounds.l),
				cpu_to_fdt32(s->desc.bounds.t),
				cpu_to_fdt32(c2_rect_width(&s->desc.bounds)),
				cpu_to_fdt32(c2_rect_height(&s->desc.bounds)),
			};
			res = fdt_setprop(s->fdt, s->node_offset, "bounds", bounds, sizeof(bounds));
			if (res < 0) return false;
			if (c->state == MUI_CONTROL_STATE_DISABLED) {
				res = fdt_setprop(s->fdt, s->node_offset, "disabled", NULL, 0);
				if (res < 0) return false;
			}
			return true;
			}

		default:
			break;
	}
	return false;
}
