/* wpebackend-stb: the platform of the box, chosen at run time.
 *
 * The drivers differ by box family: the Broadcom Nexus boxes have nxpl
 * (libnxpl, with libnexus or, on the Vu+, libdvb_client), the Broadcom
 * boxes with the v3dplatform layer libv3dplatform, the HiSilicon boxes the
 * fbdev EGL of libMali. WebKit itself is the same on all of them (libepoxy
 * opens libEGL.so.1 and libGLESv2.so.2, which the image links to its
 * driver). The backend links none of the drivers: the first platform whose
 * library is there wins. */
#include "platform.h"

#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef WPE_STB_PLATFORM_DEFAULT
#define WPE_STB_PLATFORM_DEFAULT NULL
#endif

/* in the order they are tried */
static const struct platform *const platforms[] = {
	&platform_nxpl,
	&platform_v3d,
	&platform_mali,
};
#define N_PLATFORMS (sizeof(platforms) / sizeof(platforms[0]))

void *platform_load(const char *lib)
{
	return dlopen(lib, RTLD_NOW | RTLD_GLOBAL);
}

void *platform_sym(void *lib, const char *name)
{
	void *f = dlsym(lib, name);
	if (!f)
		fprintf(stderr, "wpebackend-stb: %s missing in the driver\n", name);
	return f;
}

static const struct platform *by_name(const char *name)
{
	for (unsigned i = 0; i < N_PLATFORMS; i++)
		if (!strcmp(platforms[i]->name, name))
			return platforms[i];
	fprintf(stderr, "wpebackend-stb: no platform %s\n", name);
	return NULL;
}

static const struct platform *choose(void)
{
	/* WPE_STB_PLATFORM, else the build's, else the one of the driver */
	const char *name = getenv("WPE_STB_PLATFORM");
	if (!name || !*name)
		name = WPE_STB_PLATFORM_DEFAULT;
	if (name) {
		const struct platform *p = by_name(name);
		if (p) {
			if (!p->probe())
				fprintf(stderr, "wpebackend-stb: platform %s asked for, its driver is missing\n", name);
			return p;
		}
	}
	for (unsigned i = 0; i < N_PLATFORMS; i++)
		if (platforms[i]->probe())
			return platforms[i];
	fprintf(stderr, "wpebackend-stb: no driver of a known platform found\n");
	return platforms[0];
}

const struct platform *platform_get(void)
{
	static const struct platform *p;

	if (!p) {
		p = choose();
		fprintf(stderr, "wpebackend-stb: platform %s\n", p->name);
	}
	return p;
}
