/*
 * mui_font.c
 *
 * Copyright (C) 2023 Michel Pollet <buserror@gmail.com>
 *
 * SPDX-License-Identifier: MIT
 */

#include <stdio.h>
#include <stdlib.h>
#include <ctype.h>
#include <pixman.h>

#define STB_TRUETYPE_IMPLEMENTATION
#define STB_TTC_IMPLEMENTATION
#include "stb_ttc.h"

#include "mui.h"
#include "fonts/mui_main_font.h"
#include "fonts/mui_icon_font.h"

// "Narrow style" reduces the advance by this factor
// Not the 'space' characters are reduced even more (twice that)
#define MUI_NARROW_ADVANCE_FACTOR	0.92
// Interline factor for compact text
#define MUI_COMPACT_FACTOR 			0.85

// Outline thickness in pixels
#define MUI_OUTLINE_THICKNESS		1.0f
// Padding for SDF generation, must be > thickness
#define SDF_PADDING					5
// Value for pixels on the edge of the glyph in the SDF
#define ON_EDGE_VALUE				128
// SDF scale, how many SDF units per screen pixel. Higher values give
// more precision to the distance field.
#define PIXEL_DIST_SCALE			(64.0f)

IMPLEMENT_C_ARRAY(mui_glyph_array);
IMPLEMENT_C_ARRAY(mui_glyph_line_array);

static void _mui_font_render_outline_to_cache(mui_font_t *font, stb_ttc_g *dst_g, float scale);
static void _mui_font_render_italic_to_cache(mui_font_t *font, stb_ttc_g *dst_g, float scale);

static mui_ttf_t *
_mui_ttf_find(
	mui_t *ui,
	const char *name)
{
	mui_ttf_t *t;
	TAILQ_FOREACH(t, &ui->ttfs, self) {
		if (!strcmp(t->name, name))
			return t;
	}
	return NULL;
}

static mui_ttf_t *
_mui_ttf_from_mem(
	mui_t *ui,
	const char *name,
	const void *font_data,
	uint font_size)
{
	mui_ttf_t *t = _mui_ttf_find(ui, name);
	if (t) return t;
	t = calloc(1, sizeof(*t));
	t->name = strdup(name);
	t->font_data = (void*)font_data;
	t->font_size = font_size;
	TAILQ_INSERT_TAIL(&ui->ttfs, t, self);
	return t;
}

void
mui_font_alias_add(
		struct mui_t *	ui,
		const char *	alias,
		const char *	target)
{
	mui_font_alias_t *a;
	TAILQ_FOREACH(a, &ui->font_aliases, self) {
		if (!strcmp(a->alias, alias)) {
			free(a->target);
			a->target = strdup(target);
			return;
		}
	}
	a = calloc(1, sizeof(*a));
	a->alias = strdup(alias);
	a->target = strdup(target);
	TAILQ_INSERT_TAIL(&ui->font_aliases, a, self);
}

static const char *
_mui_font_alias_resolve(
	mui_t *ui,
	const char *name)
{
	mui_font_alias_t *a;
	TAILQ_FOREACH(a, &ui->font_aliases, self) {
		if (!strcmp(a->alias, name))
			return _mui_font_alias_resolve(ui, a->target);
	}
	return name;
}

