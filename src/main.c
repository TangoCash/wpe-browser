/* wpe-browser: an HbbTV browser for set-top boxes on WPE WebKit.
 *
 *   wpe-browser [options] URL
 *   wpe-browser --web [options] [URL]
 *     --onid N --tsid N --sid N   the current service (the application's channel)
 *     --channel NAME              its name, some applications go by that
 *     --app [ORG.]APP=URL         an application of the channel (ids hexadecimal), for
 *                                 dvb://current.ait/ORG.APP addresses; one option each
 *     --red                       press RED once the page has loaded: a broadcaster's start
 *                                 application shows a small hint at most until then
 *     --lang LANG                 preferred language (ISO 639-2, default DEU)
 *     --size WxH                  the page (default 1280x720, the HbbTV size;
 *                                 the backend scales it to the display)
 *     --data DIR                  the scripts (default /usr/share/wpe-browser)
 *     --profile DIR               cookies, local storage, IndexedDB: kept across
 *                                 starts, so logins stay (default /var/tuxbox/config/wpe-browser)
 *     --command-fifo PATH         requests ("screenshot", "js CODE"), default /tmp/wpe-browser.cmd
 *     --screen-file PATH          the screenshot, default /tmp/wpe-browser.screen
 *     --enable-script-debugging   the polyfill's and the video script's log
 *
 *     --web                       ordinary web pages instead of HbbTV applications: a pointer, tab
 *                                 stops, an on-screen keyboard (web.c); without a URL it asks for one
 *     --user-agent UA             with --web, instead of WebKit's own
 *     --media-helper PROGRAM      with --web, what plays Media Source Extensions (player/), when it
 *                                 is there (default PREFIX/bin/wpe-media); "" for none
 *
 * One transparent web view, drawn by the GPU through libWPEBackend-stb
 * (backend/), the video plane of the receiver below it. What makes it an
 * HbbTV view (the polyfill's API, video on neutrino's player, the keys) is
 * in hbbtv.c; the remote control is the browser's while it runs (input.c).
 * The page's console goes to stderr.
 */
#include "browser.h"
#include "media.h"
#include "web.h"

#include <wpe-stb/wpe-stb.h>

#include <errno.h>
#include <fcntl.h>
#include <glib-unix.h>
#include <linux/input.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

#ifndef DATADIR
#define DATADIR "/usr/share/wpe-browser"
#endif
#ifndef PROFILEDIR
#define PROFILEDIR "/var/tuxbox/config/wpe-browser"
#endif
/* the HTTP cache in RAM: no flash writes for what is fetched again anyway */
#define CACHEDIR "/tmp/wpe-browser-cache"
#define VERSION "0.1"

#ifndef MEDIAHELPER
#define MEDIAHELPER "/usr/bin/wpe-media"
#endif

WebKitWebView *view;
gboolean web_mode;
static GMainLoop *loop;

static const char *data_dir = DATADIR;
static const char *profile_dir = PROFILEDIR;
static WebKitNetworkSession *session;
static const char *command_fifo = "/tmp/wpe-browser.cmd";
static const char *screen_file = "/tmp/wpe-browser.screen";

/* Web pages write their logins and settings when they are left: the page is
 * left in order, and WebKit gets a moment to store it. Asked a second time
 * the browser quits at once. */
#define LEAVE_MS 1500

static gboolean quit_now(gpointer d)
{
	(void)d;
	g_main_loop_quit(loop);
	return G_SOURCE_REMOVE;
}

void browser_quit(void)
{
	static gboolean leaving;
	if (!web_mode || !view || leaving) {
		g_main_loop_quit(loop);
		return;
	}
	leaving = TRUE;
	webkit_web_view_load_uri(view, "about:blank");
	g_timeout_add(LEAVE_MS, quit_now, NULL);
}

static gboolean on_signal(gpointer d)
{
	(void)d;
	browser_quit();
	return G_SOURCE_REMOVE;
}

