/* wpebackend-stb, HiSilicon boxes (Mali-450, fbdev EGL of libMali.so): EGL
 * renders into the framebuffer fb0 through an fbdev_window, as Qt's
 * eglfs_mali integration does (qtbase src/plugins/platforms/eglfs/
 * deviceintegration/eglfs_mali): fb0 set to 32 bpp ARGB, the window as
 * large as fb0. The hardware scales fb0 to the display and blends it over
 * the video plane by its alpha; the window itself can't be stretched, so
 * the view takes fb0's size. */
#include "platform.h"
#include "fb.h"

#include <EGL/fbdev_window.h>

#include <stdint.h>
#include <stdlib.h>

const char platform_name[] = "mali";

/* the fbdev driver does not wait for the display in eglSwapBuffers */
const unsigned platform_frame_interval = 16;

/* The Mali-450 has GLES 2.0 only: Skia's GPU backend (Ganesh) gives no
 * context on it (GrDirectContexts::MakeGL() fails), WebKit then paints on the
 * CPU, but its Skia composition dereferences the missing context
 * (ThreadedCompositor, WPE WebKit 2.54) and the web process dies. WebKit's
 * TextureMapper composes with GLES 2.0. */
const int platform_skia_composition = 0;

void platform_view_size(uint32_t *width, uint32_t *height)
{
	fb_view_size(width, height);
}

/* 32 bpp ARGB, as eglfs_mali's platformInit() */
void platform_init(void)
{
	static int done;

	if (done)
		return;
	done = 1;
	fb_set_argb32();
}

void platform_views_closed(void)
{
	fb_clear();
}

void *platform_window_create(uint32_t width, uint32_t height)
{
	fbdev_window *window = malloc(sizeof(*window));
	if (!window)
		return NULL;
	window->width = width;
	window->height = height;
	return window;
}

void platform_window_destroy(void *window)
{
	free(window);
}
