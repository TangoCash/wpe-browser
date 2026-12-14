/* wpebackend-stb, Broadcom Nexus boxes: EGL renders into an NXPL native
 * window on the graphics plane, as WPEBackend-rdk's bcm-nexus backend and
 * our qt5base eglfs_nxpl patch (package/qt5/qt5base/patches) do; the window
 * is scaled to the display. */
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
void NXPL_RegisterNexusDisplayPlatform(NXPL_PlatformHandle *handle, void *display);
void NXPL_GetDefaultNativeWindowInfoEXT(NXPL_NativeWindowInfoEXT *info);
void *NXPL_CreateNativeWindowEXT(const NXPL_NativeWindowInfoEXT *info);
void NXPL_DestroyNativeWindow(void *nativeWin);
int NEXUS_Platform_AuthenticatedJoin(const void *settings);

const char platform_name[] = "nxpl";

/* nxpl waits for the display in eglSwapBuffers */
const unsigned platform_frame_interval = 0;

void platform_view_size(uint32_t *width, uint32_t *height)
{
	(void)width;
	(void)height;
}

static NXPL_PlatformHandle nxpl;

void platform_init(void)
{
	if (nxpl)
		return;
	NEXUS_Platform_AuthenticatedJoin(NULL);
	NXPL_RegisterNexusDisplayPlatform(&nxpl, NULL);
}

void *platform_window_create(uint32_t width, uint32_t height)
{
	NXPL_NativeWindowInfoEXT info;
	NXPL_GetDefaultNativeWindowInfoEXT(&info);
	info.x = 0;
	info.y = 0;
	info.width = width;
	info.height = height;
	/* scaled to the display, whatever the video mode */
	info.stretch = true;
	info.clientID = 0;
	info.zOrder = 0;
	return NXPL_CreateNativeWindowEXT(&info);
}

void platform_window_destroy(void *window)
{
	NXPL_DestroyNativeWindow(window);
}