mui_font_t *
mui_font_find(
	mui_t *ui,
	const char *name,
	uint32_t style)
{
	mui_font_t *f;
	uint32_t req_style = style & MUI_TEXT_STYLE_MASK;

	char family[64] = "";
	uint size = 0;
	char style_str[16] = "";

	const char * colon = strchr(name, ':');
	if (colon) {
		int len = colon - name;
		if (len > 63) len = 63;
		strncpy(family, name, len);
		family[len] = 0;
		colon++;
		if (isdigit(*colon)) {
			size = atoi(colon);
			const char * colon2 = strchr(colon, ':');
			if (colon2) {
				strncpy(style_str, colon2 + 1, sizeof(style_str)-1);
			}
		} else {
			strncpy(style_str, colon, sizeof(style_str)-1);
		}
	} else {
		strncpy(family, name, sizeof(family)-1);
	}

	uint32_t parsed_style = 0;
	for (int i = 0; style_str[i]; i++) {
		switch (tolower(style_str[i])) {
			case 'b': parsed_style |= MUI_TEXT_STYLE_BOLD; break;
			case 'u': parsed_style |= MUI_TEXT_STYLE_ULINE; break;
			case 'o': parsed_style |= MUI_TEXT_STYLE_OUTLINE; break;
			case 'i': parsed_style |= MUI_TEXT_STYLE_ITALIC; break;
			case 'n': parsed_style |= MUI_TEXT_STYLE_NARROW; break;
		}
	}
	uint32_t total_style = req_style | parsed_style;

	TAILQ_FOREACH(f, &ui->fonts, self) {
		if (!strcmp(f->name, name) && f->style == total_style)
			return f;
	}

	const char *resolved = _mui_font_alias_resolve(ui, family);
	mui_ttf_t *ttf = _mui_ttf_find(ui, resolved);
	if (!ttf)
		return NULL;

	if (size == 0) {
		TAILQ_FOREACH(f, &ui->fonts, self) {
			if (f->ttf == ttf && (f->flags & MUI_FONT_DEFAULT)) {
				size = f->size;
				break;
			}
		}
		if (size == 0) size = 12;
	}

	f = calloc(1, sizeof(*f));
	f->name = strdup(name);
	f->ttf = ttf;
	f->size = size;
	f->style = total_style;
	stb_ttc_LoadFont(&f->ttc, ttf->font_data, ttf->font_size);
	TAILQ_INSERT_TAIL(&ui->fonts, f, self);
	return f;
}

static void
_mui_font_pixman_prep(
	mui_font_t *f)
{
	f->font.pix.bpp = 8;
	f->font.pix.size.x = f->ttc.p_stride;
	f->font.pix.size.y = f->ttc.p_height;
	f->font.pix.row_bytes = f->ttc.p_stride;
	f->font.pix.pixels = f->ttc.pixels;
}

mui_font_t *
mui_font_from_mem(
		mui_t *ui,
		const char *name,
		uint size,
		const void *font_data,
		uint font_size )
{
	mui_ttf_t *ttf = _mui_ttf_from_mem(ui, name, font_data, font_size);
	mui_font_t *f = calloc(1, sizeof(*f));
	f->name = strdup(name);
	f->size = size;
	f->ttf = ttf;
	f->flags = MUI_FONT_DEFAULT;
	stb_ttc_LoadFont(&f->ttc, ttf->font_data, ttf->font_size);
	TAILQ_INSERT_TAIL(&ui->fonts, f, self);
	return f;
}

void
mui_font_init(
		mui_t *ui)
{
	mui_font_from_mem(ui, "main", 28,
			mui_main_font, mui_main_font_len);
	mui_font_from_mem(ui, "icon_large", 96,
			mui_icon_font, mui_icon_font_len);
	mui_font_from_mem(ui, "icon_small", 30,
			mui_icon_font, mui_icon_font_len);
}

void
mui_font_dispose(
		mui_t *ui)
{
	mui_font_t *f;
	while ((f = TAILQ_FIRST(&ui->fonts))) {
		TAILQ_REMOVE(&ui->fonts, f, self);
		stb_ttc_Free(&f->ttc);
		mui_drawable_dispose(&f->font);
		free(f->name);
		free(f);
	}
	mui_ttf_t *t;
	while ((t = TAILQ_FIRST(&ui->ttfs))) {
		TAILQ_REMOVE(&ui->ttfs, t, self);
		free(t->name);
		free(t);
	}
	mui_font_alias_t *a;
	while ((a = TAILQ_FIRST(&ui->font_aliases))) {
		TAILQ_REMOVE(&ui->font_aliases, a, self);
		free(a->alias);
		free(a->target);
		free(a);
	}
}

int
mui_font_text_measure(
		mui_font_t *font,
		const char *text,
		stb_ttc_measure *m )
{
	if (!text || !*text) {
		if (m) memset(m, 0, sizeof(*m));
		return 0;
	}
	struct stb_ttc_info * ttc = &font->ttc;
	float scale = stbtt_ScaleForPixelHeight(&ttc->font, font->size);
	int w = stb_ttc_MeasureText(ttc, scale, text, m);
	return w;
}