/* ---- screenshots ----------------------------------------------------- */

/* the page as shown, with its transparency: "HBBS", width, height (32 bit
 * little endian each), then BGRA rows, not premultiplied */
static void snapshot_done(GObject *o, GAsyncResult *res, gpointer d)
{
	(void)d;
	GError *err = NULL;
	WebKitImage *img = webkit_web_view_get_snapshot_finish(WEBKIT_WEB_VIEW(o), res, &err);
	if (!img) {
		fprintf(stderr, "screenshot: %s\n", err ? err->message : "?");
		g_clear_error(&err);
		return;
	}
	int w = webkit_image_get_width(img), h = webkit_image_get_height(img);
	guint stride = webkit_image_get_stride(img);
	GBytes *bytes = webkit_image_as_bytes(img);
	const guint8 *px = g_bytes_get_data(bytes, NULL);
	char *tmp = g_strconcat(screen_file, ".tmp", NULL);
	FILE *f = fopen(tmp, "wb");
	if (f) {
		guint32 head[3] = {GUINT32_TO_LE(0x53424248), GUINT32_TO_LE((guint32)w), GUINT32_TO_LE((guint32)h)};
		fwrite(head, sizeof(head), 1, f);
		guint8 *row = g_malloc((gsize)w * 4);
		for (int y = 0; y < h; y++) {
			const guint8 *s = px + (gsize)y * stride;
			for (int x = 0; x < w; x++) {
				guint a = s[x * 4 + 3];
				for (int c = 0; c < 3; c++)
					row[x * 4 + c] = a ? (guint8)MIN(255u, (s[x * 4 + c] * 255u + a / 2) / a) : 0;
				row[x * 4 + 3] = (guint8)a;
			}
			fwrite(row, 4, w, f);
		}
		g_free(row);
		fclose(f);
		rename(tmp, screen_file);
	}
	g_free(tmp);
	g_object_unref(img);
}

static void eval_done(GObject *o, GAsyncResult *res, gpointer d)
{
	(void)d;
	GError *err = NULL;
	JSCValue *v = webkit_web_view_evaluate_javascript_finish(WEBKIT_WEB_VIEW(o), res, &err);
	if (v) {
		char *t = jsc_value_to_json(v, 0);
		fprintf(stderr, "js = %s\n", t ? t : "undefined");
		g_free(t);
		g_object_unref(v);
	} else {
		fprintf(stderr, "js ! %s\n", err ? err->message : "?");
		g_clear_error(&err);
	}
}

static void command(const char *line)
{
	if (!view)
		return;
	if (!strcmp(line, "screenshot")) {
		/* with the page's background as it is shown: white in the web mode */
		WebKitColor background;
		webkit_web_view_get_background_color(view, &background);
		webkit_web_view_get_snapshot(view, WEBKIT_SNAPSHOT_REGION_VISIBLE,
					     background.alpha < 1 ? WEBKIT_SNAPSHOT_OPTIONS_TRANSPARENT_BACKGROUND : WEBKIT_SNAPSHOT_OPTIONS_NONE,
					     NULL, snapshot_done, NULL);
	} else if (g_str_has_prefix(line, "js "))
		webkit_web_view_evaluate_javascript(view, line + 3, -1, NULL, NULL, NULL, eval_done, NULL);
	else if (*line)
		fprintf(stderr, "unknown command \"%s\"\n", line);
}

static gboolean on_command(gint fd, GIOCondition c, gpointer d)
{
	(void)c; (void)d;
	char buf[4096];
	ssize_t n;
	GString *commands = g_string_new(NULL);
	while ((n = read(fd, buf, sizeof(buf))) > 0)
		g_string_append_len(commands, buf, n);
	char **lines = g_strsplit(commands->str, "\n", -1);
	for (char **l = lines; *l; l++)
		command(g_strstrip(*l));
	g_strfreev(lines);
	g_string_free(commands, TRUE);
	return G_SOURCE_CONTINUE;
}

