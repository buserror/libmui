/*
 * mui_shell.c
 *
 * Copyright (C) 2023 Michel Pollet <buserror@gmail.com>
 *
 * SPDX-License-Identifier: MIT
 */
#define MUI_HAS_XCB 1
#define MUI_HAS_XKB 1

#if MUI_HAS_XCB
#include <sys/stat.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <libgen.h>
#include <ctype.h>
#include <fcntl.h>
#include <dlfcn.h>
#include <dirent.h>
#include <math.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/inotify.h>

#include <sys/ipc.h>
#include <sys/shm.h>
#include <xcb/xcb.h>
#include <xcb/shm.h>
#include <xcb/xcb_image.h>

#if MUI_HAS_XKB
#include <xcb/xkb.h>
#include <xkbcommon/xkbcommon.h>
#include <xkbcommon/xkbcommon-x11.h>
#include <xkbcommon/xkbcommon-keysyms.h>
#else
struct xkb_state;
#endif

#include "mui.h"
#include "mui_shell_plugin.h"
#include "cg.h"

struct mui_xcb_t;

typedef struct app_instance_t {
	struct mui_xcb_t * 	shell;
	char 				filename[512];
	char 				name[128];
	void * 				dynload;
	mui_plug_t * 		plug;
	void * 				plug_data;
	struct stat 		st_current;

	mui_t 				ui;
	mui_drawable_t 		dr;

	xcb_image_t *		xcb_image;	// if no shared memory
	xcb_shm_segment_info_t shm;
	xcb_pixmap_t 		xcb_pix;
	int 				watch_fd;
} app_instance_t;

typedef struct mui_xcb_t {
	float 				ui_scale_x, ui_scale_y;
	c2_pt_t				size;
	xcb_connection_t *	xcb;
	xcb_window_t 		window;
	xcb_gcontext_t 		xcb_win_gc;
	struct xkb_state *	xkb_state;
	xcb_atom_t 			wm_delete_window;

	app_instance_t * 	apps;
	int 				app_count;
	int 				active_app;
	int 				transition_from_app;

	int 				redraw;
	int 				inotify_fd;
	int 				auto_reload;
} mui_xcb_t;

static void
png_save( //
	const char *filename,
	int			width,
	int			height,
	void	   *pixels,
	bool 		has_alpha)
{
	static const unsigned t[] = {//
		0x00000000,0x1db71064, 0x3b6e20c8, 0x26d930ac,0x76dc4190,0x6b6b51f4,
		0x4db26158,0x5005713c,0xedb88320,0xf00f9344,0xd6d6a3e8,0xcb61b38c,
		0x9b64c2b0,0x86d3d2d4,0xa00ae278,0xbdbdf21c};
	char tmp_name[512];
	snprintf(tmp_name, sizeof(tmp_name), "%s.tmp", filename);
	FILE				 *fp = fopen(tmp_name, "wb");
	if (!fp || !pixels)
		return;
	unsigned	   a = 1, b = 0, c, p = width * (has_alpha ? 4 : 3) + 1, x, y, i;
	unsigned char *data = (unsigned char *)pixels;
#define PNG_U8A(ua, l)      \
	for (i = 0; i < l; i++) \
		fputc((ua)[i], fp);
#define PNG_U32(u)                    \
	do {                              \
		fputc((u) >> 24, fp);         \
		fputc(((u) >> 16) & 255, fp); \
		fputc(((u) >> 8) & 255, fp);  \
		fputc((u) & 255, fp);         \
	} while (0)
#define PNG_U8C(u)                \
	do {                          \
		fputc(u, fp);             \
		c ^= (u);                 \
		c = (c >> 4) ^ t[c & 15]; \
		c = (c >> 4) ^ t[c & 15]; \
	} while (0)
#define PNG_U8AC(ua, l)     \
	for (i = 0; i < l; i++) \
	PNG_U8C((ua)[i])
#define PNG_U16LC(u)               \
	do {                           \
		PNG_U8C((u) & 255);        \
		PNG_U8C(((u) >> 8) & 255); \
	} while (0)
#define PNG_U32C(u)                 \
	do {                            \
		PNG_U8C((u) >> 24);         \
		PNG_U8C(((u) >> 16) & 255); \
		PNG_U8C(((u) >> 8) & 255);  \
		PNG_U8C((u) & 255);         \
	} while (0)
#define PNG_U8ADLER(u)         \
	do {                       \
		PNG_U8C(u);            \
		a = (a + (u)) % 65521; \
		b = (b + a) % 65521;   \
	} while (0)
#define PNG_BEGIN(s, l) \
	do {                \
		PNG_U32(l);     \
		c = ~0U;        \
		PNG_U8AC(s, 4); \
	} while (0)
#define PNG_END() PNG_U32(~c)
	PNG_U8A("\x89PNG\r\n\32\n", 8);
	PNG_BEGIN("IHDR", 13);
	PNG_U32C(width);
	PNG_U32C(height);
	PNG_U8C(8);
	PNG_U8C(has_alpha ? 6 : 2);
	PNG_U8AC("\0\0\0", 3);
	PNG_END();
	PNG_BEGIN("IDAT", 2 + height * (5 + p) + 4);
	PNG_U8AC("\x78\1", 2);
	for (y = 0; y < (unsigned int)height; y++) {
		PNG_U8C(y == (unsigned int)height - 1);
		PNG_U16LC(p);
		PNG_U16LC(~p);
		PNG_U8ADLER(0);
		for (x = 0; x < p - 1; x++, data++)
			PNG_U8ADLER(*data);
	}
	PNG_U32C((b << 16) | a);
	PNG_END();
	PNG_BEGIN("IEND", 0);
	PNG_END();
	fclose(fp);
	rename(tmp_name, filename);
}

