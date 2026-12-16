/* wpebackend-stb: the framebuffer fb0, for the platforms whose EGL renders
 * straight into it (mali, v3d) */
#ifndef WPEBACKEND_STB_FB_H
#define WPEBACKEND_STB_FB_H

#include <stdint.h>

#define FB_DEVICE "/dev/fb0"

/* width x height made the size of fb0, which the window takes */
void fb_view_size(uint32_t *width, uint32_t *height);

/* fb0 to 32 bpp ARGB, so that its alpha blends it over the video plane */
void fb_set_argb32(void);

/* The driver shows the last frame drawn until someone else draws: after the
 * browser it stays over the video and neutrino's OSD. Both pages of fb0
 * (EGL flips between them) to transparent black, shown from the first one
 * again. */
void fb_clear(void);

#endif
