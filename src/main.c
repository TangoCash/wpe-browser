/* wpe-browser: an HbbTV browser for set-top boxes on WPE WebKit.
 *
 *   wpe-browser [options] URL
 *     --onid N --tsid N --sid N   the current service (the application's channel)
 *     --lang LANG                 preferred language (ISO 639-2, default DEU)
 *     --size WxH                  the page (default 1280x720, the HbbTV size;
 *                                 the backend scales it to the display)
 *     --data DIR                  the scripts (default /usr/share/wpe-browser)
 *     --command-fifo PATH         requests ("screenshot", "js CODE"), default /tmp/wpe-browser.cmd
 *     --screen-file PATH          the screenshot, default /tmp/wpe-browser.screen
 *     --enable-script-debugging   the polyfill's and the video script's log
 *
 * One transparent web view, drawn by the GPU through libWPEBackend-stb
 * (backend/), the video plane of the receiver below it. The HbbTV/OIPF API
 * comes from the polyfill (js/hbbtv_polyfill.js), video goes to the
 * receiver's player (js/hbbtv_nativevideo.js, player.c), the remote
 * control is the browser's while it runs (input.c). The page's console
 * goes to stderr.
 */
#include "browser.h"

#include <wpe-stb/wpe-stb.h>

#include <errno.h>
#include <fcntl.h>
#include <glib-unix.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

#ifndef DATADIR
#define DATADIR "/usr/share/wpe-browser"
#endif
#define VERSION "0.1"

WebKitWebView *view;
static GMainLoop *loop;

static const char *data_dir = DATADIR;
static const char *command_fifo = "/tmp/wpe-browser.cmd";
static const char *screen_file = "/tmp/wpe-browser.screen";

void browser_quit(void)
{
	g_main_loop_quit(loop);
}

static gboolean on_signal(gpointer d)
{
	(void)d;
	browser_quit();
	return G_SOURCE_REMOVE;
}

/* ---- the page ------------------------------------------------------ */

/* the polyfill's channel to the browser is the document title */
static void on_title(GObject *o, GParamSpec *p, gpointer d)
{
	(void)p; (void)d;
	const char *title = webkit_web_view_get_title(WEBKIT_WEB_VIEW(o));
	if (!title)
		return;
	if (g_str_has_prefix(title, "createApplication:")) {
		const char *uri = title + strlen("createApplication:");
		fprintf(stderr, "createApplication %s\n", uri);
		webkit_web_view_load_uri(view, uri);
	}
}

static const char kLoadedJs[] =
	"document.body&&document.body.style.setProperty('overflow','hidden');"
	"['appmgr','oipfcfg','oipfCap','oipfDrm'].forEach(function(id){var e=document.getElementById(id);"
	"if(e)e.style.setProperty('visibility','hidden');});";

static void on_load_changed(WebKitWebView *v, WebKitLoadEvent e, gpointer d)
{
	(void)d;
	if (e == WEBKIT_LOAD_STARTED) {
		/* a new page: what the last one played stops */
		player_stop();
	} else if (e == WEBKIT_LOAD_FINISHED) {
		fprintf(stderr, "loaded %s\n", webkit_web_view_get_uri(v));
		webkit_web_view_evaluate_javascript(v, kLoadedJs, -1, NULL, NULL, NULL, NULL, NULL);
	}
}

static gboolean on_load_failed(WebKitWebView *v, WebKitLoadEvent e, const char *uri, GError *err, gpointer d)
{
	(void)v; (void)e; (void)d;
	fprintf(stderr, "load %s failed: %s\n", uri, err ? err->message : "?");
	return FALSE;
}

static void on_process_gone(WebKitWebView *v, WebKitWebProcessTerminationReason r, gpointer d)
{
	(void)d;
	fprintf(stderr, "web process gone (%d), loading again\n", r);
	player_stop();
	webkit_web_view_reload(v);
}

/* HbbTV applications come as application/vnd.hbbtv.xhtml+xml (CE-HTML ones
 * as application/ce-html+xml), which WebKit does not show and drops: XML
 * types are shown as XML documents (their XHTML elements are HTML ones) */
static gboolean on_decide_policy(WebKitWebView *v, WebKitPolicyDecision *decision, WebKitPolicyDecisionType type, gpointer d)
{
	(void)v; (void)d;
	if (type != WEBKIT_POLICY_DECISION_TYPE_RESPONSE)
		return FALSE;
	WebKitResponsePolicyDecision *rd = WEBKIT_RESPONSE_POLICY_DECISION(decision);
	if (webkit_response_policy_decision_is_mime_type_supported(rd))
		return FALSE;
	const char *mime = webkit_uri_response_get_mime_type(webkit_response_policy_decision_get_response(rd));
	if (!mime || !g_str_has_suffix(mime, "+xml"))
		return FALSE;
	webkit_policy_decision_use(decision);
	return TRUE;
}