static void
cg_surface_write_to_png( //
	struct cg_surface_t *surface,
	const char			*filename)
{
	unsigned char *data = (unsigned char *)surface->pixels;
	int			   width = surface->width;
	int			   height = surface->height;
	int			   stride = surface->stride;
	unsigned char *image = malloc((size_t)(stride * height));
	for (int y = 0; y < height; y++) {
		uint32_t *src = (uint32_t *)(data + stride * y);
		uint32_t *dst = (uint32_t *)(image + stride * y);
		for (int x = 0; x < width; x++) {
			uint32_t a = src[x] >> 24;
			if (a != 0) {
				uint32_t r = (((src[x] >> 16) & 0xff) * 255) / a;
				uint32_t g = (((src[x] >> 8) & 0xff) * 255) / a;
				uint32_t b = (((src[x] >> 0) & 0xff) * 255) / a;
				dst[x] = (a << 24) | (b << 16) | (g << 8) | r;
			} else {
				dst[x] = 0;
			}
		}
	}
	png_save(filename, width, height, image, false);
	free(image);
}

static void
_handle_screenshot_request(
		mui_xcb_t *ui,
		int client_fd)
{
	char cmd[1024];
	int	 r = recv(client_fd, cmd, sizeof(cmd) - 1, 0);
	if (r <= 0)
		return;
	cmd[r] = 0;

	char type[16];
	char filename[512];
	if (sscanf(cmd, "GET %15s", type) != 1)
		goto error;

	app_instance_t		*app = &ui->apps[ui->active_app];
	struct mui_pixmap_t *pix = &app->dr.pix;
	uint32_t			*src_pixels = (uint32_t *)pix->pixels;
	int					 src_w = pix->size.x;
	int					 src_h = pix->size.y;

	int					 crop_x = 0, crop_y = 0, crop_w = src_w, crop_h = src_h;
	bool				 half = false;

	if (strcmp(type, "FULL") == 0) {
		if (sscanf(cmd, "GET FULL %511s", filename) != 1)
			goto error;
	} else if (strcmp(type, "HALF") == 0) {
		if (sscanf(cmd, "GET HALF %511s", filename) != 1)
			goto error;
		half = true;
	} else if (strcmp(type, "CROP") == 0) {
		if (sscanf(cmd,
				   "GET CROP %d %d %d %d %511s",
				   &crop_x,
				   &crop_y,
				   &crop_w,
				   &crop_h,
				   filename) != 5)
			goto error;
		if (crop_x < 0)
			crop_x = 0;
		if (crop_y < 0)
			crop_y = 0;
		if (crop_x + crop_w > src_w)
			crop_w = src_w - crop_x;
		if (crop_y + crop_h > src_h)
			crop_h = src_h - crop_y;
		if (crop_w <= 0 || crop_h <= 0)
			goto error;
	} else
		goto error;

	int dst_w = half ? crop_w / 2 : crop_w;
	int dst_h = half ? crop_h / 2 : crop_h;
	if (dst_w == 0 || dst_h == 0)
		goto error;

	// 3 bytes per pixel for 24-bit PNG
	unsigned char *image = malloc(dst_w * dst_h * 3);
	if (!image)
		goto error;

	for (int y = 0; y < dst_h; y++) {
		unsigned char *dst = image + dst_w * 3 * y;
		if (half) {
			for (int x = 0; x < dst_w; x++) {
				int		 sx = crop_x + x * 2;
				int		 sy = crop_y + y * 2;
				uint32_t p00 = src_pixels[sy * src_w + sx];
				uint32_t p01 = src_pixels[sy * src_w + sx + 1];
				uint32_t p10 = src_pixels[(sy + 1) * src_w + sx];
				uint32_t p11 = src_pixels[(sy + 1) * src_w + sx + 1];

				int a = ((p00 >> 24) + (p01 >> 24) + (p10 >> 24) + (p11 >> 24)) / 4;
				int r = (((p00 >> 16) & 0xff) + ((p01 >> 16) & 0xff) +
						 ((p10 >> 16) & 0xff) + ((p11 >> 16) & 0xff)) /
						4;
				int g = (((p00 >> 8) & 0xff) + ((p01 >> 8) & 0xff) +
						 ((p10 >> 8) & 0xff) + ((p11 >> 8) & 0xff)) /
						4;
				int b =
					((p00 & 0xff) + (p01 & 0xff) + (p10 & 0xff) + (p11 & 0xff)) / 4;
				if (a != 0) {
					r = (r * 255) / a;
					g = (g * 255) / a;
					b = (b * 255) / a;
				}
				dst[x * 3 + 0] = r;
				dst[x * 3 + 1] = g;
				dst[x * 3 + 2] = b;
			}
		} else {
			for (int x = 0; x < dst_w; x++) {
				uint32_t p = src_pixels[(crop_y + y) * src_w + (crop_x + x)];
				int		 a = p >> 24;
				int		 r = (p >> 16) & 0xff;
				int		 g = (p >> 8) & 0xff;
				int		 b = p & 0xff;
				if (a != 0) {
					r = (r * 255) / a;
					g = (g * 255) / a;
					b = (b * 255) / a;
				}
				dst[x * 3 + 0] = r;
				dst[x * 3 + 1] = g;
				dst[x * 3 + 2] = b;
			}
		}
	}

	png_save(filename, dst_w, dst_h, image, false);
	free(image);
	send(client_fd, "OK\n", 3, 0);
	return;

error:
	send(client_fd, "ERROR\n", 6, 0);
}

static void
_mui_xcb_cleanup_pixmap(
        mui_xcb_t *ui,
        app_instance_t *app)
{
	mui_drawable_t *dr = &app->dr;
    if (app->xcb_image) {
        free(app->xcb_image);
        app->xcb_image = NULL;
        free(dr->pix.pixels);
    }
    if (app->shm.shmaddr) {
        xcb_shm_detach(ui->xcb, app->shm.shmseg);
        shmdt(app->shm.shmaddr);
		memset(&app->shm, 0, sizeof(app->shm));
    }
    dr->pix.pixels = NULL;

    if (app->xcb_pix) {
        xcb_free_pixmap(ui->xcb, app->xcb_pix);
        app->xcb_pix = 0;
    }
}

