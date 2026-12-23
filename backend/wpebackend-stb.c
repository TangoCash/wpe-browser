/* libWPEBackend-stb: a libwpe backend for the set-top boxes.
 *
 * The web process renders with EGL straight into a native window of the
 * box's driver (platform-nxpl.c: Broadcom NXPL window on the graphics
 * plane; platform-v3d.c: V3D window of the v3dplatform layer on fb0;
 * platform-mali.c: Mali fbdev window on fb0), chosen at run time by the
 * driver the box has (platform.c). The UI process side
 * only hands out the size and the activity state; nothing is passed between
 * the processes (the host fds are one end of a socketpair nobody reads).
 */
#include "wpe-stb.h"
#include "platform.h"

#include <wpe/wpe.h>
#include <wpe/wpe-egl.h>

#include <glib.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static int spare_fd(void)
{
	int fds[2];
	if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, fds) < 0)
		return -1;
	/* the other end stays open for the life of the process: the peer
	 * never sees EOF */
	return fds[0];
}

/* ---- UI process: renderer host ------------------------------------- */

static void *host_create(void) { return (void *)1; }
static void host_destroy(void *data) { (void)data; }
static int host_create_client(void *data)
{
	(void)data;
	return spare_fd();
}

static struct wpe_renderer_host_interface host_interface = {
	.create = host_create,
	.destroy = host_destroy,
	.create_client = host_create_client,
};

/* ---- UI process: view backend (wpe-stb.h) ------------------------- */

struct view {
	struct wpe_view_backend *backend;
	uint32_t width, height;
};

/* views of this process; the last one closed lets the platform clear up */
static unsigned views;

static void *view_create(void *params, struct wpe_view_backend *backend)
{
	const uint32_t *size = params;
	struct view *v = calloc(1, sizeof(*v));
	v->backend = backend;
	v->width = size[0];
	v->height = size[1];
	views++;
	return v;
}

static void view_destroy(void *data)
{
	free(data);
	if (views && !--views)
		platform_get()->views_closed();
}

static void view_initialize(void *data)
{
	struct view *v = data;
	wpe_view_backend_dispatch_set_size(v->backend, v->width, v->height);
	wpe_view_backend_add_activity_state(v->backend,
		wpe_view_activity_state_visible | wpe_view_activity_state_focused | wpe_view_activity_state_in_window);
}

static int view_get_renderer_host_fd(void *data)
{
	(void)data;
	return spare_fd();
}

static struct wpe_view_backend_interface view_interface = {
	.create = view_create,
	.destroy = view_destroy,
	.initialize = view_initialize,
	.get_renderer_host_fd = view_get_renderer_host_fd,
};

__attribute__((visibility("default"))) void wpe_stb_view_size(uint32_t *width, uint32_t *height)
{
	if (!*width || !*height) {
		*width = 1280;
		*height = 720;
	}
	platform_get()->view_size(width, height);
}

__attribute__((visibility("default"))) int wpe_stb_skia_composition(void)
{
	/* WPE_STB_SKIA=0 or 1 overrides the platform, to compare on a box */
	const char *env = getenv("WPE_STB_SKIA");
	if (env && (*env == '0' || *env == '1'))
		return *env == '1';
	return platform_get()->skia_composition();
}

__attribute__((visibility("default"))) struct wpe_view_backend *wpe_stb_view_backend_create(uint32_t width, uint32_t height)
{
	/* read by view_create() before this returns */
	uint32_t size[2] = {width, height};
	wpe_stb_view_size(&size[0], &size[1]);
	return wpe_view_backend_create_with_backend_interface(&view_interface, size);
}

/* ---- web process: EGL display -------------------------------------- */

static void *egl_create(int host_fd)
{
	close(host_fd);
	platform_get()->init();
	return (void *)1;
}

static void egl_destroy(void *data)
{
	(void)data;
}

static EGLNativeDisplayType egl_get_native_display(void *data)
{
	(void)data;
	return (EGLNativeDisplayType)0; /* EGL_DEFAULT_DISPLAY */
}

static uint32_t egl_get_platform(void *data)
{
	(void)data;
	return 0; /* eglGetDisplay */
}

static struct wpe_renderer_backend_egl_interface egl_interface = {
	.create = egl_create,
	.destroy = egl_destroy,
	.get_native_display = egl_get_native_display,
	.get_platform = egl_get_platform,
};

/* ---- web process: the window target -------------------------------- */

struct target {
	struct wpe_renderer_backend_egl_target *target;
	void *window;
	uint32_t width, height;
	GMainContext *context; /* the compositor thread's */
	GSource *pending;
	gint64 last_frame; /* monotonic, us: frame_will_render */
};

static void *target_create(struct wpe_renderer_backend_egl_target *target, int host_fd)
{
	close(host_fd);
	struct target *t = calloc(1, sizeof(*t));
	t->target = target;
	return t;
}

