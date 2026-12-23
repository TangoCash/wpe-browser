/* wpebackend-stb, HiSilicon boxes (Mali-450, fbdev EGL of libMali.so): EGL
 * renders into the framebuffer fb0 through an fbdev_window, as Qt's
 * eglfs_mali integration does (qtbase src/plugins/platforms/eglfs/
 * deviceintegration/eglfs_mali): fb0 set to 32 bpp ARGB, the window as
 * large as fb0. The hardware scales fb0 to the display and blends it over
 * the video plane by its alpha; the window itself can't be stretched, so
 * the view takes fb0's size. The fbdev window is a plain struct, as in the
 * driver's EGL/fbdev_window.h; the driver itself is WebKit's EGL. */
#include "platform.h"
#include "fb.h"

#include <stdint.h>
#include <stdlib.h>

/* EGL/fbdev_window.h (hd6x-libgles) */
typedef struct {
	unsigned short width, height;
} fbdev_window;

static int probe(void)
{
	return platform_load("libMali.so") != NULL;
}

/* The driver's eglGetProcAddress() does not know glGetFloatv, which Skia
 * (WPE WebKit 2.54) asks it for: without a patch that takes the function from
 * libGLESv2 (README.md) GrDirectContexts::MakeGL() fails and WebKit paints on
 * the CPU. Its Skia composition would dereference the missing context then
 * (ThreadedCompositor), and the web process die: TextureMapper composes, with
 * and without the patch (skia_composition 0). */

static void view_size(uint32_t *width, uint32_t *height)
{
	fb_view_size(width, height);
}

/* 32 bpp ARGB, as eglfs_mali's platformInit() */
static void init(void)
{
	static int done;

	if (done)
		return;
	done = 1;
	fb_set_argb32();
}

static void views_closed(void)
{
	fb_clear();
}

static void *window_create(uint32_t width, uint32_t height)
{
	fbdev_window *window = malloc(sizeof(*window));
	if (!window)
		return NULL;
	window->width = width;
	window->height = height;
	return window;
}

static void window_destroy(void *window)
{
	free(window);
}

static int skia_composition(void)
{
	return 0;
}

const struct platform platform_mali = {
	.name = "mali",
	.probe = probe,
	.view_size = view_size,
	.views_closed = views_closed,
	.init = init,
	.window_create = window_create,
	.window_destroy = window_destroy,
	/* the fbdev driver does not wait for the display in eglSwapBuffers */
	.frame_interval = 16,
	.skia_composition = skia_composition,
};
