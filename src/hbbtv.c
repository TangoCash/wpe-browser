/* wpe-hbbtv: an HbbTV application in a WPE WebKit web view (hbbtv.h).
 *
 * The page: the polyfill's HbbTV/OIPF API (js/hbbtv_polyfill.js) with the
 * channel and language it reads, the XHTML of the applications
 * (js/hbbtv_xhtml.js, application/vnd.hbbtv.xhtml+xml shown as XML), the
 * native video (js/hbbtv_nativevideo.js) and the console on stderr.
 *
 * The player: the page posts {method, path, body} to the message handler
 * "hbbtvPlayer"; the request goes to the receiver's API on the box itself
 * (HbbtvOptions.api_*). The answer's body comes back as the result of the
 * message on a 2xx, an error otherwise. The token is added here: the page
 * never sees it. Requests run in a thread, the main loop goes on.
 *
 * The keys: keydown (pressed, repeated) and keyup (released) with the
 * HbbTV key codes (VK_*, as the polyfill defines them); some applications
 * act on the release, to tell long presses. OK also clicks the focused
 * element. BACK goes to the application first, then to the history; with
 * neither, a hint shows how to quit.
 *
 * The application: createApplication() and destroyApplication() of the
 * polyfill and window.close() come as "open URL" and "exit" to the message
 * handler "hbbtvApp". An application hands over to another with the first
 * and then calls the second: that ends HbbTV (the view's signal "close")
 * only when no other page is being loaded. dvb://current.ait/ addresses are
 * looked up in HbbtvOptions.apps, for links and scripts of a page too.
 */
#include "hbbtv.h"

#include <wpe-stb/wpe-stb.h>

#include <arpa/inet.h>
#include <linux/input.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#ifndef DATADIR
#define DATADIR "/usr/share/wpe-browser"
#endif

/* ---- the state of a view ---------------------------------------------- */

/* shared with the player requests still running when the view goes */
struct state {
	unsigned api_port;
	char *api_path, *api_token;
	gboolean playing; /* a play went through and no stop since (main loop) */
	gboolean hint_shown;
	gboolean pause_next; /* the one play/pause key of some remotes */
	const void *playpause_down;
	int gone; /* web process deaths since gone_since (monotonic, us) */
	gint64 gone_since;
	char **apps; /* HbbtvOptions.apps */
	gboolean loading; /* a page is on its way, not shown yet */
	/* HbbtvOptions.web */
	gboolean web;
	unsigned media_port;
	char *media_token;
	gboolean media_playing; /* as playing, on the media helper */
	gint media_holds; /* the receiver's player has handed over the decoders (atomic) */
	WebKitWebView *view; /* NULL once it is gone */
};

void hbbtv_settings_for_box(WebKitSettings *settings)
{
	if (wpe_stb_skia_composition())
		return;
	WebKitFeatureList *features = webkit_settings_get_all_features();
	gboolean found = FALSE;
	for (gsize i = 0; i < webkit_feature_list_get_length(features); i++) {
		WebKitFeature *f = webkit_feature_list_get(features, i);
		if (!g_strcmp0(webkit_feature_get_identifier(f), "UseSkiaForComposition")) {
			webkit_settings_set_feature_enabled(settings, f, FALSE);
			found = TRUE;
			break;
		}
	}
	webkit_feature_list_unref(features);
	if (!found)
		fprintf(stderr, "hbbtv: WebKit has no feature UseSkiaForComposition, Skia composes\n");
}

static void state_clear(gpointer p)
{
	struct state *s = p;
	g_free(s->api_path);
	g_free(s->api_token);
	g_strfreev(s->apps);
	g_free(s->media_token);
}

static void state_unref(gpointer p)
{
	g_atomic_rc_box_release_full(p, state_clear);
}

static struct state *state_of(WebKitWebView *v)
{
	return g_object_get_data(G_OBJECT(v), "wpe-hbbtv");
}

/* ---- the player --------------------------------------------------------- */

struct request {
	struct state *state;
	gboolean media; /* for the media helper, not the receiver's player */
	char *method, *path, *body;
	WebKitScriptMessageReply *reply;
	JSCContext *context;
	/* result */
	int status;
	GString *answer;
};

static void request_free(struct request *r)
{
	state_unref(r->state);
	g_free(r->method);
	g_free(r->path);
	g_free(r->body);
	if (r->reply)
		webkit_script_message_reply_unref(r->reply);
	if (r->context)
		g_object_unref(r->context);
	if (r->answer)
		g_string_free(r->answer, TRUE);
	g_free(r);
}

