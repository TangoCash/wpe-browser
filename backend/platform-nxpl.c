/* wpebackend-stb, Broadcom Nexus boxes: EGL renders into an NXPL native
 * window on the graphics plane, as WPEBackend-rdk's bcm-nexus backend and
 * our qt5base eglfs_nxpl patch (package/qt5/qt5base/patches) do; the window
 * is scaled to the display. The driver's functions come through dlsym()
 * (platform.c), the declarations are ours. */
#include "platform.h"

#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

/* from our qt5base patch (package/qt5/qt5base/patches/0001-eglfs-brcm-nexus-platform.patch) */
typedef void *NXPL_PlatformHandle;
typedef enum { NEXUS_BlendFactor_eZero } NEXUS_BlendFactor;
typedef struct {
	NEXUS_BlendFactor a, b;
	bool subtract_cd;
	NEXUS_BlendFactor c, d;
	bool subtract_e;
	NEXUS_BlendFactor e;
} NEXUS_BlendEquation;
typedef struct {
	uint32_t width, height, x, y;
	bool stretch;
	uint32_t clientID, zOrder;
	NEXUS_BlendEquation colorBlend, alphaBlend;
	uint32_t magic;
} NXPL_NativeWindowInfoEXT;
static void (*NXPL_RegisterNexusDisplayPlatform)(NXPL_PlatformHandle *handle, void *display);
static void (*NXPL_GetDefaultNativeWindowInfoEXT)(NXPL_NativeWindowInfoEXT *info);
static void *(*NXPL_CreateNativeWindowEXT)(const NXPL_NativeWindowInfoEXT *info);
static void (*NXPL_DestroyNativeWindow)(void *nativeWin);
/* how the process joins the Nexus server of the box's driver; the Vu+ boxes
 * have no libnexus, but libdvb_client, whose NxClient_* functions their
 * libnxpl calls: these need the connection NxClient_Join makes (as
 * oe-alliance's bcm_nxpl_ctx.c for RetroArch) */
static const struct {
	const char *lib, *join;
} servers[] = {
	{"libnexus.so", "NEXUS_Platform_AuthenticatedJoin"},
	{"libdvb_client.so", "NxClient_Join"},
};
static int (*join)(const void *settings);
static const char *join_name;

/* the GL driver first: libnxpl takes its BEGL_* functions from it */
static int probe(void)
{
	void *nexus = NULL, *lib;
	unsigned i;

	if (!platform_load("libv3ddriver.so"))
		return 0;
	for (i = 0; i < sizeof(servers) / sizeof(servers[0]); i++)
		if ((nexus = platform_load(servers[i].lib)))
			break;
	if (!nexus || !(lib = platform_load("libnxpl.so")))
		return 0;
	join_name = servers[i].join;
	NXPL_RegisterNexusDisplayPlatform = platform_sym(lib, "NXPL_RegisterNexusDisplayPlatform");
	NXPL_GetDefaultNativeWindowInfoEXT = platform_sym(lib, "NXPL_GetDefaultNativeWindowInfoEXT");
	NXPL_CreateNativeWindowEXT = platform_sym(lib, "NXPL_CreateNativeWindowEXT");
	NXPL_DestroyNativeWindow = platform_sym(lib, "NXPL_DestroyNativeWindow");
	join = platform_sym(nexus, join_name);
	return NXPL_RegisterNexusDisplayPlatform && NXPL_GetDefaultNativeWindowInfoEXT && NXPL_CreateNativeWindowEXT &&
	       NXPL_DestroyNativeWindow && join;
}

static void view_size(uint32_t *width, uint32_t *height)
{
	(void)width;
	(void)height;
}

static NXPL_PlatformHandle nxpl;

static void init(void)
{
	if (nxpl)
		return;
	/* the web process joins the Nexus server of the box's driver as a
	   client; without it, nxpl has no display to register with */
	int rc = join(NULL);
	if (rc)
		fprintf(stderr, "wpebackend-stb: %s failed (%d)\n", join_name, rc);
	NXPL_RegisterNexusDisplayPlatform(&nxpl, NULL);
	fprintf(stderr, "wpebackend-stb: nxpl display platform %p\n", nxpl);
}

static void *window_create(uint32_t width, uint32_t height)
{
	NXPL_NativeWindowInfoEXT info;
	NXPL_GetDefaultNativeWindowInfoEXT(&info);
	info.x = 0;
	info.y = 0;
	info.width = width;
	info.height = height;
	/* scaled to the display, whatever the video mode */
	info.stretch = true;
	/* every window on the display needs a client ID of its own, in this
	   process or another (a second view, a second browser): with one in use
	   nxpl gives no surface ("Failed to acquire compositing client surface
	   for client id N") and a window of NULL. The IDs are a small table
	   (large ones get nothing at all): the first free one, which also puts
	   a later window above the earlier ones. */
	for (uint32_t id = 0; id < 16; id++) {
		info.clientID = info.zOrder = id;
		void *window = NXPL_CreateNativeWindowEXT(&info);
		if (window)
			return window;
	}
	fprintf(stderr, "wpebackend-stb: no free nxpl client ID\n");
	return NULL;
}

static void window_destroy(void *window)
{
	NXPL_DestroyNativeWindow(window);
}

/* NXPL: the surfaces go with their clients */
static void views_closed(void)
{
}

/* Skia composes on the hd5x and the Vu+ alike. With TextureMapper the Vu+
 * (Ultimo 4K) brought back an old picture, whole or its upper half, when the
 * last frame of a page had nothing left to paint, and kept it on the screen */
static int skia_composition(void)
{
	return 1;
}

const struct platform platform_nxpl = {
	.name = "nxpl",
	.probe = probe,
	.view_size = view_size,
	.views_closed = views_closed,
	.init = init,
	.window_create = window_create,
	.window_destroy = window_destroy,
	/* nxpl waits for the display in eglSwapBuffers */
	.frame_interval = 0,
	.skia_composition = skia_composition,
};