void
mui_font_text_draw(
		mui_font_t *font,
		mui_drawable_t *dr,
		c2_pt_t where,
		const char *text,
		uint text_len,
		mui_color_t color)
{
	if (!text || (!text_len && !*text))
		return;
	struct stb_ttc_info * ttc = &font->ttc;
	uint state = 0;
	float scale = stbtt_ScaleForPixelHeight(&ttc->font, font->size);
	double xpos = 0;
	uint last = 0;
	uint cp = 0;

	if (!text_len)
		text_len = strlen(text);
	mui_drawable_t * src = &font->font;
	mui_drawable_t * dst = dr;

	pixman_color_t pc = PIXMAN_COLOR(color);
	pixman_image_t * fill = pixman_image_create_solid_fill(&pc);

	where.y += ttc->ascent * scale;
	for (uint ch = 0; text[ch] && ch < text_len; ch++) {
		if (stb_ttc__UTF8_Decode(&state, &cp, text[ch]) != UTF8_ACCEPT)
			continue;
		if (last) {
			int kern = scale * stb_ttc__CodepointsGetKerning(ttc, last, cp);
			xpos += kern;
		}
		last = cp;
		int gl = stb_ttc__CodepointGetGlyph(ttc, cp);
		if (gl == -1)
			continue;
		stb_ttc_g *gc = stb_ttc__ScaledGlyphGetCache(ttc, gl, scale);
		if (!gc)
			continue;
		if (gc->p_y == (unsigned short)-1) {
			if (font->style & MUI_TEXT_STYLE_OUTLINE)
				_mui_font_render_outline_to_cache(font, gc, scale);
			else if (font->style & MUI_TEXT_STYLE_ITALIC)
				_mui_font_render_italic_to_cache(font, gc, scale);
			else
				stb_ttc__ScaledGlyphRenderToCache(ttc, gc);
		}
//		int pxpos = gc->x0 + ((xpos + gc->lsb) * scale);
		int pxpos = where.x + gc->x0 + ((xpos + 0) * scale);
	//	if (gc->lsb)
	//		printf("glyph %3d : %04x:%c lsb %d\n", ch, cp, cp < 32 ? '.' : cp, gc->lsb);

		int ph = gc->y1 - gc->y0;
		int pw = gc->x1 - gc->x0;
		_mui_font_pixman_prep(font);
		pixman_image_composite32(
				PIXMAN_OP_OVER,
				fill,
				mui_drawable_get_pixman(src),
				mui_drawable_get_pixman(dst),
				0, 0, gc->p_x, gc->p_y,
				pxpos, where.y + gc->y0, pw, ph);
		xpos += gc->advance;
	}
	pixman_image_unref(fill);
}

static void
_mui_font_pixman_prep_outline(
	mui_font_t *f)
{
	struct stb_ttc_info * ttc = &f->ttc;
	mui_drawable_t * dr = &f->font;
	dr->pix.bpp = 8;
	dr->pix.size.x = ttc->p_stride;
	dr->pix.size.y = ttc->p_height;
	dr->pix.row_bytes = ttc->p_stride;
	dr->pix.pixels = ttc->pixels;
}