/* HTTP/1.0 to the box itself; the status, the body in *answer */
static int api(const struct state *s, gboolean media, const char *method, const char *path, const char *body, GString *answer)
{
	int status = 0;
	const char *token = media ? s->media_token : s->api_token;
	int fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
	if (fd < 0)
		return 0;
	/* play answers once the stream is open: seconds, for DASH and HLS */
	struct timeval tv = {strcmp(path, "/play") ? 5 : 20, 0};
	setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
	setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
	struct sockaddr_in addr;
	memset(&addr, 0, sizeof(addr));
	addr.sin_family = AF_INET;
	addr.sin_port = htons(media ? s->media_port : s->api_port);
	addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) == 0) {
		GString *req = g_string_new(NULL);
		size_t len = body ? strlen(body) : 0;
		g_string_append_printf(req, "%s %s%s HTTP/1.0\r\nHost: 127.0.0.1\r\n", method, media ? "" : s->api_path, path);
		if (token && *token)
			g_string_append_printf(req, "Authorization: Bearer %s\r\n", token);
		if (len)
			g_string_append(req, "Content-Type: application/json\r\n");
		g_string_append_printf(req, "Content-Length: %zu\r\n\r\n", len);
		if (len)
			g_string_append_len(req, body, len);
		if (write(fd, req->str, req->len) == (ssize_t)req->len) {
			GString *resp = g_string_new(NULL);
			char buf[1024];
			ssize_t n;
			while ((n = read(fd, buf, sizeof(buf))) > 0)
				g_string_append_len(resp, buf, n);
			const char *split = strstr(resp->str, "\r\n\r\n");
			if (sscanf(resp->str, "HTTP/1.%*d %d", &status) != 1)
				status = 0;
			if (answer && split)
				g_string_assign(answer, split + 4);
			if (status < 200 || status > 299) {
				const char *eol = strstr(resp->str, "\r\n");
				fprintf(stderr, "player: %s %s: %.*s\n", method, path, eol ? (int)(eol - resp->str) : 40, resp->str);
			}
			g_string_free(resp, TRUE);
		}
		g_string_free(req, TRUE);
	}
	close(fd);
	return status;
}

/* The media helper needs the decoders, which the receiver's software holds
 * for live TV. Its player closes them and locks TV before it opens a stream;
 * one that does not open (the helper refuses it) leaves it at that until the
 * stop, which brings TV back. No such player: nothing holds the decoders. */
static void hold_decoders(struct state *s, gboolean hold)
{
	if (!g_atomic_int_compare_and_exchange(&s->media_holds, !hold, hold))
		return;
	if (hold) {
		char *body = g_strdup_printf("{\"url\":\"http://127.0.0.1:%u/\"}", s->media_port);
		api(s, FALSE, "POST", "/play", body, NULL);
		g_free(body);
	} else {
		api(s, FALSE, "POST", "/stop", NULL, NULL);
	}
}

static void request_thread(GTask *task, gpointer source, gpointer data, GCancellable *c)
{
	(void)source; (void)c;
	struct request *r = data;
	r->answer = g_string_new(NULL);
	gboolean post = r->media && !strcmp(r->method, "POST");
	if (post && !strcmp(r->path, "/play"))
		hold_decoders(r->state, TRUE);
	r->status = api(r->state, r->media, r->method, r->path, r->body, r->answer);
	if (post && !strcmp(r->path, "/reset"))
		hold_decoders(r->state, FALSE);
	g_task_return_boolean(task, TRUE);
}

/* the web mode: the video plane lies below the page, and a page without a
 * background of its own is white on a desk. See-through only while a video
 * plays (the video script makes the hole in the page) */
static void set_background(struct state *s)
{
	if (!s->web || !s->view)
		return;
	WebKitColor white = {1, 1, 1, 1}, transparent = {0, 0, 0, 0};
	webkit_web_view_set_background_color(s->view, s->playing || s->media_playing ? &transparent : &white);
}

static void request_done(GObject *source, GAsyncResult *res, gpointer d)
{
	(void)source; (void)d;
	struct request *r = g_task_get_task_data(G_TASK(res));
	gboolean ok = r->status >= 200 && r->status <= 299;
	if (ok && !strcmp(r->method, "POST")) {
		gboolean *playing = r->media ? &r->state->media_playing : &r->state->playing;
		gboolean was = *playing;
		if (!strcmp(r->path, "/play"))
			*playing = TRUE;
		/* the helper stops for every jump, the media goes with /reset */
		else if (!strcmp(r->path, r->media ? "/reset" : "/stop"))
			*playing = FALSE;
		if (*playing != was)
			set_background(r->state);
	}
	if (ok) {
		g_strstrip(r->answer->str);
		JSCValue *v = jsc_value_new_string(r->context, r->answer->str);
		webkit_script_message_reply_return_value(r->reply, v);
		g_object_unref(v);
	} else {
		char *msg = r->status ? g_strdup_printf("HTTP %d", r->status) : g_strdup("no answer");
		webkit_script_message_reply_return_error_message(r->reply, msg);
		g_free(msg);
	}
}

static char *property(JSCValue *obj, const char *name)
{
	JSCValue *v = jsc_value_object_get_property(obj, name);
	char *s = v && jsc_value_is_string(v) ? jsc_value_to_string(v) : NULL;
	if (v)
		g_object_unref(v);
	return s;
}