/* requests, one per line: "screenshot" (the receiver's own screenshot does
 * not see the plane the page is shown on), "js CODE" (runs CODE in the
 * page, the result goes to the log) */
static void command_start(void)
{
	unlink(command_fifo);
	if (mkfifo(command_fifo, 0600) < 0) {
		fprintf(stderr, "%s: %s\n", command_fifo, strerror(errno));
		return;
	}
	/* read-write: no end of file when a writer goes away */
	int fd = open(command_fifo, O_RDWR | O_NONBLOCK | O_CLOEXEC);
	if (fd >= 0)
		g_unix_fd_add(fd, G_IO_IN, on_command, NULL);
}

/* ---- the view ------------------------------------------------------ */

static struct {
	HbbtvOptions options;
	const char *url;
	unsigned width, height;
	unsigned view_width, view_height; /* what the display makes of it */
} start;

/* --red: a moment after the page has loaded, when it has its key handlers;
 * once more from the start when the page leads on to another one until then.
 * A viewer who presses RED until then wants just that and is ahead of the
 * page: it is the RED that comes anyway, not a second one that closes what
 * the first opened. The same goes for a RED just after it, pressed before the
 * viewer could see what it did. Any other key takes over, and no RED is sent. */
#define RED_LOADED_MS 1500
#define RED_WAIT_MS 10000 /* the viewer waits for a page that never finishes */
#define RED_AFTER_US (1500 * 1000)
static gboolean red;
static gboolean red_held; /* the viewer's RED that was kept back is still down */
static guint red_id;
static gint64 red_sent;

static gboolean send_red(gpointer d)
{
	(void)d;
	red_id = 0;
	red = FALSE;
	red_sent = g_get_monotonic_time();
	hbbtv_view_key(view, KEY_RED, 1);
	hbbtv_view_key(view, KEY_RED, 0);
	return G_SOURCE_REMOVE;
}

static void cancel_red(void)
{
	red = FALSE;
	if (red_id)
		g_source_remove(red_id);
	red_id = 0;
}

gboolean browser_keep_key(int code, int value)
{
	if (red_held && code == KEY_RED && value != 1) {
		red_held = value != 0;
		return TRUE;
	}
	if (code == KEY_RED && value == 1 && red_sent && g_get_monotonic_time() - red_sent < RED_AFTER_US) {
		red_held = TRUE;
		return TRUE;
	}
	if (!red)
		return FALSE;
	/* let go or held on since before the start: the page never saw it go down */
	if (value != 1)
		return TRUE;
	if (code == KEY_RED && view) {
		red_held = TRUE;
		if (!red_id)
			red_id = g_timeout_add(RED_WAIT_MS, send_red, NULL);
		return TRUE;
	}
	cancel_red();
	return FALSE;
}

static void on_loaded(WebKitWebView *v, WebKitLoadEvent e, gpointer d)
{
	(void)v; (void)d;
	if (!red || (e != WEBKIT_LOAD_STARTED && e != WEBKIT_LOAD_FINISHED))
		return;
	if (red_id)
		g_source_remove(red_id);
	red_id = e == WEBKIT_LOAD_FINISHED ? g_timeout_add(RED_LOADED_MS, send_red, NULL) : 0;
}

/* the application ends itself */
static void on_close(WebKitWebView *v, gpointer d)
{
	(void)d;
	/* a window a page opened for itself took its place: back to that */
	if (web_mode)
		webkit_web_view_go_back(v);
	else
		browser_quit();
}

/* --web without an address: asked for on the empty page */
static void on_blank(WebKitWebView *v, WebKitLoadEvent e, gpointer d)
{
	if (e != WEBKIT_LOAD_FINISHED)
		return;
	g_signal_handlers_disconnect_by_func(v, on_blank, d);
	web_address();
}

