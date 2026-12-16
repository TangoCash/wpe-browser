/* wpebackend-stb, HiSilicon boxes (Mali-450, fbdev EGL of libMali.so): EGL
 * renders into the framebuffer fb0 through an fbdev_window, as Qt's
 * eglfs_mali integration does (qtbase src/plugins/platforms/eglfs/
 * deviceintegration/eglfs_mali): fb0 set to 32 bpp ARGB, the window as
 * large as fb0. The hardware scales fb0 to the display and blends it over
 * the video plane by its alpha; the window itself can't be stretched, so
 * the view takes fb0's size. */
#include "platform.h"

#include <EGL/fbdev_window.h>

#include <fcntl.h>
#include <linux/fb.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#define FB_DEVICE "/dev/fb0"

const char platform_name[] = "mali";

/* the fbdev driver does not wait for the display in eglSwapBuffers */
const unsigned platform_frame_interval = 16;

/* The Mali-450 has GLES 2.0 only: Skia's GPU backend (Ganesh) gives no
 * context on it (GrDirectContexts::MakeGL() fails), WebKit then paints on the
 * CPU, but its Skia composition dereferences the missing context
 * (ThreadedCompositor, WPE WebKit 2.54) and the web process dies. WebKit's
 * TextureMapper composes with GLES 2.0. */
const int platform_skia_composition = 0;

static int fb_get(int fd, struct fb_var_screeninfo *vinfo)
{
	memset(vinfo, 0, sizeof(*vinfo));
	return ioctl(fd, FBIOGET_VSCREENINFO, vinfo);
}

void platform_view_size(uint32_t *width, uint32_t *height)
{
	struct fb_var_screeninfo vinfo;
	int fd = open(FB_DEVICE, O_RDONLY | O_CLOEXEC);
	if (fd < 0 || fb_get(fd, &vinfo) < 0 || !vinfo.xres || !vinfo.yres) {
		fprintf(stderr, "wpebackend-stb: %s: no size, keeping %ux%u\n", FB_DEVICE, *width, *height);
	} else if (vinfo.xres != *width || vinfo.yres != *height) {
		fprintf(stderr, "wpebackend-stb: %ux%u asked, the framebuffer has %ux%u\n", *width, *height, vinfo.xres, vinfo.yres);
		*width = vinfo.xres;
		*height = vinfo.yres;
	}
	if (fd >= 0)
		close(fd);
}

/* 32 bpp ARGB, as eglfs_mali's platformInit() */
void platform_init(void)
{
	static int done;
	struct fb_var_screeninfo vinfo;
	int fd;

	if (done)
		return;
	done = 1;
	fd = open(FB_DEVICE, O_RDWR | O_CLOEXEC);
	if (fd < 0 || fb_get(fd, &vinfo) < 0) {
		perror("wpebackend-stb: " FB_DEVICE);
		if (fd >= 0)
			close(fd);
		return;
	}
	vinfo.bits_per_pixel = 32;
	vinfo.red.length = vinfo.green.length = vinfo.blue.length = vinfo.transp.length = 8;
	vinfo.blue.offset = 0;
	vinfo.green.offset = 8;
	vinfo.red.offset = 16;
	vinfo.transp.offset = 24;
	if (ioctl(fd, FBIOPUT_VSCREENINFO, &vinfo) < 0)
		perror("wpebackend-stb: " FB_DEVICE ": 32 bpp ARGB");
	close(fd);
}

/* The fbdev driver shows the last frame drawn until someone else draws:
 * after the browser it stayed over the video and neutrino's OSD. Both
 * pages of fb0 (EGL flips between them) to transparent black, shown from
 * the first one again. */
void platform_views_closed(void)
{
	struct fb_var_screeninfo vinfo;
	struct fb_fix_screeninfo finfo;
	size_t size;
	void *mem;
	int fd = open(FB_DEVICE, O_RDWR | O_CLOEXEC);

	if (fd < 0 || fb_get(fd, &vinfo) < 0 || ioctl(fd, FBIOGET_FSCREENINFO, &finfo) < 0) {
		perror("wpebackend-stb: " FB_DEVICE ": clear");
		if (fd >= 0)
			close(fd);
		return;
	}
	size = (size_t)finfo.line_length * vinfo.yres_virtual;
	if (!size || size > finfo.smem_len)
		size = finfo.smem_len;
	mem = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	if (mem != MAP_FAILED) {
		memset(mem, 0, size);
		munmap(mem, size);
	} else {
		perror("wpebackend-stb: " FB_DEVICE ": mmap");
	}
	if (vinfo.yoffset || vinfo.xoffset) {
		vinfo.xoffset = vinfo.yoffset = 0;
		ioctl(fd, FBIOPAN_DISPLAY, &vinfo);
	}
	close(fd);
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