/* "" or /word: the routes of the API, nothing else */
static gboolean valid_path(const char *p)
{
	if (!*p)
		return TRUE;
	if (*p != '/' || strlen(p) > 32)
		return FALSE;
	for (p++; *p; p++)
		if (!g_ascii_islower(*p))
			return FALSE;
	return TRUE;
}

static gboolean take_request(JSCValue *value, WebKitScriptMessageReply *reply, struct state *s, gboolean media)
{
	if (!jsc_value_is_object(value)) {
		webkit_script_message_reply_return_error_message(reply, "bad request");
		return TRUE;
	}
	struct request *r = g_new0(struct request, 1);
	r->state = g_atomic_rc_box_acquire(s);
	r->media = media;
	r->method = property(value, "method");
	r->path = property(value, "path");
	r->body = property(value, "body");
	if (!r->method || !r->path || (strcmp(r->method, "GET") && strcmp(r->method, "POST")) || !valid_path(r->path)) {
		webkit_script_message_reply_return_error_message(reply, "bad request");
		request_free(r);
		return TRUE;
	}
	r->reply = webkit_script_message_reply_ref(reply);
	r->context = g_object_ref(jsc_value_get_context(value));
	GTask *task = g_task_new(NULL, NULL, request_done, NULL);
	g_task_set_task_data(task, r, (GDestroyNotify)request_free);
	g_task_run_in_thread(task, request_thread);
	g_object_unref(task);
	return TRUE;
}

static gboolean on_player_message(WebKitUserContentManager *m, JSCValue *value, WebKitScriptMessageReply *reply, gpointer d)
{
	(void)m;
	return take_request(value, reply, d, FALSE);
}

static gboolean on_media_message(WebKitUserContentManager *m, JSCValue *value, WebKitScriptMessageReply *reply, gpointer d)
{
	(void)m;
	return take_request(value, reply, d, TRUE);
}

void hbbtv_view_stop_player(WebKitWebView *view)
{
	struct state *s = state_of(view);
	if (!s || (!s->playing && !s->media_playing))
		return;
	/* also brings live TV back */
	if (s->playing)
		api(s, FALSE, "POST", "/stop", NULL, NULL);
	if (s->media_playing) {
		api(s, TRUE, "POST", "/reset", NULL, NULL);
		hold_decoders(s, FALSE);
	}
	s->playing = s->media_playing = FALSE;
	set_background(s);
}

/* ---- the keys ------------------------------------------------------------ */

struct key {
	unsigned short code; /* linux/input.h */
	const char *vk;      /* the HbbTV name */
	int value;           /* its key code (CEA-2014) */
};

static const struct key keys[] = {
	{KEY_RED, "VK_RED", 403},
	{KEY_GREEN, "VK_GREEN", 404},
	{KEY_YELLOW, "VK_YELLOW", 405},
	{KEY_BLUE, "VK_BLUE", 406},
	{KEY_LEFT, "VK_LEFT", 37},
	{KEY_UP, "VK_UP", 38},
	{KEY_RIGHT, "VK_RIGHT", 39},
	{KEY_DOWN, "VK_DOWN", 40},
	{KEY_OK, "VK_ENTER", 13},
	{KEY_ENTER, "VK_ENTER", 13},
	{KEY_EXIT, "VK_BACK", 461},
	{KEY_BACK, "VK_BACK", 461},
	{KEY_HOME, "VK_BACK", 461},
	{KEY_ESC, "VK_BACK", 461},
	{KEY_0, "VK_0", 48},
	{KEY_1, "VK_1", 49},
	{KEY_2, "VK_2", 50},
	{KEY_3, "VK_3", 51},
	{KEY_4, "VK_4", 52},
	{KEY_5, "VK_5", 53},
	{KEY_6, "VK_6", 54},
	{KEY_7, "VK_7", 55},
	{KEY_8, "VK_8", 56},
	{KEY_9, "VK_9", 57},
	{KEY_PAUSE, "VK_PAUSE", 19},
	{KEY_PLAY, "VK_PLAY", 415},
	{KEY_STOP, "VK_STOP", 413},
	{KEY_FASTFORWARD, "VK_FAST_FWD", 417},
	{KEY_FORWARD, "VK_FAST_FWD", 417},
	{KEY_REWIND, "VK_REWIND", 412},
	{KEY_NEXT, "VK_NEXT", 425},
	{KEY_PREVIOUS, "VK_PREV", 424},
	{KEY_INFO, "VK_INFO", 457},
	{KEY_TEXT, "VK_TELETEXT", 459},
	{KEY_SUBTITLE, "VK_SUBTITLE", 460},
	{KEY_PAGEUP, "VK_PAGE_UP", 33},
	{KEY_PAGEDOWN, "VK_PAGE_DOWN", 34},
};