static void
_mui_xcb_create_pixmap(
        mui_xcb_t *ui,
        app_instance_t *app)
{
	struct mui_pixmap_t * pix = &app->dr.pix;
	xcb_screen_t *screen = xcb_setup_roots_iterator(
											xcb_get_setup(ui->xcb)).data;
	xcb_shm_query_version_reply_t *xcb_shm_present;
	xcb_shm_present = xcb_shm_query_version_reply(
					ui->xcb, xcb_shm_query_version(ui->xcb), NULL);
	bool slow_path = false;
	if (!xcb_shm_present || !xcb_shm_present->shared_pixmaps) {
		printf("xcb_shm error... %p\n", xcb_shm_present);
		printf("If using nvidia driver, you need\n"
				"    Option	   \"AllowSHMPixmaps\" \"1\"\n"
				"  In your /etc/X11/xorg.conf file\n");
		slow_path = true;
	} else
		printf("XCB Shared memory present\n");
	if (xcb_shm_present)
		free(xcb_shm_present);

	if (!slow_path) {
		xcb_generic_error_t *error;
		xcb_void_cookie_t cook;
		app->shm.shmid = shmget(IPC_PRIVATE,
								pix->size.x * pix->size.y * 4, IPC_CREAT | 0666);
		app->shm.shmaddr = shmat(app->shm.shmid, 0, 0);
		app->shm.shmseg = xcb_generate_id(ui->xcb);
		cook = xcb_shm_attach_checked(ui->xcb, app->shm.shmseg, app->shm.shmid, 0);
		error = xcb_request_check(ui->xcb, cook);
		if (error) {
			fprintf(stderr, "XCB: Error xcb_shm_attach_checked: %d\n",
					error->error_code);
			free(error);
		}
		shmctl(app->shm.shmid, IPC_RMID, 0);

		app->xcb_pix = xcb_generate_id(ui->xcb);
		cook = xcb_shm_create_pixmap_checked(
					ui->xcb, app->xcb_pix, ui->window,
					pix->size.x, pix->size.y,
					screen->root_depth,
					app->shm.shmseg, 0);
		error = xcb_request_check(ui->xcb, cook);
		if (error) {
			fprintf(stderr, "XCB: Error xcb_shm_create_pixmap: %d\n",
					error->error_code);
			free(error);
		} else
			pix->pixels = app->shm.shmaddr;
		pix->row_bytes = pix->size.x * 4;
	}
	if (!pix->pixels) {
		printf("XCB: Not using SHM, slow path\n");
		pix->pixels = malloc(pix->size.x * pix->size.y * 4);

		app->xcb_pix = xcb_generate_id(ui->xcb);
		xcb_create_pixmap(
				ui->xcb, screen->root_depth, app->xcb_pix, ui->window,
				pix->size.x, pix->size.y);
		app->xcb_image = xcb_image_create_native(
				ui->xcb, pix->size.x, pix->size.y, XCB_IMAGE_FORMAT_Z_PIXMAP,
				screen->root_depth, pix->pixels,
				pix->size.x * pix->size.y * 4, pix->pixels);
		pix->row_bytes = pix->size.x * 4;
	}
}

int
_mui_xcb_init_keyboard(
		mui_xcb_t *ui)
{
#if MUI_HAS_XKB
	uint8_t xkb_event_base, xkb_error_base;
	if (!xkb_x11_setup_xkb_extension (ui->xcb,
					XKB_X11_MIN_MAJOR_XKB_VERSION, XKB_X11_MIN_MINOR_XKB_VERSION,
					XKB_X11_SETUP_XKB_EXTENSION_NO_FLAGS,
					NULL, NULL,
					&xkb_event_base, &xkb_error_base)) {
	    fprintf(stderr, "%s needs version %d.%d or newer\n", __func__,
	                XKB_X11_MIN_MAJOR_XKB_VERSION, XKB_X11_MIN_MINOR_XKB_VERSION);
		goto error;
	}
	struct xkb_context *ctx =
			xkb_context_new(XKB_CONTEXT_NO_FLAGS);
	int32_t device_id =
			xkb_x11_get_core_keyboard_device_id(ui->xcb);
	if (device_id == -1) {
		fprintf(stderr, "%s xkb_x11_get_core_keyboard_device_id\n", __func__);
		goto error;
	}
	struct xkb_keymap *keymap =
			xkb_x11_keymap_new_from_device(ctx, ui->xcb,
			device_id, XKB_KEYMAP_COMPILE_NO_FLAGS);
	ui->xkb_state =
			xkb_x11_state_new_from_device(keymap, ui->xcb, device_id);
	xkb_context_unref(ctx);
    return 0;
#endif
error:
	printf("XCB Keyboard initialisation: %s\n", ui->xkb_state ? "OK" : "Failed");
	ui->xkb_state = NULL;
	return -1;
}

