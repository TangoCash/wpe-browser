/* wpebackend-stb: the framebuffer fb0 (see fb.h) */
#include "fb.h"

#include <fcntl.h>
#include <linux/fb.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

static int fb_get(int fd, struct fb_var_screeninfo *vinfo)
{
	memset(vinfo, 0, sizeof(*vinfo));
	return ioctl(fd, FBIOGET_VSCREENINFO, vinfo);
}

void fb_view_size(uint32_t *width, uint32_t *height)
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

void fb_set_argb32(void)
{
	struct fb_var_screeninfo vinfo;
	int fd = open(FB_DEVICE, O_RDWR | O_CLOEXEC);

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

void fb_clear(void)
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