static void show_hint(WebKitWebView *v, gboolean show)
{
	state_of(v)->hint_shown = show;
	char *js = g_strdup_printf(
		"(function(show){var id='__wpe_hbbtv_quit_hint',d=document.getElementById(id);"
		"if(!show){if(d)d.remove();return;}"
		"if(!d){d=document.createElement('div');d.id=id;d.textContent='Press MENU to quit';"
		"d.style.cssText='position:fixed;left:50%%;top:50%%;width:480px;height:120px;margin:-60px 0 0 -240px;"
		"background:#000;color:#fff;font:32px sans-serif;line-height:120px;text-align:center;z-index:2147483647';"
		"(document.body||document.documentElement).appendChild(d);}})(%s)",
		show ? "true" : "false");
	webkit_web_view_evaluate_javascript(v, js, -1, NULL, NULL, NULL, NULL, NULL);
	g_free(js);
}

/* back: the application's own (it cancels the key), else the history; only
 * with neither left the hint how to quit */
static void back_done(GObject *o, GAsyncResult *res, gpointer d)
{
	(void)d;
	WebKitWebView *v = WEBKIT_WEB_VIEW(o);
	JSCValue *r = webkit_web_view_evaluate_javascript_finish(v, res, NULL);
	gboolean handled = r && jsc_value_to_boolean(r);
	if (r)
		g_object_unref(r);
	if (handled || !state_of(v))
		return;
	if (webkit_web_view_can_go_back(v)) {
		webkit_web_view_go_back(v);
		return;
	}
	show_hint(v, !state_of(v)->hint_shown);
}

static void send_key(WebKitWebView *v, const struct key *k, gboolean up)
{
	int value = k->value;
	if (!up && state_of(v)->hint_shown && value != 461)
		show_hint(v, FALSE);
	char *js = g_strdup_printf(
		"(function(){var k=(typeof window['%s']==='number')?window['%s']:%d;"
		"var t=document.activeElement||document.body||document.documentElement;"
		"var e=new KeyboardEvent('%s',{bubbles:true,cancelable:true,keyCode:k,which:k});"
		"try{Object.defineProperty(e,'keyCode',{value:k});Object.defineProperty(e,'which',{value:k});}catch(x){}"
		"var handled=!t.dispatchEvent(e);"
		"if(k===13&&%d)t.dispatchEvent(new MouseEvent('click',{bubbles:true,cancelable:true}));"
		"return handled;})()",
		k->vk, k->vk, value, up ? "keyup" : "keydown", !up);
	webkit_web_view_evaluate_javascript(v, js, -1, NULL, NULL, NULL, value == 461 && !up ? back_done : NULL, NULL);
	g_free(js);
}

gboolean hbbtv_view_key(WebKitWebView *v, unsigned short code, int value)
{
	struct state *s = state_of(v);
	if (!s)
		return FALSE;
	gboolean up = value == 0;
	switch (code) {
	case KEY_PLAYPAUSE: {
		/* applications know VK_PLAY and VK_PAUSE (both in the HbbTV key set) */
		static const struct key pause = {KEY_PAUSE, "VK_PAUSE", 19}, play = {KEY_PLAY, "VK_PLAY", 415};
		if (up) {
			if (s->playpause_down)
				send_key(v, s->playpause_down, TRUE);
			s->playpause_down = NULL;
			return TRUE;
		}
		if (value == 1) {
			s->playpause_down = s->pause_next ? &pause : &play;
			s->pause_next = !s->pause_next;
		}
		if (s->playpause_down)
			send_key(v, s->playpause_down, FALSE);
		return TRUE;
	}
	case KEY_PAUSE:
		s->pause_next = FALSE;
		break;
	case KEY_PLAY:
		s->pause_next = TRUE;
		break;
	}
	for (size_t i = 0; i < G_N_ELEMENTS(keys); i++)
		if (keys[i].code == code) {
			send_key(v, &keys[i], up);
			return TRUE;
		}
	return FALSE;
}

/* ---- the page ------------------------------------------------------------- */

#define CURRENT_AIT "dvb://current.ait/"

/* The address of dvb://current.ait/<organisation>.<application>[?...][#...]
 * (ids hexadecimal, ETSI TS 102 796 / TS 102 809): the application's from
 * the AIT, with the query and fragment added; NULL: not signalled. */
static char *app_uri(const struct state *s, const char *uri)
{
	char *end;
	unsigned long org = strtoul(uri + strlen(CURRENT_AIT), &end, 16);
	if (*end != '.')
		return NULL;
	const char *number = end + 1;
	unsigned long id = strtoul(number, &end, 16);
	if (end == number || (*end && *end != '?' && *end != '#'))
		return NULL;
	const char *rest = end;

	const char *url = NULL;
	for (char **a = s->apps; a && *a && !url; a++) {
		char *e;
		unsigned long n = strtoul(*a, &e, 16);
		/* without the organisation the application's id has to do */
		gboolean match = TRUE;
		if (*e == '.') {
			match = n == org;
			n = strtoul(e + 1, &e, 16);
		}
		if (*e == '=' && match && n == id)
			url = e + 1;
	}
	if (!url)
		return NULL;
	if (!*rest)
		return g_strdup(url);
	/* the query goes before a fragment of the application's own address */
	size_t base = strcspn(url, "#"), query = strcspn(rest, "#");
	GString *r = g_string_new_len(url, base);
	if (query) {
		g_string_append_c(r, memchr(url, '?', base) ? '&' : '?');
		g_string_append_len(r, rest + 1, query - 1);
	}
	g_string_append(r, rest[query] ? rest + query : url + base);
	return g_string_free(r, FALSE);
}