// Renders an outline of a glyph to the cache using SDF.
static void
_mui_font_render_outline_to_cache(
		mui_font_t *font,
		stb_ttc_g *dst_g,
		float scale)
{
	struct stb_ttc_info *fi = &font->ttc;
	int sdf_w, sdf_h, sdf_xoff, sdf_yoff;
	unsigned char *sdf_bitmap = stbtt_GetGlyphSDF(&font->ttc.font, scale,
			dst_g->glyph, SDF_PADDING, ON_EDGE_VALUE, PIXEL_DIST_SCALE,
			&sdf_w, &sdf_h, &sdf_xoff, &sdf_yoff);

	if (!sdf_bitmap)
		return;
	// Update glyph cache metrics for the outline glyph
	dst_g->x0 = sdf_xoff;
	dst_g->y0 = sdf_yoff;
	dst_g->x1 = sdf_xoff + sdf_w;
	dst_g->y1 = sdf_yoff + sdf_h;

	// Place into texture atlas (the ttc_outline cache)
	int wt = dst_g->x1 - dst_g->x0;
	wt = (wt + 3) & ~3;
	unsigned int ht = dst_g->y1 - dst_g->y0;
	// find the new horizontal position for glyph, "wrap" next line if needed
	if (fi->p_line_x + wt > fi->p_stride) {
		fi->p_line_x = 0;
		fi->p_line_y += fi->p_line_height;
		fi->p_line_height = 0;
	}
	if (ht > fi->p_line_height)
		fi->p_line_height = ht;
	// reallocate the pixel cache to accommodate more lines, if needed
	if (fi->p_line_y + ht > fi->p_height) {
		int add = fi->p_line_y + ht - fi->p_height;
		fi->pixels = realloc(fi->pixels, (fi->p_height + add) * fi->p_stride);
		memset(fi->pixels + (fi->p_height * fi->p_stride), 0,
				add * fi->p_stride);
		fi->p_height += add;
	}
	dst_g->p_x = fi->p_line_x;
	dst_g->p_y = fi->p_line_y;

	// Convert SDF to outline bitmap and copy to cache
	uint8_t *dst_base = fi->pixels + (dst_g->p_y * fi->p_stride) + dst_g->p_x;
	float lower_bound = ON_EDGE_VALUE - PIXEL_DIST_SCALE * MUI_OUTLINE_THICKNESS;
	float aa_spread = PIXEL_DIST_SCALE * 0.5; // antialias over half a pixel distance

	for (int y = 0; y < sdf_h; y++) {
		for (int x = 0; x < sdf_w; x++) {
			float sdf_val = sdf_bitmap[y * sdf_w + x];
			float t = (sdf_val - (lower_bound - aa_spread)) / (2.0f * aa_spread);
			if (t < 0.0f) t = 0.0f;
			if (t > 1.0f) t = 1.0f;
			float u = (sdf_val - (ON_EDGE_VALUE - aa_spread)) / (2.0f * aa_spread);
			if (u < 0.0f) u = 0.0f;
			if (u > 1.0f) u = 1.0f;
			float alpha = (t - u) * 255.0f;
			if (alpha < 0.0f) alpha = 0.0f;
			if (alpha > 255.0f) alpha = 255.0f;

			dst_base[y * fi->p_stride + x] = (uint8_t)alpha;
		}
	}
	stbtt_FreeSDF(sdf_bitmap, NULL);
	// We dirtied the pixels, so we need to tell pixman to re-hash
	font->font._pix_hash = NULL;
	fi->p_line_x += wt;
}

static void
_mui_font_pixman_prep_italic(
	mui_font_t *f)
{
	struct stb_ttc_info * ttc = &f->ttc;
	mui_drawable_t * dr = &f->font;
	dr->pix.bpp = 8;
	dr->pix.size.x = ttc->p_stride;
	dr->pix.size.y = ttc->p_height;
	dr->pix.row_bytes = ttc->p_stride;
	dr->pix.pixels = ttc->pixels;
}