/* windows the page opens are loaded in its place: one view only */
static WebKitWebView *on_create(WebKitWebView *v, WebKitNavigationAction *a, gpointer d)
{
	(void)d;
	WebKitURIRequest *req = webkit_navigation_action_get_request(a);
	if (req)
		webkit_web_view_load_uri(v, webkit_uri_request_get_uri(req));
	return NULL;
}

/* ---- the page's console -------------------------------------------- */

static void on_console(WebKitUserContentManager *m, JSCValue *v, gpointer d)
{
	(void)m; (void)d;
	char *t = jsc_value_to_string(v);
	fprintf(stderr, "js %s\n", t);
	g_free(t);
}

static const char kConsoleJs[] =
	"(function(){if(!window.webkit||!webkit.messageHandlers.console)return;"
	"for(const l of ['info','log','warn','error']){const o=console[l];"
	"console[l]=function(...a){try{webkit.messageHandlers.console.postMessage(l+': '+a.map(String).join(' '))}catch(e){}"
	"return o.apply(console,a)}}"
	"window.addEventListener('error',function(e){try{webkit.messageHandlers.console.postMessage("
	"'error: '+e.message+' ('+e.filename+':'+e.lineno+')')}catch(x){}})})()";

/* ---- scripts ------------------------------------------------------- */

static void add_script(WebKitUserContentManager *ucm, const char *source, WebKitUserContentInjectedFrames frames)
{
	WebKitUserScript *us = webkit_user_script_new(source, frames, WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_START, NULL, NULL);
	webkit_user_content_manager_add_script(ucm, us);
	webkit_user_script_unref(us);
}