gboolean hbbtv_view_load(WebKitWebView *v, const char *uri)
{
	struct state *s = state_of(v);
	char *app = NULL;
	if (g_ascii_strncasecmp(uri, CURRENT_AIT, strlen(CURRENT_AIT)) == 0) {
		app = app_uri(s, uri);
		if (!app) {
			fprintf(stderr, "%s: not an application of the channel\n", uri);
			return FALSE;
		}
		fprintf(stderr, "%s is %s\n", uri, app);
		uri = app;
	}
	s->loading = TRUE;
	webkit_web_view_load_uri(v, uri);
	g_free(app);
	return TRUE;
}

static gboolean emit_close(gpointer d)
{
	WebKitWebView *v = d;
	if (!state_of(v)->loading) {
		fprintf(stderr, "the application ends\n");
		g_signal_emit_by_name(v, "close");
	}
	return G_SOURCE_REMOVE;
}

static void on_app_message(WebKitUserContentManager *m, JSCValue *value, gpointer d)
{
	(void)m;
	WebKitWebView *v = d;
	char *t = jsc_value_to_string(value);
	if (g_str_has_prefix(t, "open ")) {
		fprintf(stderr, "createApplication %s\n", t + 5);
		hbbtv_view_load(v, t + 5);
	} else if (!strcmp(t, "exit")) {
		/* from the main loop: the caller may drop the view then */
		g_idle_add_full(G_PRIORITY_DEFAULT_IDLE, emit_close, g_object_ref(v), g_object_unref);
	}
	g_free(t);
}

/* WebKit closes only windows a script opened */
static const char kCloseJs[] =
	"window.close=function(){webkit.messageHandlers.hbbtvApp.postMessage('exit')};";

static const char kLoadedJs[] =
	"document.body&&document.body.style.setProperty('overflow','hidden');"
	"['appmgr','oipfcfg','oipfCap','oipfDrm'].forEach(function(id){var e=document.getElementById(id);"
	"if(e)e.style.setProperty('visibility','hidden');});";

static void on_load_changed(WebKitWebView *v, WebKitLoadEvent e, gpointer d)
{
	(void)d;
	state_of(v)->loading = e == WEBKIT_LOAD_STARTED || e == WEBKIT_LOAD_REDIRECTED;
	if (e == WEBKIT_LOAD_STARTED) {
		/* a new page: what the last one played stops */
		hbbtv_view_stop_player(v);
	} else if (e == WEBKIT_LOAD_FINISHED) {
		fprintf(stderr, "loaded %s\n", webkit_web_view_get_uri(v));
		if (!state_of(v)->web)
			webkit_web_view_evaluate_javascript(v, kLoadedJs, -1, NULL, NULL, NULL, NULL, NULL);
	}
}

static gboolean on_load_failed(WebKitWebView *v, WebKitLoadEvent e, const char *uri, GError *err, gpointer d)
{
	(void)e; (void)d;
	/* cancelled: by the next page, which is on its way */
	if (!g_error_matches(err, WEBKIT_NETWORK_ERROR, WEBKIT_NETWORK_ERROR_CANCELLED))
		state_of(v)->loading = FALSE;
	fprintf(stderr, "load %s failed: %s\n", uri, err ? err->message : "?");
	return FALSE;
}

/* a web process that dies again at once (at its start, say, where the box's
 * GL fails) is not started over and over, until the next one cannot be
 * spawned any more: a few times, then the view stays empty */
#define GONE_MAX 3
#define GONE_WINDOW_US (30 * G_USEC_PER_SEC)

static void on_process_gone(WebKitWebView *v, WebKitWebProcessTerminationReason r, gpointer d)
{
	(void)d;
	struct state *s = state_of(v);
	gint64 now = g_get_monotonic_time();
	hbbtv_view_stop_player(v);
	if (!s->gone || now - s->gone_since > GONE_WINDOW_US) {
		s->gone = 0;
		s->gone_since = now;
	}
	if (++s->gone > GONE_MAX) {
		fprintf(stderr, "web process gone (%d) %d times in a row, not loading again\n", r, s->gone);
		return;
	}
	fprintf(stderr, "web process gone (%d), loading again\n", r);
	webkit_web_view_reload(v);
}

/* HbbTV applications come as application/vnd.hbbtv.xhtml+xml (CE-HTML ones
 * as application/ce-html+xml), which WebKit does not show and drops: XML
 * types are shown as XML documents (their XHTML elements are HTML ones) */