static void
_mui_font_render_italic_to_cache(
		mui_font_t *font,
		stb_ttc_g *dst_g,
		float scale)
{
	struct stb_ttc_info *fi = &font->ttc;
	stbtt_vertex *vertices;
	int num_verts = stbtt_GetGlyphShape(&font->ttc.font, dst_g->glyph, &vertices);
	if (!num_verts) {
		dst_g->x0 = dst_g->x1 = dst_g->y0 = dst_g->y1 = 0;
		dst_g->p_x = dst_g->p_y = 0;
		return;
	}

	float skew = 0.25f; // Skew factor for italics
	int min_x = 1000000, max_x = -1000000;
	int min_y = 1000000, max_y = -1000000;

	for (int i = 0; i < num_verts; i++) {
		vertices[i].x += (short)(vertices[i].y * skew);
		vertices[i].cx += (short)(vertices[i].cy * skew);
		vertices[i].cx1 += (short)(vertices[i].cy1 * skew);

		if (vertices[i].x < min_x) min_x = vertices[i].x;
		if (vertices[i].x > max_x) max_x = vertices[i].x;
		if (vertices[i].y < min_y) min_y = vertices[i].y;
		if (vertices[i].y > max_y) max_y = vertices[i].y;
	}

	// Calculate bounds manually because we modified the shape
	dst_g->x0 = floor(min_x * scale);
	dst_g->y0 = floor(-max_y * scale);
	dst_g->x1 = ceil(max_x * scale);
	dst_g->y1 = ceil(-min_y * scale);

	int wt = dst_g->x1 - dst_g->x0;
	wt = (wt + 3) & ~3;
	unsigned int ht = dst_g->y1 - dst_g->y0;

	if (fi->p_line_x + wt > fi->p_stride) {
		fi->p_line_x = 0;
		fi->p_line_y += fi->p_line_height;
		fi->p_line_height = 0;
	}
	if (ht > fi->p_line_height)
		fi->p_line_height = ht;
	if (fi->p_line_y + ht > fi->p_height) {
		int add = fi->p_line_y + ht - fi->p_height;
		fi->pixels = realloc(fi->pixels, (fi->p_height + add) * fi->p_stride);
		memset(fi->pixels + (fi->p_height * fi->p_stride), 0, add * fi->p_stride);
		fi->p_height += add;
	}
	dst_g->p_x = fi->p_line_x;
	dst_g->p_y = fi->p_line_y;

	stbtt__bitmap gbm;
	gbm.pixels = fi->pixels + (dst_g->p_y * fi->p_stride) + dst_g->p_x;
	gbm.w = dst_g->x1 - dst_g->x0;
	gbm.h = dst_g->y1 - dst_g->y0;
	gbm.stride = fi->p_stride;

	for (int r = 0; r < gbm.h; r++) {
		memset(gbm.pixels + r * gbm.stride, 0, gbm.w);
	}

	if (gbm.w && gbm.h)
		stbtt_Rasterize(&gbm, 0.35f, vertices, num_verts, scale, scale, 0, 0, dst_g->x0, dst_g->y0, 1, NULL);

	stbtt_FreeShape(&font->ttc.font, vertices);
	font->font._pix_hash = NULL;
	fi->p_line_x += wt;
}