static void start_view(WebKitUserContentFilter *filter, void *d)
{
	(void)d;
	start.options.filter = filter;
	struct wpe_view_backend *wpe = wpe_stb_view_backend_create(start.width, start.height);
	WebKitWebViewBackend *backend = webkit_web_view_backend_new(wpe, NULL, NULL);
	view = hbbtv_view_new(backend, NULL, session, &start.options);
	if (filter)
		webkit_user_content_filter_unref(filter);
	g_signal_connect(view, "close", G_CALLBACK(on_close), NULL);
	g_signal_connect(view, "load-changed", G_CALLBACK(on_loaded), NULL);
	if (web_mode) {
		web_start(view, wpe, start.view_width, start.view_height, data_dir, start.options.lang);
		if (!start.url) {
			start.url = "about:blank";
			g_signal_connect(view, "load-changed", G_CALLBACK(on_blank), NULL);
		}
	}
	if (!hbbtv_view_load(view, start.url))
		browser_quit();
}

/* ---- the profile ----------------------------------------------------- */

/* A session that keeps its data in profile_dir: cookies (SQLite, written as
 * they change, so a kill keeps them too), local storage and IndexedDB of
 * the applications; logins stay across starts. Without a usable directory
 * an ephemeral one, as before. */
static WebKitNetworkSession *session_new(void)
{
	if (g_mkdir_with_parents(profile_dir, 0700) < 0) {
		fprintf(stderr, "%s: %s, nothing is kept\n", profile_dir, strerror(errno));
		return webkit_network_session_new_ephemeral();
	}
	WebKitNetworkSession *s = webkit_network_session_new(profile_dir, CACHEDIR);
	char *cookies = g_build_filename(profile_dir, "cookies.sqlite", NULL);
	webkit_cookie_manager_set_persistent_storage(webkit_network_session_get_cookie_manager(s), cookies,
						     WEBKIT_COOKIE_PERSISTENT_STORAGE_SQLITE);
	g_free(cookies);
	return s;
}

/* ---- main ---------------------------------------------------------- */

static void usage(const char *name)
{
	fprintf(stderr,
		"usage: %s [--onid N --tsid N --sid N] [--channel NAME] [--app [ORG.]APP=URL]... [--red] [--lang LANG] [--size WxH]\n"
		"       [--data DIR] [--profile DIR]\n"
		"       [--command-fifo PATH] [--screen-file PATH] [--enable-script-debugging] [--allow-local] URL\n"
		"       %s --web [--user-agent UA] [--media-helper PROGRAM] [--lang LANG] ... [URL]\n",
		name, name);
}