static gboolean on_decide_policy(WebKitWebView *v, WebKitPolicyDecision *decision, WebKitPolicyDecisionType type, gpointer d)
{
	(void)d;
	if (type == WEBKIT_POLICY_DECISION_TYPE_NAVIGATION_ACTION) {
		/* a link or script to another application of the channel */
		WebKitNavigationAction *a =
			webkit_navigation_policy_decision_get_navigation_action(WEBKIT_NAVIGATION_POLICY_DECISION(decision));
		const char *uri = webkit_uri_request_get_uri(webkit_navigation_action_get_request(a));
		if (!uri || !g_str_has_prefix(uri, CURRENT_AIT))
			return FALSE;
		char *app = g_strdup(uri);
		webkit_policy_decision_ignore(decision);
		hbbtv_view_load(v, app);
		g_free(app);
		return TRUE;
	}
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
		hbbtv_view_load(v, webkit_uri_request_get_uri(req));
	return NULL;
}

/* ---- the page's console ------------------------------------------------ */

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

/* ---- scripts --------------------------------------------------------------- */

static void add_script(WebKitUserContentManager *ucm, const char *source, WebKitUserContentInjectedFrames frames)
{
	WebKitUserScript *us = webkit_user_script_new(source, frames, WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_START, NULL, NULL);
	webkit_user_content_manager_add_script(ucm, us);
	webkit_user_script_unref(us);
}