void
mui_font_measure(
		mui_font_t *font,
		c2_rect_t bbox,
		const char *text,
		uint text_len,
		mui_glyph_line_array_t *lines,
		mui_text_e flags)
{
	flags |= font->style;
	c2_rect_normalize(&bbox);	struct stb_ttc_info * ttc = &font->ttc;
	uint state = 0;
	float scale = stbtt_ScaleForPixelHeight(&ttc->font, font->size);
	uint last = 0;
	uint cp = 0;
	int debug = flags & MUI_TEXT_DEBUG;

	if (!text_len)
		text_len = strlen(text);
	//debug = !strncmp(text, "Titan", 5) || !strcmp(text, "Driver");
	if (debug)
		printf("Measure text %s\n", text);
	lines->margin_left = c2_rect_width(&bbox);
	lines->margin_right = 0;
	lines->height = 0;
	c2_pt_t where = {};
	uint ch = 0;
	int wrap_chi = 0;
	int wrap_w = 0;
	int wrap_count = 0;
	float compact = flags & MUI_TEXT_ALIGN_COMPACT ?
						MUI_COMPACT_FACTOR : 1.0;
	float narrow = flags & MUI_TEXT_STYLE_NARROW ?
						MUI_NARROW_ADVANCE_FACTOR : 1.0;
	float narrow_space = flags & MUI_TEXT_STYLE_NARROW ?
						narrow * 0.9 : 1.0;
	mui_glyph_array_t * line = NULL;
	do {
		const mui_glyph_array_t zero = {};
		mui_glyph_line_array_push(lines, zero);
		line = &lines->e[lines->count - 1];
		line->x = 0;
		line->t = where.y;
		where.y += (ttc->ascent * compact) * scale;
		line->b = where.y - (ttc->descent * scale);
		line->y = where.y;
		line->w = 0;
		wrap_chi = ch;
		wrap_w = 0;
		wrap_count = 0;
		if (debug)
			printf("line %d y:%3d ch:%3d\n", lines->count,
						line->y, ch);
		for (; ch < text_len && text[ch]; ch++) {
			if (stb_ttc__UTF8_Decode(&state, &cp, text[ch]) != UTF8_ACCEPT)
				continue;
			if (last) {
				int kern = scale * stb_ttc__CodepointsGetKerning(ttc, last, cp);
				line->w += kern;
			}
			last = cp;
			if (debug) printf("  glyph ch:%3d : %04x:%c S:%d L:%2d:%2d\n",
				ch, cp, cp < 32 ? '.' : cp, state,
						lines->count-1, line->count);
			if (cp == '\n') {
				mui_glyph_t g = {
					.glyph = cp,
					.pos = ch,
					.index = -1,
					.x = (line->w * scale),
					.w = 0,
				};
				mui_glyph_array_push(line, g);
				line->line_break = true;
				ch++;
				break;
			}
			if (isspace(cp)) {
				wrap_chi 	= ch;
				wrap_w 		= line->w;
				wrap_count 	= line->count;
			}
			int gl = stb_ttc__CodepointGetGlyph(ttc, cp);
			if (gl == -1)
				continue;
			stb_ttc_g *gc = stb_ttc__ScaledGlyphGetCache(ttc, gl, scale);
			if (!gc)
				continue;
			if (gc->p_y == (unsigned short)-1) {
				if (font->style & MUI_TEXT_STYLE_OUTLINE)
					_mui_font_render_outline_to_cache(font, gc, scale);
				else if (font->style & MUI_TEXT_STYLE_ITALIC)
					_mui_font_render_italic_to_cache(font, gc, scale);
				else
					stb_ttc__ScaledGlyphRenderToCache(ttc, gc);
			}
			float advance = gc->advance * narrow;
			// we make spaces even narrower (if narrow style is on)
			if (cp == ' ')
				advance *= narrow_space;
			// if line has content already, check for overflow. This prevents
			// an infinite loop if a single glyph is wider than the bbox.
			if (line->count && (((line->w + advance) * scale) > c2_rect_width(&bbox))) {
				if (wrap_count) {
					ch = wrap_chi + 1;
					line->count = wrap_count;
					line->w = wrap_w;
				}
				break;
			}
			mui_glyph_t g = {
				.glyph = cp,
				.pos = ch,
				.index = gc->index,
				.x = (line->w * scale) + gc->x0,
				.w = advance * scale,
			};
			mui_glyph_array_push(line, g);
	//		printf("\tPUSH[%2d] glyph %3d : %04x:%c x:%3d w:%3d\n",
	//					line->count - 1, g.pos, text[g.pos], text[g.pos],
	//					g.x, g.w);
			line->w += advance;
		};
	// zero terminate the line, so there is a marker at the end
		mui_glyph_t g = {
			.glyph = 0,
			.pos = ch,
			.x = (line->w) * scale,
		};
		mui_glyph_array_push(line, g);
		line->count--;
		where.y += -ttc->descent * scale;
	} while (ch < text_len || (ch == text_len && line->line_break));
	/*
	 * Finalise the lines, calculate the total height, and the margins
	 * Margins are the minimal x and maximal x of the lines
	 */
	for (uint i = 0; i < lines->count; i++) {
		mui_glyph_array_t * line = &lines->e[i];
		lines->height = line->y - (ttc->descent * scale);
		line->w *= scale;
	}

	int ydiff = 0;
	if (flags & MUI_TEXT_ALIGN_MIDDLE) {
		ydiff = (c2_rect_height(&bbox) - (int)lines->height) / 2;
	} else if (flags & MUI_TEXT_ALIGN_BOTTOM) {
		ydiff = c2_rect_height(&bbox) - (int)lines->height;
	}
	if (debug)
		printf("box height is %d/%d ydiff:%d\n",
				lines->height, c2_rect_height(&bbox), ydiff);
	for (uint i = 0; i < lines->count; i++) {
		mui_glyph_array_t * line = &lines->e[i];
		line->y += ydiff;
		if (i == lines->count - 1)	// last line is always a break
			line->line_break = true;
		if (flags & MUI_TEXT_ALIGN_RIGHT) {
			line->x = c2_rect_width(&bbox) - line->w;
		} else if (flags & MUI_TEXT_ALIGN_CENTER) {
			line->x = (c2_rect_width(&bbox) - line->w) / 2;
		} else if (flags & MUI_TEXT_ALIGN_FULL) {
			line->x = 0;
			if (line->count > 1 && !line->line_break) {
				float space = (c2_rect_width(&bbox) - line->w) / (line->count - 1);
				for (uint ci = 1; ci < line->count; ci++)
					line->e[ci].x += ci * space;
			}
		}
		if (line->x < (int)lines->margin_left)
			lines->margin_left = line->x;
		if (line->x + line->w > lines->margin_right)	// last x
			lines->margin_right = line->x + line->w;
		if (debug)
			printf("  line %d y:%3d size %3d width %.2f\n", i,
					line->y, line->count, line->w);
	}
}

