/* wpebackend-stb, Broadcom boxes with the v3dplatform layer of their driver
 * (libv3dplatform, e.g. the Edision BCM72604 boxes): EGL renders into a V3D
 * native window, as Qt's eglfs_brcmstb integration of oe-alliance does
 * (meta-oe/recipes-qt5.15/qt5/qtbase-git/0001-Add-eglfs-brcmstb-support-
 * for-INTEGRITY.patch). The layer talks to the GPU itself (/dev/bvc5),
 * without a Nexus client, and draws into the framebuffer fb0, as the
 * fbdev EGL of the Mali boxes: the OSD plane, which the hardware blends
 * over the video plane. So it goes as on Mali: fb0 at 32 bpp ARGB, the
 * window as large as fb0 and unscaled (as in eglfs_brcmstb), one view at a
 * time, fb0 cleared when the last view is gone. The layer's functions come
 * through dlsym() (platform.c); its types as in its v3dplatform.h. Not tried
 * on a box yet. */
#include "platform.h"
#include "fb.h"

#include <EGL/egl.h>

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/* from v3dplatform.h of the driver (edision-libgles) */
typedef void *V3D_PlatformHandle;
typedef struct {
	uint32_t width, height, x, y;
	bool stretch;
	uint32_t clientID, zOrder;
} V3D_NativeWindowInfo;
static void (*V3D_RegisterDisplayPlatform)(V3D_PlatformHandle *handlep, void *display);
static void *(*V3D_CreateNativeWindow)(const V3D_NativeWindowInfo *info);
static void (*V3D_DestroyNativeWindow)(void *nativeWin);

/* libv3dplatform needs libv3ddriver itself */
static int probe(void)
{
	void *lib = platform_load("libv3dplatform.so.2");
	if (!lib)
		lib = platform_load("libv3dplatform.so");
	if (!lib)
		return 0;
	V3D_RegisterDisplayPlatform = platform_sym(lib, "V3D_RegisterDisplayPlatform");
	V3D_CreateNativeWindow = platform_sym(lib, "V3D_CreateNativeWindow");
	V3D_DestroyNativeWindow = platform_sym(lib, "V3D_DestroyNativeWindow");
	return V3D_RegisterDisplayPlatform && V3D_CreateNativeWindow && V3D_DestroyNativeWindow;
}

/* the view as large as fb0, as eglfs_brcmstb's screenSize() */
static void view_size(uint32_t *width, uint32_t *height)
{
	fb_view_size(width, height);
}

static V3D_PlatformHandle v3d;

static void init(void)
{
	if (v3d)
		return;
	fb_set_argb32();
	V3D_RegisterDisplayPlatform(&v3d, EGL_DEFAULT_DISPLAY);
}

/* as eglfs_brcmstb's createNativeWindow() */
static void *window_create(uint32_t width, uint32_t height)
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

static void window_destroy(void *window)
{
	V3D_DestroyNativeWindow(window);
}

static void views_closed(void)
{
	fb_clear();
}

/* the same GPU as the nxpl boxes (GLES 3), where Skia composes fine */
static int skia_composition(void)
{
	return 1;
}

const struct platform platform_v3d = {
	.name = "v3d",
	.probe = probe,
	.view_size = view_size,
	.views_closed = views_closed,
	.init = init,
	.window_create = window_create,
	.window_destroy = window_destroy,
	/* the same v3d driver as with nxpl: eglSwapBuffers waits for the display */
	.frame_interval = 0,
	.skia_composition = skia_composition,
};