static void add_script_file(WebKitUserContentManager *ucm, const char *dir, const char *name, WebKitUserContentInjectedFrames frames)
{
	char *path = g_build_filename(dir, name, NULL);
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

/* the inside of a JavaScript string: everything but letters and digits as
 * \u escapes, so nothing in the text can end the string */
static void append_js_text(GString *out, const char *text)
{
	char *valid = g_utf8_make_valid(text, -1);
	glong n = 0;
	gunichar2 *u = g_utf8_to_utf16(valid, -1, NULL, &n, NULL);
	for (glong i = 0; u && i < n; i++) {
		if (u[i] < 128 && g_ascii_isalnum(u[i]))
			g_string_append_c(out, u[i]);
		else
			g_string_append_printf(out, "\\u%04x", u[i]);
	}
	g_free(u);
	g_free(valid);
}

/* the scripts of a web page: <video> on the receiver's player, and with the
 * media helper Media Source Extensions on top of that */
static void web_content(WebKitUserContentManager *ucm, const HbbtvOptions *o, struct state *s, const char *dir)
{
	add_script(ucm, kConsoleJs, WEBKIT_USER_CONTENT_INJECT_ALL_FRAMES);
	/* for hbbtv_nativevideo.js: the page keeps its background around a video */
	add_script(ucm, o->debug ? "window.HBBTV_WEB_PAGE=window.HBBTV_POLYFILL_DEBUG=true;" : "window.HBBTV_WEB_PAGE=true;",
		   WEBKIT_USER_CONTENT_INJECT_TOP_FRAME);
	if (s->media_port) {
		webkit_user_content_manager_register_script_message_handler_with_reply(ucm, "webMedia", NULL);
		g_signal_connect_data(ucm, "script-message-with-reply-received::webMedia", G_CALLBACK(on_media_message),
				      g_atomic_rc_box_acquire(s), (GClosureNotify)(void (*)(void))state_unref, 0);
		/* taken by hbbtv_nativevideo.js, removed by web_mse.js */
		add_script(ucm, "window.__webMedia={};", WEBKIT_USER_CONTENT_INJECT_TOP_FRAME);
	}
	add_script_file(ucm, dir, "hbbtv_nativevideo.js", WEBKIT_USER_CONTENT_INJECT_TOP_FRAME);
	if (s->media_port)
		add_script_file(ucm, dir, "web_mse.js", WEBKIT_USER_CONTENT_INJECT_TOP_FRAME);
}

static WebKitUserContentManager *content(const HbbtvOptions *o, struct state *s)
{
	const char *dir = o->data_dir ? o->data_dir : DATADIR;
	WebKitUserContentManager *ucm = webkit_user_content_manager_new();
	webkit_user_content_manager_register_script_message_handler(ucm, "console", NULL);
	g_signal_connect(ucm, "script-message-received::console", G_CALLBACK(on_console), NULL);
	webkit_user_content_manager_register_script_message_handler_with_reply(ucm, "hbbtvPlayer", NULL);
	g_signal_connect_data(ucm, "script-message-with-reply-received::hbbtvPlayer", G_CALLBACK(on_player_message),
			      g_atomic_rc_box_acquire(s), (GClosureNotify)(void (*)(void))state_unref, 0);
	webkit_user_content_manager_register_script_message_handler(ucm, "hbbtvApp", NULL);
	if (o->filter)
		webkit_user_content_manager_add_filter(ucm, o->filter);
	if (o->web) {
		web_content(ucm, o, s, dir);
		return ucm;
	}
	add_script(ucm, kCloseJs, WEBKIT_USER_CONTENT_INJECT_TOP_FRAME);
	add_script(ucm, kConsoleJs, WEBKIT_USER_CONTENT_INJECT_ALL_FRAMES);
	/* what the polyfill reads: the channel, the language, its log */
	GString *setup = g_string_new(NULL);
	g_string_append_printf(setup,
			       "window.HBBTV_POLYFILL_NS=window.HBBTV_POLYFILL_NS||{};"
			       "window.HBBTV_POLYFILL_NS.preferredLanguage='%s';"
			       "window.HBBTV_POLYFILL_DEBUG=%s;",
			       o->lang ? o->lang : "DEU", o->debug ? "true" : "false");
	if (o->onid >= 0 && o->tsid >= 0 && o->sid >= 0) {
		g_string_append_printf(setup,
				       "window.HBBTV_POLYFILL_NS.currentChannel={'TYPE_TV':12,'channelType':12,"
				       "'onid':%d,'tsid':%d,'sid':%d,'ccid':'ccid:dvb.0','dsd':'','name':'",
				       o->onid, o->tsid, o->sid);
		append_js_text(setup, o->channel ? o->channel : "");
		g_string_append(setup, "'};");
	}
	add_script(ucm, setup->str, WEBKIT_USER_CONTENT_INJECT_ALL_FRAMES);
	g_string_free(setup, TRUE);
	/* XHTML elements in the XML documents of the applications, before
	   anything creates elements */
	add_script_file(ucm, dir, "hbbtv_xhtml.js", WEBKIT_USER_CONTENT_INJECT_ALL_FRAMES);
	/* before the polyfill, which builds its OIPF players on <video>; also in
	   frames, where some applications have their player */
	add_script_file(ucm, dir, "hbbtv_nativevideo.js", WEBKIT_USER_CONTENT_INJECT_ALL_FRAMES);
	/* on top of that: stand-ins for the dash.js and hls.js of the pages */
	add_script_file(ucm, dir, "hbbtv_dash.js", WEBKIT_USER_CONTENT_INJECT_ALL_FRAMES);
	add_script_file(ucm, dir, "hbbtv_hls.js", WEBKIT_USER_CONTENT_INJECT_ALL_FRAMES);
	add_script_file(ucm, dir, "xmlhttprequest_quirks.js", WEBKIT_USER_CONTENT_INJECT_ALL_FRAMES);
	add_script_file(ucm, dir, "hbbtv_polyfill.js", WEBKIT_USER_CONTENT_INJECT_ALL_FRAMES);
	return ucm;
}

/* ---- the view ---------------------------------------------------------------- */

WebKitWebView *hbbtv_view_new(WebKitWebViewBackend *backend, WebKitWebView *related, WebKitNetworkSession *session,
			      const HbbtvOptions *o)
{
	struct state *s = g_atomic_rc_box_new0(struct state);
	s->api_port = o->api_port;
	s->api_path = g_strdup(o->api_path ? o->api_path : "");
	s->api_token = g_strdup(o->api_token);
	s->pause_next = TRUE;
	s->apps = g_strdupv((char **)o->apps);
	s->web = o->web;
	if (o->web) {
		s->media_port = o->media_port;
		s->media_token = g_strdup(o->media_token);
	}

	WebKitSettings *settings = webkit_settings_new_with_settings(
		"enable-write-console-messages-to-stdout", FALSE,
		"enable-developer-extras", FALSE,
		"enable-spatial-navigation", TRUE,
		"media-playback-requires-user-gesture", FALSE,
		"disable-web-security", !o->web,
		"javascript-can-open-windows-automatically", TRUE,
		"enable-page-cache", FALSE,
		NULL);
	hbbtv_settings_for_box(settings);
	char *ua = o->web ? g_strdup(o->user_agent ? o->user_agent : webkit_settings_get_user_agent(settings))
			  : g_strdup_printf("%s HbbTV/1.4.1 (+DRM;;;;;) SmartTV2015", webkit_settings_get_user_agent(settings));
	webkit_settings_set_user_agent(settings, ua);
	g_free(ua);

	WebKitUserContentManager *ucm = content(o, s);
	WebKitWebView *v;
	if (related)
		/* its network session too: another one (WebKit takes the default
		   without) is another data store, and that means another web process */
		v = WEBKIT_WEB_VIEW(g_object_new(WEBKIT_TYPE_WEB_VIEW, "backend", backend, "related-view", related,
						 "network-session", webkit_web_view_get_network_session(related), "settings", settings,
						 "user-content-manager", ucm, NULL));
	else {
		WebKitNetworkSession *own = session ? NULL : webkit_network_session_new_ephemeral();
		v = WEBKIT_WEB_VIEW(g_object_new(WEBKIT_TYPE_WEB_VIEW, "backend", backend, "network-session", session ? session : own,
						 "settings", settings, "user-content-manager", ucm, NULL));
		if (own)
			g_object_unref(own);
	}
	g_signal_connect_object(ucm, "script-message-received::hbbtvApp", G_CALLBACK(on_app_message), v, 0);
	g_object_unref(settings);
	g_object_unref(ucm);
	g_object_set_data_full(G_OBJECT(v), "wpe-hbbtv", s, state_unref);

	s->view = v;
	g_object_add_weak_pointer(G_OBJECT(v), (gpointer *)&s->view);
	WebKitColor transparent = {0, 0, 0, 0};
	webkit_web_view_set_background_color(v, &transparent);
	set_background(s);
	/* the applications are laid out for 1280x720: a larger page is zoomed,
	   the viewport with it, so that the page still measures 1280 wide */
	if (o->view_width > 1280) {
		webkit_web_view_set_zoom_level(v, o->view_width / 1280.0);
		fprintf(stderr, "page width %u, zoom %.2f\n", o->view_width, o->view_width / 1280.0);
	}
	g_signal_connect(v, "load-changed", G_CALLBACK(on_load_changed), NULL);
	g_signal_connect(v, "load-failed", G_CALLBACK(on_load_failed), NULL);
	g_signal_connect(v, "web-process-terminated", G_CALLBACK(on_process_gone), NULL);
	g_signal_connect(v, "create", G_CALLBACK(on_create), NULL);
	g_signal_connect(v, "decide-policy", G_CALLBACK(on_decide_policy), NULL);
	return v;
}

/* ---- the filter -------------------------------------------------------------- */

/* WebKit's content blocker rules (no alternatives in url-filter: one rule
 * each; URLs come normalized, with a "/" after the host); every kind of
 * load, the page itself included. Names only: a public name that resolves
 * to a local address is not caught. */
static const char kLocalRules[] =
	"["
	"{\"trigger\":{\"url-filter\":\"^file:\"},\"action\":{\"type\":\"block\"}},"
	"{\"trigger\":{\"url-filter\":\"^[a-z]+://([^/@]*@)?localhost[:/]\"},\"action\":{\"type\":\"block\"}},"
	"{\"trigger\":{\"url-filter\":\"^[a-z]+://([^/@]*@)?127\\\\.\"},\"action\":{\"type\":\"block\"}},"
	"{\"trigger\":{\"url-filter\":\"^[a-z]+://([^/@]*@)?0\\\\.\"},\"action\":{\"type\":\"block\"}},"
	"{\"trigger\":{\"url-filter\":\"^[a-z]+://([^/@]*@)?\\\\[\"},\"action\":{\"type\":\"block\"}},"
	"{\"trigger\":{\"url-filter\":\"^[a-z]+://([^/@]*@)?10\\\\.\"},\"action\":{\"type\":\"block\"}},"
	"{\"trigger\":{\"url-filter\":\"^[a-z]+://([^/@]*@)?192\\\\.168\\\\.\"},\"action\":{\"type\":\"block\"}},"
	"{\"trigger\":{\"url-filter\":\"^[a-z]+://([^/@]*@)?169\\\\.254\\\\.\"},\"action\":{\"type\":\"block\"}},"
	"{\"trigger\":{\"url-filter\":\"^[a-z]+://([^/@]*@)?172\\\\.1[6-9]\\\\.\"},\"action\":{\"type\":\"block\"}},"
	"{\"trigger\":{\"url-filter\":\"^[a-z]+://([^/@]*@)?172\\\\.2[0-9]\\\\.\"},\"action\":{\"type\":\"block\"}},"
	"{\"trigger\":{\"url-filter\":\"^[a-z]+://([^/@]*@)?172\\\\.3[01]\\\\.\"},\"action\":{\"type\":\"block\"}}"
	"]";

struct filter_wait {
	void (*done)(WebKitUserContentFilter *, void *);
	void *user;
};

static void filter_saved(GObject *o, GAsyncResult *res, gpointer d)
{
	struct filter_wait *w = d;
	GError *err = NULL;
	WebKitUserContentFilter *f = webkit_user_content_filter_store_save_finish(WEBKIT_USER_CONTENT_FILTER_STORE(o), res, &err);
	if (!f) {
		fprintf(stderr, "content filter: %s\n", err ? err->message : "?");
		g_clear_error(&err);
	}
	w->done(f, w->user);
	g_free(w);
	g_object_unref(o);
}

void hbbtv_filter_new(const char *store_dir, void (*done)(WebKitUserContentFilter *, void *), void *user)
{
	struct filter_wait *w = g_new0(struct filter_wait, 1);
	w->done = done;
	w->user = user;
	WebKitUserContentFilterStore *store = webkit_user_content_filter_store_new(store_dir);
	GBytes *rules = g_bytes_new_static(kLocalRules, sizeof(kLocalRules) - 1);
	webkit_user_content_filter_store_save(store, "wpe-hbbtv-local", rules, NULL, filter_saved, w);
	g_bytes_unref(rules);
}
