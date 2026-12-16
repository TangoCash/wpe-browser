/* wpebackend-stb, Broadcom boxes with the v3dplatform layer of their driver
 * (libv3dplatform, e.g. the Edision BCM72604 boxes): EGL renders into a V3D
 * native window, as Qt's eglfs_brcmstb integration of oe-alliance does
 * (meta-oe/recipes-qt5.15/qt5/qtbase-git/0001-Add-eglfs-brcmstb-support-
 * for-INTEGRITY.patch). The layer talks to the GPU itself (/dev/bvc5),
 * without a Nexus client, and draws into the framebuffer fb0, as the
 * fbdev EGL of the Mali boxes: the OSD plane, which the hardware blends
 * over the video plane. So it goes as on Mali: fb0 at 32 bpp ARGB, the
 * window as large as fb0 and unscaled (as in eglfs_brcmstb), one view at a
 * time, fb0 cleared when the last view is gone. Not tried on a box yet. */
#include "platform.h"
#include "fb.h"

#include <EGL/egl.h>
#include <v3dplatform.h>

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

const char platform_name[] = "v3d";

/* the same v3d driver as with nxpl: eglSwapBuffers waits for the display */
const unsigned platform_frame_interval = 0;

/* the same GPU as the nxpl boxes (GLES 3), where Skia composes fine */
const int platform_skia_composition = 1;

/* the view as large as fb0, as eglfs_brcmstb's screenSize() */
void platform_view_size(uint32_t *width, uint32_t *height)
{
	fb_view_size(width, height);
}

static V3D_PlatformHandle v3d;

void platform_init(void)
{
	if (v3d)
		return;
	fb_set_argb32();
	V3D_RegisterDisplayPlatform(&v3d, EGL_DEFAULT_DISPLAY);
}

/* as eglfs_brcmstb's createNativeWindow() */
void *platform_window_create(uint32_t width, uint32_t height)
{
	V3D_NativeWindowInfo info;
	void *window;

	memset(&info, 0, sizeof(info));
	info.width = width;
	info.height = height;
	info.stretch = false;
	info.clientID = 0;
	info.zOrder = 0;
	window = V3D_CreateNativeWindow(&info);
	if (!window)
		fprintf(stderr, "wpebackend-stb: no V3D native window\n");
	return window;
}

void platform_window_destroy(void *window)
{
	V3D_DestroyNativeWindow(window);
}

void platform_views_closed(void)
{
	fb_clear();
}
