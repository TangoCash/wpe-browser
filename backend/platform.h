/* wpebackend-stb: what a platform (platform-*.c) provides to the common part */
#ifndef WPEBACKEND_STB_PLATFORM_H
#define WPEBACKEND_STB_PLATFORM_H

#include <stdint.h>

/* name for the log */
extern const char platform_name[];

/* UI process: the size of the view; the platform may override the one
 * asked for (Mali: the framebuffer's, the window can't be scaled) */
void platform_view_size(uint32_t *width, uint32_t *height);

/* UI process: the last view is gone (the browser quits, or closed its
 * views); Mali: fb0 cleared, as the driver keeps the last frame shown */
void platform_views_closed(void);

/* web process: once, before the EGL display is opened */
void platform_init(void);

/* web process: the native window for eglCreateWindowSurface() */
void *platform_window_create(uint32_t width, uint32_t height);
void platform_window_destroy(void *window);

/* minimum time between two frames in ms; 0 when eglSwapBuffers waits for
 * the display itself */
extern const unsigned platform_frame_interval;

/* whether WebKit may compose the layers with Skia on this GL; see
 * wpe_stb_skia_composition() */
extern const int platform_skia_composition;

#endif