static void target_drop_pending(struct target *t)
{
	if (t->pending) {
		g_source_destroy(t->pending);
		g_source_unref(t->pending);
		t->pending = NULL;
	}
}

static void target_destroy(void *data)
{
	struct target *t = data;
	target_drop_pending(t);
	if (t->window)
		platform_get()->window_destroy(t->window);
	if (t->context)
		g_main_context_unref(t->context);
	free(t);
}

static void target_initialize(void *data, void *backend, uint32_t width, uint32_t height)
{
	(void)backend;
	struct target *t = data;
	t->window = platform_get()->window_create(width, height);
	t->width = width;
	t->height = height;
	fprintf(stderr, "wpebackend-stb: %s window %ux%u %p\n", platform_get()->name, width, height, t->window);
}

static EGLNativeWindowType target_get_native_window(void *data)
{
	return (EGLNativeWindowType)((struct target *)data)->window;
}

static void target_resize(void *data, uint32_t width, uint32_t height)
{
	struct target *t = data;
	if (width != t->width || height != t->height)
		fprintf(stderr, "wpebackend-stb: resize to %ux%u ignored (window %ux%u)\n", width, height, t->width, t->height);
}

static void target_frame_will_render(void *data)
{
	struct target *t = data;
	if (!t->context) {
		GMainContext *c = g_main_context_get_thread_default();
		t->context = g_main_context_ref(c ? c : g_main_context_default());
	}
	t->last_frame = g_get_monotonic_time();
}

static gboolean target_complete(gpointer data)
{
	struct target *t = data;
	g_source_unref(t->pending);
	t->pending = NULL;
	wpe_renderer_backend_egl_target_dispatch_frame_complete(t->target);
	return G_SOURCE_REMOVE;
}

/* eglSwapBuffers has returned: the next frame may start, from the
 * compositor's run loop, not inside its call. nxpl waits for the display
 * in eglSwapBuffers; elsewhere the frames are held to
 * the platform's frame_interval, counted from the start of this one. */
static void target_frame_rendered(void *data)
{
	struct target *t = data;
	if (t->pending)
		return;
	gint64 wait = 0;
	unsigned interval = platform_get()->frame_interval;
	if (interval) {
		gint64 due = t->last_frame + (gint64)interval * 1000;
		wait = (due - g_get_monotonic_time() + 999) / 1000;
		if (wait < 0)
			wait = 0;
		if (wait > interval)
			wait = interval;
	}
	t->pending = wait ? g_timeout_source_new((guint)wait) : g_idle_source_new();
	g_source_set_priority(t->pending, G_PRIORITY_DEFAULT);
	g_source_set_callback(t->pending, target_complete, t, NULL);
	g_source_attach(t->pending, t->context ? t->context : g_main_context_default());
}

static void target_deinitialize(void *data)
{
	struct target *t = data;
	target_drop_pending(t);
	if (t->window) {
		platform_get()->window_destroy(t->window);
		t->window = NULL;
	}
}

static struct wpe_renderer_backend_egl_target_interface target_interface = {
	.create = target_create,
	.destroy = target_destroy,
	.initialize = target_initialize,
	.get_native_window = target_get_native_window,
	.resize = target_resize,
	.frame_will_render = target_frame_will_render,
	.frame_rendered = target_frame_rendered,
	.deinitialize = target_deinitialize,
};

/* ---- web process: offscreen (none: WebKit takes a pbuffer) ---------- */

static void *offscreen_create(void) { return (void *)1; }
static void offscreen_destroy(void *data) { (void)data; }
static void offscreen_initialize(void *data, void *backend) { (void)data; (void)backend; }
static EGLNativeWindowType offscreen_get_native_window(void *data)
{
	(void)data;
	return (EGLNativeWindowType)0;
}

static struct wpe_renderer_backend_egl_offscreen_target_interface offscreen_interface = {
	.create = offscreen_create,
	.destroy = offscreen_destroy,
	.initialize = offscreen_initialize,
	.get_native_window = offscreen_get_native_window,
};

/* ---- loader -------------------------------------------------------- */

static void *load_object(const char *name)
{
	if (!strcmp(name, "_wpe_renderer_host_interface"))
		return &host_interface;
	if (!strcmp(name, "_wpe_renderer_backend_egl_interface"))
		return &egl_interface;
	if (!strcmp(name, "_wpe_renderer_backend_egl_target_interface"))
		return &target_interface;
	if (!strcmp(name, "_wpe_renderer_backend_egl_offscreen_target_interface"))
		return &offscreen_interface;
	return NULL;
}

__attribute__((visibility("default"))) struct wpe_loader_interface _wpe_loader_interface = {
	.load_object = load_object,
};