static bool
_mui_xcb_convert_keycode(
		mui_xcb_t *ui,
		xkb_keysym_t sym,
		mui_event_t *out )
{
	switch (sym) {
		case XKB_KEY_F1 ... XKB_KEY_F12:
			out->key.key = MUI_KEY_F1 + (sym - XKB_KEY_F1);
			break;
		case XKB_KEY_Return: out->key.key = MUI_KEY_RETURN; break;
		case XKB_KEY_Escape: out->key.key = MUI_KEY_ESCAPE; break;
		case XKB_KEY_Tab: out->key.key = MUI_KEY_TAB; break;
		case XKB_KEY_BackSpace: out->key.key = MUI_KEY_BACKSPACE; break;
		case XKB_KEY_Delete: out->key.key = MUI_KEY_DELETE; break;
		case XKB_KEY_Insert: out->key.key = MUI_KEY_INSERT; break;
		case XKB_KEY_Home: out->key.key = MUI_KEY_HOME; break;
		case XKB_KEY_Left: out->key.key = MUI_KEY_LEFT; break;
		case XKB_KEY_Up: out->key.key = MUI_KEY_UP; break;
		case XKB_KEY_Right: out->key.key = MUI_KEY_RIGHT; break;
		case XKB_KEY_Down: out->key.key = MUI_KEY_DOWN; break;
		case XKB_KEY_End: out->key.key = MUI_KEY_END; break;
		case XKB_KEY_Page_Up: out->key.key = MUI_KEY_PAGEUP; break;
		case XKB_KEY_Page_Down: out->key.key = MUI_KEY_PAGEDOWN; break;

		case XKB_KEY_Shift_R: out->key.key = MUI_KEY_RSHIFT; break;
		case XKB_KEY_Shift_L: out->key.key = MUI_KEY_LSHIFT; break;
		case XKB_KEY_Control_R: out->key.key = MUI_KEY_RCTRL; break;
		case XKB_KEY_Control_L: out->key.key = MUI_KEY_LCTRL; break;
		case XKB_KEY_Alt_L: out->key.key = MUI_KEY_LALT; break;
		case XKB_KEY_Alt_R: out->key.key = MUI_KEY_RALT; break;
		case XKB_KEY_Super_L: out->key.key = MUI_KEY_LSUPER; break;
		case XKB_KEY_Super_R: out->key.key = MUI_KEY_RSUPER; break;
		default:
			out->key.key = sym & 0xff;
			break;
	}
	return true;
}

void
mui_xcb_init(
		mui_xcb_t *ui)
{
	ui->size.y = 720;
	ui->size.x = 1280;
	ui->ui_scale_x = ui->ui_scale_y = 1;
	printf("XCB: Starting on %dx%d window\n",
			ui->size.x, ui->size.y);

	ui->size.x *= ui->ui_scale_x;
	ui->size.y *= ui->ui_scale_y;

	uint32_t value_mask;
	uint32_t value_list[6];

	ui->xcb = xcb_connect(NULL, NULL);

	xcb_screen_iterator_t iter = xcb_setup_roots_iterator(
											xcb_get_setup(ui->xcb));
	printf("%s %d screens\n", __func__, iter.rem);
	xcb_screen_t *screen = NULL;
	while (iter.rem) {
		screen = iter.data;
		printf("%s screen %d: width: %d, height: %d\n", __func__,
				iter.index,
				screen->width_in_pixels, screen->height_in_pixels);
		xcb_screen_next(&iter);
	}
	printf("XCB Screen depth %d\n", screen->root_depth);

	_mui_xcb_init_keyboard(ui);

	value_mask = XCB_CW_BACK_PIXEL |
					XCB_CW_BORDER_PIXEL |
					XCB_CW_OVERRIDE_REDIRECT |
					XCB_CW_EVENT_MASK;

	xcb_colormap_t cmap =  xcb_generate_id(ui->xcb);

	uint32_t w_mask[] = {
			screen->black_pixel,
			0x88888888,
			0,
			XCB_EVENT_MASK_EXPOSURE | XCB_EVENT_MASK_BUTTON_PRESS |
				XCB_EVENT_MASK_BUTTON_RELEASE | XCB_EVENT_MASK_POINTER_MOTION |
				XCB_EVENT_MASK_ENTER_WINDOW | XCB_EVENT_MASK_LEAVE_WINDOW |
				XCB_EVENT_MASK_KEY_PRESS | XCB_EVENT_MASK_KEY_RELEASE |
				XCB_EVENT_MASK_STRUCTURE_NOTIFY,
			cmap
	};
	ui->window = xcb_generate_id(ui->xcb);
	xcb_create_window(
			ui->xcb,
			XCB_COPY_FROM_PARENT,
			ui->window, screen->root,
			0,0,
			ui->size.x, ui->size.y, 0,
			XCB_WINDOW_CLASS_INPUT_OUTPUT,
			screen->root_visual,
			value_mask, w_mask);
	xcb_free_colormap(ui->xcb, cmap);

	const char * title = "MII UI Playground";
    xcb_change_property(ui->xcb, XCB_PROP_MODE_REPLACE,
    		ui->window, XCB_ATOM_WM_NAME, XCB_ATOM_STRING, 8,
			strlen(title), title);

	xcb_intern_atom_cookie_t protocols_cookie = xcb_intern_atom(ui->xcb, 0, 12, "WM_PROTOCOLS");
	xcb_intern_atom_reply_t *protocols_reply = xcb_intern_atom_reply(ui->xcb, protocols_cookie, 0);
	xcb_intern_atom_cookie_t delete_cookie = xcb_intern_atom(ui->xcb, 0, 16, "WM_DELETE_WINDOW");
	xcb_intern_atom_reply_t *delete_reply = xcb_intern_atom_reply(ui->xcb, delete_cookie, 0);
	if (protocols_reply && delete_reply) {
		ui->wm_delete_window = delete_reply->atom;
		xcb_change_property(ui->xcb, XCB_PROP_MODE_REPLACE,
				ui->window, protocols_reply->atom, XCB_ATOM_ATOM, 32,
				1, &delete_reply->atom);
	}
	free(protocols_reply);
	free(delete_reply);

	// create a graphic context
	value_mask = XCB_GC_FOREGROUND | XCB_GC_GRAPHICS_EXPOSURES;
	value_list[0] = screen->white_pixel;
	value_list[1] = 0;
	ui->xcb_win_gc = xcb_generate_id(ui->xcb);
	xcb_create_gc(
			ui->xcb, ui->xcb_win_gc, ui->window, value_mask, value_list);
	// map the window onto the screen
	xcb_map_window(ui->xcb, ui->window);
	xcb_flush(ui->xcb);

	ui->redraw = 1;
}

