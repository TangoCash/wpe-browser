/* wpebackend-stb: libwpe backend for the set-top boxes (Broadcom nxpl or v3dplatform, Mali fbdev) */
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
 * Mali and v3d: the size of the framebuffer (fb0), whatever is asked for
 * (Mali: the hardware scales it). */
struct wpe_view_backend *wpe_stb_view_backend_create(uint32_t width, uint32_t height);

/* The size wpe_stb_view_backend_create() makes of width x height (Mali:
 * the framebuffer's), in place. */
void wpe_stb_view_size(uint32_t *width, uint32_t *height);

/* Whether WebKit may compose the layers with Skia on this box's GL. 0 (Mali,
 * where an unpatched Skia has no GPU context): the browser turns off WebKit's
 * feature "UseSkiaForComposition" in the settings of each web view, so that
 * TextureMapper composes, or the web process dies at its first frame. 0 on
 * the Vu+ too, whose older driver is not known to work with Skia;
 * WPE_STB_SKIA=0 or 1 in the environment overrides it. */
int wpe_stb_skia_composition(void);

#ifdef __cplusplus
}
#endif

#endif