void
mui_font_measure_clear(
		mui_glyph_line_array_t *lines)
{
	if (!lines)
		return;
	for (uint i = 0; i < lines->count; i++) {
		mui_glyph_array_t * line = &lines->e[i];
		mui_glyph_array_free(line);
	}
	mui_glyph_line_array_free(lines);
}


void
mui_font_measure_draw(
		mui_font_t *font,
		mui_drawable_t *dr,
		c2_rect_t bbox,
		mui_glyph_line_array_t *lines,
		mui_color_t color,
		mui_text_e flags)
{
	flags |= font->style;
	pixman_color_t pc = PIXMAN_COLOR(color);
	pixman_image_t * fill = pixman_image_create_solid_fill(&pc);
	struct stb_ttc_info * ttc = &font->ttc;
	mui_drawable_t * src = &font->font;
	_mui_font_pixman_prep(font);
	mui_drawable_t * dst = dr;

	for (uint li = 0; li < lines->count; li++) {
		mui_glyph_array_t * line = &lines->e[li];
		int lastu = line->x;
		for (uint ci = 0; ci < line->count; ci++) {
			uint cache_index = line->e[ci].index;
			if (line->e[ci].glyph < ' ')
				continue;
			stb_ttc_g *gc = &ttc->glyph[cache_index];
			float pxpos = line->e[ci].x;
			int ph = gc->y1 - gc->y0;
			int pw = gc->x1 - gc->x0;

			pixman_image_composite32(PIXMAN_OP_OVER, fill,
							mui_drawable_get_pixman(src),
							mui_drawable_get_pixman(dst),
							0, 0, gc->p_x, gc->p_y,
							bbox.l + line->x + pxpos,
							bbox.t + line->y + gc->y0, pw, ph);

			if (!(flags & MUI_TEXT_STYLE_OUTLINE)) {
				/*
				 * For 'cheap' bold, we just draw the glyph again over the
				 * same position, but shifted by one pixel in x.
				 * Works surprisingly well!
				 */
				if (flags & MUI_TEXT_STYLE_BOLD) {
					pixman_image_composite32(PIXMAN_OP_OVER, fill,
									mui_drawable_get_pixman(src),
									mui_drawable_get_pixman(dst),
									0, 0, gc->p_x, gc->p_y,
									bbox.l + line->x + pxpos + 1,
									bbox.t + line->y + gc->y0, pw, ph);
				}
			}
			/*
			 * Underline is very primitive, it just draws a line
			 * under the glyphs, but it's enough for now. Skips the
			 * ones with obvious descenders. This is far from perfect
			 * obviously but it's a start.
			 */
			if (flags & MUI_TEXT_STYLE_ULINE) {
				// don't draw under glyphs like qpygj etc
				bool draw_underline = gc->y1 <= 2;
				if (draw_underline) {
					c2_rect_t u = C2_RECT(
									bbox.l + lastu,
									bbox.t + line->y + 2,
									bbox.l + line->x + pxpos + pw,
									bbox.t + line->y + 3);
					pixman_image_fill_boxes(PIXMAN_OP_OVER,
									mui_drawable_get_pixman(dst),
									&pc, 1, (pixman_box32_t*)&u);
				}
				lastu = line->x + pxpos + pw;
			}
		}
	}
	pixman_image_unref(fill);
}
void
mui_font_textbox(
		mui_font_t *font,
		mui_drawable_t *dr,
		c2_rect_t bbox,
		const char *text,
		uint text_len,
		mui_color_t color,
		mui_text_e flags)
{
	flags |= font->style;
	mui_glyph_line_array_t lines;
	mui_glyph_line_array_init(&lines);

	if (!text_len)
		text_len = strlen(text);

	mui_font_measure(font, bbox, text, text_len, &lines, flags);
	mui_font_measure_draw(font, dr, bbox, &lines, color, flags);
	mui_font_measure_clear(&lines);
}