static void add_script_file(WebKitUserContentManager *ucm, const char *name, WebKitUserContentInjectedFrames frames)
{
	char *path = g_build_filename(data_dir, name, NULL);
	char *source = NULL;
	GError *err = NULL;
	if (g_file_get_contents(path, &source, NULL, &err)) {
		add_script(ucm, source, frames);
		g_free(source);
	} else {
		fprintf(stderr, "script %s: %s\n", path, err->message);
		g_error_free(err);
	}
	g_free(path);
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
	if (!strcmp(line, "screenshot"))
		webkit_web_view_get_snapshot(view, WEBKIT_SNAPSHOT_REGION_VISIBLE, WEBKIT_SNAPSHOT_OPTIONS_TRANSPARENT_BACKGROUND, NULL,
					     snapshot_done, NULL);
	else if (g_str_has_prefix(line, "js "))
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

/* ---- main ---------------------------------------------------------- */

static void usage(const char *name)
{
	fprintf(stderr,
		"usage: %s [--onid N --tsid N --sid N] [--lang LANG] [--size WxH] [--data DIR]\n"
		"       [--command-fifo PATH] [--screen-file PATH] [--enable-script-debugging] URL\n",
		name);
}

int main(int argc, char **argv)
{
	const char *url = NULL, *lang = "DEU";
	int onid = -1, tsid = -1, sid = -1;
	unsigned width = 1280, height = 720;
	gboolean debug = FALSE;

	for (int i = 1; i < argc; i++) {
		const char *a = argv[i];
		const char *v = i + 1 < argc ? argv[i + 1] : NULL;
		if (!strcmp(a, "--enable-script-debugging"))
			debug = TRUE;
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
			else if (!strcmp(a, "--lang"))
				lang = v;
			else if (!strcmp(a, "--size"))
				sscanf(v, "%ux%u", &width, &height);
			else if (!strcmp(a, "--data"))
				data_dir = v;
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
	if (!url) {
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
		webkit_get_minor_version(), webkit_get_micro_version(), url, width, height);

	wpe_loader_init(WPE_STB_BACKEND_LIBRARY);
	loop = g_main_loop_new(NULL, FALSE);

	uint32_t view_width = width, view_height = height;
	wpe_stb_view_size(&view_width, &view_height);
	WebKitWebViewBackend *backend = webkit_web_view_backend_new(wpe_stb_view_backend_create(width, height), NULL, NULL);
	WebKitNetworkSession *session = webkit_network_session_new_ephemeral();
	WebKitSettings *settings = webkit_settings_new_with_settings(
		"enable-write-console-messages-to-stdout", FALSE,
		"enable-developer-extras", FALSE,
		"enable-spatial-navigation", TRUE,
		"media-playback-requires-user-gesture", FALSE,
		"allow-file-access-from-file-urls", TRUE,
		"allow-universal-access-from-file-urls", TRUE,
		"disable-web-security", TRUE,
		"javascript-can-open-windows-automatically", TRUE,
		"enable-page-cache", FALSE,
		NULL);
	char *ua = g_strdup_printf("%s HbbTV/1.4.1 (+DRM;;;;;) SmartTV2015", webkit_settings_get_user_agent(settings));
	webkit_settings_set_user_agent(settings, ua);
	g_free(ua);

	WebKitUserContentManager *ucm = webkit_user_content_manager_new();
	webkit_user_content_manager_register_script_message_handler(ucm, "console", NULL);
	g_signal_connect(ucm, "script-message-received::console", G_CALLBACK(on_console), NULL);
	player_register(ucm);
	add_script(ucm, kConsoleJs, WEBKIT_USER_CONTENT_INJECT_ALL_FRAMES);
	/* what the polyfill reads: the channel, the language, its log */
	char *setup = g_strdup_printf(
		"window.HBBTV_POLYFILL_NS=window.HBBTV_POLYFILL_NS||{};"
		"window.HBBTV_POLYFILL_NS.preferredLanguage='%s';"
		"window.HBBTV_POLYFILL_DEBUG=%s;",
		lang, debug ? "true" : "false");
	if (onid >= 0 && tsid >= 0 && sid >= 0) {
		char *channel = g_strdup_printf("%swindow.HBBTV_POLYFILL_NS.currentChannel={'TYPE_TV':12,'channelType':12,"
						"'onid':%d,'tsid':%d,'sid':%d,'name':'','ccid':'ccid:dvb.0','dsd':''};",
						setup, onid, tsid, sid);
		g_free(setup);
		setup = channel;
	}
	add_script(ucm, setup, WEBKIT_USER_CONTENT_INJECT_ALL_FRAMES);
	g_free(setup);
	/* XHTML elements in the XML documents of the applications, before
	   anything creates elements */
	add_script_file(ucm, "hbbtv_xhtml.js", WEBKIT_USER_CONTENT_INJECT_ALL_FRAMES);
	/* before the polyfill, which builds its OIPF players on <video> */
	add_script_file(ucm, "hbbtv_nativevideo.js", WEBKIT_USER_CONTENT_INJECT_TOP_FRAME);
	add_script_file(ucm, "xmlhttprequest_quirks.js", WEBKIT_USER_CONTENT_INJECT_ALL_FRAMES);
	add_script_file(ucm, "hbbtv_polyfill.js", WEBKIT_USER_CONTENT_INJECT_ALL_FRAMES);

	view = WEBKIT_WEB_VIEW(g_object_new(WEBKIT_TYPE_WEB_VIEW, "backend", backend, "network-session", session, "settings", settings,
					    "user-content-manager", ucm, NULL));
	WebKitColor transparent = {0, 0, 0, 0};
	webkit_web_view_set_background_color(view, &transparent);
	/* the applications are laid out for 1280x720: a larger page (the Mali
	   backend takes the framebuffer's size) is zoomed, the viewport with
	   it, so that the page still measures 1280 wide */
	if (view_width > 1280) {
		webkit_web_view_set_zoom_level(view, view_width / 1280.0);
		fprintf(stderr, "page %ux%u, zoom %.2f\n", view_width, view_height, view_width / 1280.0);
	}
	g_signal_connect(view, "notify::title", G_CALLBACK(on_title), NULL);
	g_signal_connect(view, "load-changed", G_CALLBACK(on_load_changed), NULL);
	g_signal_connect(view, "load-failed", G_CALLBACK(on_load_failed), NULL);
	g_signal_connect(view, "web-process-terminated", G_CALLBACK(on_process_gone), NULL);
	g_signal_connect(view, "create", G_CALLBACK(on_create), NULL);
	g_signal_connect(view, "decide-policy", G_CALLBACK(on_decide_policy), NULL);

	input_start();
	command_start();
	g_unix_signal_add(SIGTERM, on_signal, NULL);
	g_unix_signal_add(SIGINT, on_signal, NULL);
	g_unix_signal_add(SIGHUP, on_signal, NULL);

	webkit_web_view_load_uri(view, url);
	g_main_loop_run(loop);

	fprintf(stderr, "quit\n");
	input_stop();
	player_stop();
	unlink(command_fifo);
	g_object_unref(view);
	return 0;
}