int main(int argc, char **argv)
{
	const char *url = NULL, *lang = "DEU", *channel = NULL;
	int onid = -1, tsid = -1, sid = -1;
	unsigned width = 1280, height = 720;
	gboolean debug = FALSE, allow_local = FALSE;
	const char *user_agent = NULL, *media_helper = MEDIAHELPER;
	const char **apps = g_new0(const char *, argc);
	int n_apps = 0;

	for (int i = 1; i < argc; i++) {
		const char *a = argv[i];
		const char *v = i + 1 < argc ? argv[i + 1] : NULL;
		if (!strcmp(a, "--enable-script-debugging"))
			debug = TRUE;
		else if (!strcmp(a, "--allow-local"))
			allow_local = TRUE;
		else if (!strcmp(a, "--red"))
			red = TRUE;
		else if (!strcmp(a, "--web"))
			web_mode = TRUE;
		else if (!strcmp(a, "--help") || !strcmp(a, "-h")) {
			usage(argv[0]);
			return 0;
		} else if (!strcmp(a, "--version")) {
			printf("wpe-browser " VERSION "\n");
			return 0;
		} else if (a[0] == '-' && a[1] == '-' && v) {
			i++;
			if (!strcmp(a, "--onid"))
				onid = atoi(v);
			else if (!strcmp(a, "--tsid"))
				tsid = atoi(v);
			else if (!strcmp(a, "--sid"))
				sid = atoi(v);
			else if (!strcmp(a, "--channel"))
				channel = v;
			else if (!strcmp(a, "--app"))
				apps[n_apps++] = v;
			else if (!strcmp(a, "--lang"))
				lang = v;
			else if (!strcmp(a, "--size"))
				sscanf(v, "%ux%u", &width, &height);
			else if (!strcmp(a, "--user-agent"))
				user_agent = v;
			else if (!strcmp(a, "--media-helper"))
				media_helper = v;
			else if (!strcmp(a, "--data"))
				data_dir = v;
			else if (!strcmp(a, "--profile"))
				profile_dir = v;
			else if (!strcmp(a, "--command-fifo"))
				command_fifo = v;
			else if (!strcmp(a, "--screen-file"))
				screen_file = v;
			else
				fprintf(stderr, "unknown option %s\n", a);
		} else if (a[0] != '-') {
			url = a;
		} else {
			usage(argv[0]);
			return 1;
		}
	}
	if (!url && !web_mode) {
		usage(argv[0]);
		return 1;
	}

	/* one browser at a time */
	int lock = open("/tmp/wpe-browser.lock", O_RDWR | O_CREAT | O_CLOEXEC, 0600);
	if (lock < 0 || flock(lock, LOCK_EX | LOCK_NB) < 0) {
		fprintf(stderr, "wpe-browser is already running\n");
		return 1;
	}

	/* the images have no fontconfig setup of their own: the one wpewebkit
	   installs; https: the CA bundle of the images */
	setenv("FONTCONFIG_FILE", "/etc/fonts/fonts.conf", 0);
	setenv("SSL_CERT_FILE", "/etc/ssl/certs/ca-certificates.crt", 0);

	fprintf(stderr, "wpe-browser " VERSION " (WPE WebKit %u.%u.%u): %s, page %ux%u\n", webkit_get_major_version(),
		webkit_get_minor_version(), webkit_get_micro_version(), url ? url : "no address yet", width, height);

	wpe_loader_init(WPE_STB_BACKEND_LIBRARY);
	loop = g_main_loop_new(NULL, FALSE);

	uint32_t view_width = width, view_height = height;
	wpe_stb_view_size(&view_width, &view_height);
	start.options.data_dir = data_dir;
	start.options.lang = lang;
	start.options.onid = onid;
	start.options.tsid = tsid;
	start.options.sid = sid;
	start.options.channel = channel;
	start.options.apps = apps;
	start.options.debug = debug;
	start.options.view_width = view_width;
	start.view_width = view_width;
	start.view_height = view_height;
	/* neutrino's API; the token from whoever started the browser */
	start.options.api_port = 80;
	start.options.api_path = "/api/v1/hbbtv";
	start.options.api_token = getenv("HBBTV_TOKEN");
	if (web_mode) {
		red = FALSE;
		start.options.web = TRUE;
		start.options.user_agent = user_agent;
		/* what the page's CDM keeps goes with the rest of the profile */
		if (media_start(media_helper, profile_dir, debug)) {
			start.options.media_port = media_port();
			start.options.media_token = media_token();
		}
	}
	session = session_new();
	start.url = url;
	start.width = width;
	start.height = height;
	if (allow_local)
		start_view(NULL, NULL);
	else
		hbbtv_filter_new("/tmp/wpe-browser.filters", start_view, NULL);

	input_start();
	command_start();
	g_unix_signal_add(SIGTERM, on_signal, NULL);
	g_unix_signal_add(SIGINT, on_signal, NULL);
	g_unix_signal_add(SIGHUP, on_signal, NULL);

	g_main_loop_run(loop);

	fprintf(stderr, "quit\n");
	input_stop();
	cancel_red();
	unlink(command_fifo);
	web_stop();
	if (view) {
		hbbtv_view_stop_player(view);
		g_object_unref(view);
	}
	media_stop();
	g_object_unref(session);
	g_free(apps);
	return 0;
}