static void
mui_read_clipboard(
		struct mui_t *mui)
{
	FILE *f = popen("xclip -selection clipboard -o", "r");
	if (!f)
		return;
	mui_utf8_t clip = {};
	char buf[1024];
	size_t r = 0;
	do {
		r = fread(buf, 1, sizeof(buf), f);
		if (r > 0)
			mui_utf8_append(&clip, (uint8_t*)buf, r);
	} while (r > 0);
	pclose(f);

	if (clip.count > 0) {
		mui_clipboard_set(mui, clip.e, clip.count);
	}
	mui_utf8_free(&clip);
}


static int
_shell_menubar_action(
		mui_window_t * 	win,
		void * 			cb_param,
		uint32_t 		what,
		void * 			param)
{
	app_instance_t *app = cb_param;
	mui_xcb_t *ui = app->shell;

	if (what == MUI_MENUBAR_ACTION_PREPARE) {
		mui_menu_item_t * items = param;
		for (int i = 0; items[i].title || items[i].color_icon || items[i].icon[0]; i++) {
			if ((items[i].uid & FCC_MASK) == FCC('A','p','p', 0)) {
				int app_idx = FCC_SHIFT(items[i].uid);
				if (app_idx == ui->active_app)
					strcpy(items[i].mark, MUI_GLYPH_TICK);
				else
					items[i].mark[0] = 0;
			}
		}
	}
	if (what == MUI_MENUBAR_ACTION_SELECT) {
		mui_menu_item_t * item = param;
		if ((item->uid & FCC_MASK) == FCC('A','p','p', 0)) {
			int app_idx = FCC_SHIFT(item->uid);
			if (app_idx >= 0 && app_idx < ui->app_count && app_idx != ui->active_app) {
				printf("MUI-Shell: Intercepted menu action, switching to app %d: %s\n",
						app_idx, ui->apps[app_idx].name);
				ui->transition_from_app = ui->active_app;
				ui->active_app = app_idx;
				ui->redraw = 1;
				return 1;
			}
		}
	}
	return 0;
}

static void
_populate_apple_menu(
		mui_xcb_t *ui,
		app_instance_t *app)
{
	mui_window_t *mbar = mui_menubar_get(&app->ui);
	if (!mbar) return;

	mui_control_t *apple = mui_control_get_by_id(mbar, FCC('a','p','p','l'));
	if (!apple) return;

	mui_menu_items_t *items = mui_popupmenu_get_items(apple);
	if (!items) return;

	printf("MUI-Shell: Populating Apple menu for '%s', current count %d\n",
			app->name, (int)items->count);

	mui_menu_items_t new_items = {};
	for (int i = 0; i < (int)items->count; i++)
		mui_menu_items_push(&new_items, items->e[i]);

	mui_menu_item_t sep = { .title = "-" };
	mui_menu_items_push(&new_items, sep);

	for (int i = 0; i < ui->app_count; i++) {
		mui_menu_item_t item = {
			.title = ui->apps[i].name,
			.uid = FCC('A','p','p', i),
		};
		mui_menu_items_push(&new_items, item);
	}
	mui_menu_item_t end = {};
	mui_menu_items_push(&new_items, end);
	new_items.count--;

	if (!items->read_only)
		mui_menu_items_free(items);
	*items = new_items;
	items->read_only = 0;

	mui_window_set_action(mbar, _shell_menubar_action, app);
}

static bool
_init_app(
		mui_xcb_t *ui,
		app_instance_t *app)
{
	printf("MUI-Shell: _init_app '%s'\n", app->name);
	fflush(stdout);
	if (app->plug_data)
		return true;

	printf("MUI-Shell: Initializing app '%s' from %s\n", app->name, app->filename);
	if (!app->dynload) {
		app->dynload = dlopen(app->filename, RTLD_NOW);
		if (!app->dynload) {
			fprintf(stderr, "MUI-Shell: Failed to load %s : %s\n", app->filename, dlerror());
			return false;
		}
	}
	app->plug = dlsym(app->dynload, "mui_plug");
	if (!app->plug) {
		fprintf(stderr, "MUI-Shell: Failed to find mui_plug in %s\n", app->filename);
		return false;
	}

	app->dr.pix.size = ui->size;
	if (!app->dr.pix.pixels)
		_mui_xcb_create_pixmap(ui, app);
	memset(&app->ui, 0, sizeof(app->ui));
	app->ui.screen_size = ui->size;
	mui_init(&app->ui);
	mui_resize(&app->ui, &app->dr, ui->size);

	if (app->plug->init) {
		app->plug_data = app->plug->init(&app->ui, app->plug, &app->dr);
		if (!app->plug_data) {
			fprintf(stderr, "MUI-Shell: Failed to init plugin %s\n", app->filename);
			return false;
		}
	}
	if (ui->auto_reload && ui->inotify_fd >= 0 && app->watch_fd < 0) {
		app->watch_fd = inotify_add_watch(ui->inotify_fd, app->filename,
							IN_CLOSE_WRITE | IN_ATTRIB);
		if (app->watch_fd >= 0)
			printf("MUI-Shell: Watching %s for reloads\n", app->filename);
	}
	_populate_apple_menu(ui, app);
	return true;
}


static void
_reload_app(
		mui_xcb_t *ui,
		app_instance_t *app)
{
	if (app->plug_data && app->plug && app->plug->dispose) {
		app->plug->dispose(app->plug_data);
	}
	app->plug_data = NULL;
	mui_dispose(&app->ui);
	if (app->dynload) {
		dlclose(app->dynload);
		app->dynload = NULL;
	}
	_init_app(ui, app);
	ui->redraw = 1;
}

