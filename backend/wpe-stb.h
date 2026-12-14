/* wpebackend-stb: libwpe backend for the set-top boxes (Broadcom nxpl, Mali fbdev) */
#ifndef WPE_STB_H
#define WPE_STB_H

#include <stdint.h>
#include <wpe/wpe.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Loaded by libwpe in the web processes: before the first web view,
 *   wpe_loader_init(WPE_STB_BACKEND_LIBRARY); */
#define WPE_STB_BACKEND_LIBRARY "libWPEBackend-stb.so"

/* The view backend for webkit_web_view_backend_new(): a full-screen
 * surface. nxpl: width x height, scaled to the display (the video mode);
 * Mali: the size of the framebuffer (fb0), which the hardware scales,
 * whatever is asked for. */
struct wpe_view_backend *wpe_stb_view_backend_create(uint32_t width, uint32_t height);

/* The size wpe_stb_view_backend_create() makes of width x height (Mali:
 * the framebuffer's), in place. */
void wpe_stb_view_size(uint32_t *width, uint32_t *height);

#ifdef __cplusplus
}
#endif

#endif
