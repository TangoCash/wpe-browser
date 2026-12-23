/* wpebackend-stb: what a platform (platform-*.c) provides to the common part.
 *
 * All platforms are built in; the one of the box is chosen when it is first
 * needed, by the driver libraries present (platform.c): the backend links
 * none of them, so one build runs on all boxes. */
#ifndef WPEBACKEND_STB_PLATFORM_H
#define WPEBACKEND_STB_PLATFORM_H

#include <stdint.h>

struct platform {
	/* name for the log, and for WPE_STB_PLATFORM */
	const char *name;

	/* whether the driver of the platform is on this box; loads what the
	   platform needs of it (dlopen), so the other calls can use it */
	int (*probe)(void);

	/* UI process: the size of the view; the platform may override the one
	 * asked for (Mali: the framebuffer's, the window can't be scaled) */
	void (*view_size)(uint32_t *width, uint32_t *height);

	/* UI process: the last view is gone (the browser quits, or closed its
	 * views); Mali: fb0 cleared, as the driver keeps the last frame shown */
	void (*views_closed)(void);

	/* web process: once, before the EGL display is opened */
	void (*init)(void);

	/* web process: the native window for eglCreateWindowSurface() */
	void *(*window_create)(uint32_t width, uint32_t height);
	void (*window_destroy)(void *window);

	/* minimum time between two frames in ms; 0 when eglSwapBuffers waits
	 * for the display itself */
	unsigned frame_interval;

	/* whether WebKit may compose the layers with Skia on this GL; see
	 * wpe_stb_skia_composition() */
	int (*skia_composition)(void);
};

extern const struct platform platform_nxpl, platform_v3d, platform_mali;

/* the platform of this box: WPE_STB_PLATFORM (nxpl, v3d, mali) if set,
 * else the first whose driver is there; never NULL (nxpl if none is) */
const struct platform *platform_get(void);

/* dlopen() of a driver library for the whole process (RTLD_GLOBAL: the
 * platform libraries take the driver's symbols from it), NULL if missing */
void *platform_load(const char *lib);

/* the function name of lib, or NULL with a message */
void *platform_sym(void *lib, const char *name);

#endif