static void
_check_reloads(
		mui_xcb_t *ui)
{
	if (ui->inotify_fd < 0)
		return;
	char buffer[1024];
	int length = read(ui->inotify_fd, buffer, sizeof(buffer));
	if (length < 0) {
		return;
	}
	int i = 0;
	while (i < length) {
		struct inotify_event *event = (struct inotify_event *)&buffer[i];
		if (event->mask & (IN_CLOSE_WRITE | IN_ATTRIB)) {
			for (int j = 0; j < ui->app_count; j++) {
				if (ui->apps[j].watch_fd == event->wd) {
					printf("MUI-Shell: Reloading app '%s' from %s\n", 
							ui->apps[j].name, ui->apps[j].filename);
					_reload_app(ui, &ui->apps[j]);
				}
			}
		}
		if (event->mask & IN_IGNORED) {
			for (int j = 0; j < ui->app_count; j++) {
				if (ui->apps[j].watch_fd == event->wd) {
					ui->apps[j].watch_fd = -1;
					// it will be re-added in _init_app via _reload_app
				}
			}
		}
		i += sizeof(struct inotify_event) + event->len;
	}
}

int
mui_xcb_poll(
		mui_xcb_t * ui,
		app_instance_t * app,
		bool redrawn)
{
	if (xcb_connection_has_error(ui->xcb))
		return 1;

	mui_t * mui = &app->ui;
	int gameover = 0;
	xcb_generic_event_t *event;
	static bool buttondown = false;
	static mui_event_t key_ev;

	while (!gameover && (event = xcb_poll_for_event(ui->xcb)) != NULL) {
		switch (event->response_type & ~0x80) {
			case XCB_KEY_RELEASE: {
				xcb_key_release_event_t *key =
						(xcb_key_press_event_t*) event;
				xkb_state_update_key(ui->xkb_state,
						key->detail, XKB_KEY_UP);
				xkb_keysym_t keysym = xkb_state_key_get_one_sym(
						ui->xkb_state, key->detail);
				key_ev.type = MUI_EVENT_KEYUP;
				key_ev.key.up = 1;
				if (_mui_xcb_convert_keycode(ui, keysym, &key_ev)) {
					if (key_ev.key.key >= MUI_KEY_MODIFIERS &&
							key_ev.key.key <= MUI_KEY_MODIFIERS_LAST) {
						mui->modifier_keys &= ~(1 << (key_ev.key.key - MUI_KEY_MODIFIERS));
					}
					key_ev.modifiers = mui->modifier_keys;
					if (app->plug && app->plug->event)
						app->plug->event(mui, app->plug_data, &key_ev);
				}
			}	break;
			case XCB_KEY_PRESS: {
				xcb_key_press_event_t *key =
						(xcb_key_press_event_t*) event;
				if (key->same_screen == 0)	// repeat key
					break;
				xkb_state_update_key(ui->xkb_state,
						key->detail, XKB_KEY_DOWN);
				xkb_keysym_t keysym = xkb_state_key_get_one_sym(
						ui->xkb_state, key->detail);
				key_ev.type = MUI_EVENT_KEYDOWN;
				key_ev.key.up = 0;
				if (_mui_xcb_convert_keycode(ui, keysym, &key_ev)) {
					if (key_ev.key.key >= MUI_KEY_MODIFIERS &&
							key_ev.key.key <= MUI_KEY_MODIFIERS_LAST) {
						mui->modifier_keys |= (1 << (key_ev.key.key - MUI_KEY_MODIFIERS));
					}
					if (toupper(key_ev.key.key) == 'V' &&
							(mui->modifier_keys & MUI_MODIFIER_CTRL)) {
						printf("Get CLIPBOARD\n");
						mui_read_clipboard(mui);
					}
					key_ev.modifiers = mui->modifier_keys;
					if (app->plug && app->plug->event)
						app->plug->event(mui, app->plug_data, &key_ev);
				}
			}	break;
			case XCB_BUTTON_RELEASE:
				buttondown = false;
				// fall through
			case XCB_BUTTON_PRESS: {
				xcb_button_press_event_t *m =
						(xcb_button_press_event_t *)event;
				switch (m->detail) {
					case XCB_BUTTON_INDEX_1: {
					case XCB_BUTTON_INDEX_3:
						buttondown = (event->response_type & ~0x80) == XCB_BUTTON_PRESS;
						mui_event_t ev = {
							.type = buttondown ?
										MUI_EVENT_BUTTONDOWN :
										MUI_EVENT_BUTTONUP,
							.mouse.button = m->detail,
							.mouse.where.x = (float)m->event_x / ui->ui_scale_x,
							.mouse.where.y = (float)m->event_y / ui->ui_scale_y,
							.modifiers = mui->modifier_keys,
						};
						if (app->plug && app->plug->event)
							app->plug->event(mui, app->plug_data, &ev);
					}	break;
					case XCB_BUTTON_INDEX_4:
					case XCB_BUTTON_INDEX_5: {
						mui_event_t ev = {
							.type = MUI_EVENT_WHEEL,
							.wheel.delta = m->detail == XCB_BUTTON_INDEX_4 ?
											-1 : 1,
							.wheel.where.x = (float)m->event_x / ui->ui_scale_x,
							.wheel.where.y = (float)m->event_y / ui->ui_scale_y,
							.modifiers = mui->modifier_keys,
						};
						if (app->plug && app->plug->event)
							app->plug->event(mui, app->plug_data, &ev);
					}	break;
				}
			}	break;
			case XCB_MOTION_NOTIFY: {
				xcb_motion_notify_event_t *m =
						(xcb_motion_notify_event_t*)event;
				mui_event_t ev = {
					.type = buttondown ? MUI_EVENT_DRAG : MUI_EVENT_MOUSEMOVE,
					.mouse.button = buttondown ? 1 : 0,
					.mouse.where.x = (float)m->event_x / ui->ui_scale_x,
					.mouse.where.y = (float)m->event_y / ui->ui_scale_y,
					.modifiers = mui->modifier_keys,
				};
				if (app->plug && app->plug->event)
					app->plug->event(mui, app->plug_data, &ev);
			}	break;
			case XCB_ENTER_NOTIFY:
			case XCB_LEAVE_NOTIFY: {
				xcb_enter_notify_event_t *m =
						(xcb_enter_notify_event_t*)event;
				mui_event_t ev = {
					.type = (event->response_type & ~0x80) == XCB_ENTER_NOTIFY ?
								MUI_EVENT_MOUSEENTER : MUI_EVENT_MOUSELEAVE,
					.mouse.where.x = (float)m->event_x / ui->ui_scale_x,
					.mouse.where.y = (float)m->event_y / ui->ui_scale_y,
					.modifiers = mui->modifier_keys,
				};
				if (app->plug && app->plug->event)
					app->plug->event(mui, app->plug_data, &ev);
				} break;
			case XCB_EXPOSE: {
				xcb_expose_event_t *x = (xcb_expose_event_t*) event;
         		xcb_copy_area(
						ui->xcb, app->xcb_pix,
						ui->window, ui->xcb_win_gc,
						x->x, x->y, x->x, x->y, x->width, x->height);
			}	break;
			case XCB_CONFIGURE_NOTIFY: {
				xcb_configure_notify_event_t *cfg =
						(xcb_configure_notify_event_t *)event;
				if (cfg->width != ui->size.x || cfg->height != ui->size.y) {
					printf("MUI-Shell: Window resized to %dx%d\n", cfg->width, cfg->height);
					c2_pt_t new_size = C2_PT(cfg->width, cfg->height);
					ui->size = new_size;
					for (int j = 0; j < ui->app_count; j++) {
						app_instance_t *app_to_resize = &ui->apps[j];
						if (app_to_resize->plug_data) {
							_mui_xcb_cleanup_pixmap(ui, app_to_resize);
							app_to_resize->dr.pix.size = new_size;
							_mui_xcb_create_pixmap(ui, app_to_resize);
							mui_resize(&app_to_resize->ui, &app_to_resize->dr, new_size);
						}
					}
					if (app->plug && app->plug->draw) {
						app->plug->draw(mui, app->plug_data, &app->dr, true);
					}
					ui->redraw = 1;
				}
			}	break;
			case XCB_CLIENT_MESSAGE: {
				xcb_client_message_event_t *m = (xcb_client_message_event_t *)event;
				if (m->data.data32[0] == ui->wm_delete_window)
					gameover = 1;
			}	break;
			default:
				break;
		}
		free(event);
	}
	if (redrawn || ui->redraw || pixman_region32_not_empty(&mui->redraw)) {
		int rc = 0;
		c2_rect_t whole = C2_RECT(0, 0, ui->size.x, ui->size.y);
		c2_rect_t *ra = (c2_rect_t*)pixman_region32_rectangles(&mui->redraw, &rc);
		if (ui->redraw) {
			ui->redraw = 0;
			rc = 1;
			ra = &whole;
		}
		if (rc) {
			for (int i = 0; i < rc; i++) {
				c2_rect_t r = ra[i];
				if (app->xcb_image) {
					mui_pixmap_t * pix = &app->dr.pix;
					xcb_put_image(
							ui->xcb, XCB_IMAGE_FORMAT_Z_PIXMAP,
							app->xcb_pix, ui->xcb_win_gc,
							pix->size.x, c2_rect_height(&r),
							0, r.t, 0, 24,
							c2_rect_height(&r) * pix->row_bytes,
							(uint8_t*)pix->pixels + (r.t * pix->row_bytes));
				}
				xcb_copy_area(
						ui->xcb, app->xcb_pix,
						ui->window, ui->xcb_win_gc,
						r.l, r.t, r.l, r.t,
						c2_rect_width(&r), c2_rect_height(&r));
			}
		}
		pixman_region32_clear(&mui->redraw);
	}
	xcb_flush(ui->xcb);
	return gameover;
}

void
mui_xcb_terminate(
		mui_xcb_t * ui)
{
	for (int i = 0; i < ui->app_count; i++) {
		app_instance_t * app = &ui->apps[i];
		if (app->plug_data && app->plug && app->plug->dispose) {
			app->plug->dispose(app->plug_data);
		}
		_mui_xcb_cleanup_pixmap(ui, app);
		mui_dispose(&app->ui);
	}
	free(ui->apps);
	if (ui->inotify_fd >= 0)
		close(ui->inotify_fd);
    xcb_destroy_window(ui->xcb, ui->window);
    xcb_disconnect(ui->xcb);
}

#endif

int
main(
		int argc,
		const char * argv[])
{
	const char * filename = NULL;
	const char * app_dir_opt = NULL;
	int auto_reload = 0;

	for (int i = 1; i < argc; i++) {
		if (argv[i][0] == '-') {
			if (!strcmp(argv[i], "--reload")) {
				auto_reload = 1;
				continue;
			} else if (!strcmp(argv[i], "--no-reload")) {
				auto_reload = 0;
				continue;
			}
			switch (argv[i][1]) {
				case 'f':
					filename = argv[++i];
					break;
				case 'd':
					app_dir_opt = argv[++i];
					break;
			}
		} else {
			filename = argv[i];
		}
	}

	mui_xcb_t xcb_ui = {
		.ui_scale_x = 1.0,
		.ui_scale_y = 1.0,
		.size = { .x = 1280, .y = 720 },
		.transition_from_app = -1,
		.auto_reload = auto_reload,
		.inotify_fd = -1,
	};
	mui_xcb_t * ui = &xcb_ui;

	if (ui->auto_reload) {
		ui->inotify_fd = inotify_init1(IN_NONBLOCK);
		if (ui->inotify_fd < 0) {
			perror("inotify_init1");
		} else {
			printf("MUI-Shell: Auto-reload enabled\n");
		}
	}

	mui_xcb_init(ui);

	int server_fd = socket(AF_UNIX, SOCK_STREAM, 0);
	if (server_fd >= 0) {
		struct sockaddr_un addr;
		memset(&addr, 0, sizeof(addr));
		addr.sun_family = AF_UNIX;
		strncpy(addr.sun_path, "/tmp/mui_dlge.sock", sizeof(addr.sun_path) - 1);
		unlink(addr.sun_path);
		if (bind(server_fd, (struct sockaddr*)&addr, sizeof(addr)) < 0) {
			perror("bind");
			close(server_fd);
			server_fd = -1;
		} else {
			listen(server_fd, 5);
			fcntl(server_fd, F_SETFL, O_NONBLOCK);
		}
	}

	char app_dir[512];
	if (app_dir_opt) {
		strncpy(app_dir, app_dir_opt, sizeof(app_dir));
	} else {
		char * env = getenv("MUI_SHELL_APP_DIR");
		if (env) {
			strncpy(app_dir, env, sizeof(app_dir));
		} else {
			// fallback relative to executable
			snprintf(app_dir, sizeof(app_dir), "%s/../app", dirname(strdup(argv[0])));
		}
	}
	printf("MUI-Shell: Scanning for apps in %s\n", app_dir);

	DIR * dir = opendir(app_dir);
	if (dir) {
		struct dirent * ent;
		while ((ent = readdir(dir)) != NULL) {
			if (strstr(ent->d_name, ".mapp")) {
				ui->apps = realloc(ui->apps, (ui->app_count + 1) * sizeof(app_instance_t));
				app_instance_t * app = &ui->apps[ui->app_count];
				memset(app, 0, sizeof(*app));
				app->shell = ui;
				app->watch_fd = -1;
				snprintf(app->filename, sizeof(app->filename), "%s/%s", app_dir, ent->d_name);

				// Temporarily load to get the name
				void * dl = dlopen(app->filename, RTLD_NOW);
				if (dl) {
					mui_plug_t * p = dlsym(dl, "mui_plug");
					if (p && p->name) {
						strncpy(app->name, p->name, sizeof(app->name));
						printf("MUI-Shell: Found app '%s' at %s\n", app->name, app->filename);
						ui->app_count++;
					}
					dlclose(dl);
				}
			}
		}
		closedir(dir);
	}

	if (ui->app_count == 0 && filename) {
		ui->apps = realloc(ui->apps, (ui->app_count + 1) * sizeof(app_instance_t));
		app_instance_t * app = &ui->apps[ui->app_count];
		memset(app, 0, sizeof(*app));
		app->shell = ui;
		app->watch_fd = -1;
		strncpy(app->filename, filename, sizeof(app->filename));
		strncpy(app->name, basename((char*)filename), sizeof(app->name));
		ui->app_count++;
	}

	if (ui->app_count == 0) {
		fprintf(stderr, "MUI-Shell: No apps found in %s and no -f specified.\n", app_dir);
		return 1;
	}

	// Identify starting app
	int start_app = 0;
	if (filename) {
		for (int i = 0; i < ui->app_count; i++) {
			if (strcmp(ui->apps[i].filename, filename) == 0) {
				start_app = i;
				break;
			}
		}
	}
	ui->active_app = start_app;
	if (!_init_app(ui, &ui->apps[ui->active_app])) {
		return 1;
	}

	mui_time_t stamp = mui_get_time();
	while (1) {
		app_instance_t * active = &ui->apps[ui->active_app];
		if (!active->plug_data) {
			if (!_init_app(ui, active)) {
				fprintf(stderr, "MUI-Shell: Failed to lazy-init app %d\n", ui->active_app);
				break;
			}
		}

		bool any_draw = false;
		for (int i = 0; i < ui->app_count; i++) {
			app_instance_t * app = &ui->apps[i];
			if (!app->plug_data) continue;

			mui_run(&app->ui);
			if (app->plug && app->plug->draw) {
				bool d = app->plug->draw(&app->ui, app->plug_data, &app->dr, false);
				if (i == ui->active_app)
					any_draw = d;
			}
		}

		if (mui_xcb_poll(ui, active, any_draw))
			break;

		_check_reloads(ui);

		if (server_fd >= 0) {
			int client_fd = accept(server_fd, NULL, NULL);
			if (client_fd >= 0) {
				_handle_screenshot_request(ui, client_fd);
				close(client_fd);
			}
		}

		if (ui->transition_from_app != -1) {
			app_instance_t * old = &ui->apps[ui->transition_from_app];
			app_instance_t * new = &ui->apps[ui->active_app];
			if (!new->plug_data) _init_app(ui, new);

			// ensure new app is drawn at least once
			mui_run(&new->ui);
			if (new->plug && new->plug->draw)
				new->plug->draw(&new->ui, new->plug_data, &new->dr, true);

			mui_time_t start = mui_get_time();
			mui_time_t duration = MUI_TIME_SECOND / 4;
			int direction = ui->active_app > ui->transition_from_app ? 1 : -1;

			while (1) {
				mui_time_t now = mui_get_time();
				if (now - start >= duration) break;
				float t = (float)(now - start) / duration;
				// cubic ease out
				t = 1.0f - powf(1.0f - t, 3.0f);

				int offset = (int)(t * ui->size.x) * direction;
				// draw old app
				xcb_copy_area(ui->xcb, old->xcb_pix, ui->window, ui->xcb_win_gc,
						0, 0, -offset, 0, ui->size.x, ui->size.y);
				// draw new app
				xcb_copy_area(ui->xcb, new->xcb_pix, ui->window, ui->xcb_win_gc,
						0, 0, direction * ui->size.x - offset, 0, ui->size.x, ui->size.y);
				xcb_flush(ui->xcb);
				usleep(10000);
			}
			ui->transition_from_app = -1;
			ui->redraw = 1;
		}

		if (active->ui.quit_request)
			break;

		mui_time_t now = mui_get_time();
		while (stamp < now)
			stamp += (MUI_TIME_SECOND / 60);
		if (stamp > now)
			usleep(stamp - now);
	}

	mui_xcb_terminate(ui);
	if (server_fd >= 0) {
		close(server_fd);
		unlink("/tmp/mui_dlge.sock");
	}
	return 0;
}
