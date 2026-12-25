/* wpe-browser: the web mode, the remote control on pages made for the desk.
 *
 * HbbTV applications get their keys as script events (hbbtv.c); ordinary
 * pages expect a mouse and a keyboard. The events here are real ones, given
 * to WebKit through libwpe, so that links, forms and frames of other sites
 * behave as they do on a desk:
 *
 *   arrows, OK      tab stops: left and right are Shift+Tab and Tab, up and
 *                   down the arrow keys (WebKit's spatial navigation), OK is
 *                   Enter, in a text field it opens the on-screen keyboard,
 *                   on a check box or list it is the space key;
 *                   pointer: the arrows move it, OK clicks
 *   BLUE            tab stops <-> pointer
 *   YELLOW          an address to go to
 *   CH+ CH-, page   scroll
 *   EXIT, BACK      close the on-screen keyboard, leave full screen, the page
 *                   before; with none of them the hint how to quit
 *   play/pause, wind   space, left and right arrow, as most players have it
 *   a USB keyboard  types (German layout: the boxes have no xkb data)
 *
 * The on-screen keyboard, the pointer's picture and the hints are
 * js/web_nav.js, in a script world of its own: the pages neither see it nor
 * reach its message handler. What the on-screen keyboard types comes back
 * here and goes to the page as real keys, into whatever field has the focus,
 * those in frames too. Wheel events do not scroll on this backend: a script
 * does.
 */
#include "web.h"

#include <linux/input.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define WORLD "wpe-browser"

/* keysyms, which libwpe takes as key codes */
#define SYM_BACKSPACE 0xff08
#define SYM_TAB 0xff09
#define SYM_ENTER 0xff0d
#define SYM_LEFT 0xff51
#define SYM_UP 0xff52
#define SYM_RIGHT 0xff53
#define SYM_DOWN 0xff54
#define SYM_DELETE 0xffff

static WebKitWebView *web;
static struct wpe_view_backend *target;
static unsigned width, height;
static double px, py, speed;     /* the pointer */
static int dx, dy;               /* where it is going */
static guint mover;
static gboolean pointing;        /* the arrows move the pointer, not the focus */
static gboolean pad;             /* the on-screen keyboard is open: the arrows and OK are its own */
static enum { ON_OTHER, ON_TEXT, ON_TOGGLE } focus; /* what has the focus, for OK */
static WebKitScriptMessageReply *list; /* the list of a <select> is open */
static JSCContext *list_context;
static gboolean shift, ctrl, altgr;

static void run(const char *js, GAsyncReadyCallback done)
{
	webkit_web_view_evaluate_javascript(web, js, -1, WORLD, NULL, NULL, done, NULL);
}

static uint32_t now_ms(void)
{
	return (uint32_t)(g_get_monotonic_time() / 1000);
}

/* ---- the events ---------------------------------------------------------- */

static void send_pointer(enum wpe_input_pointer_event_type type, unsigned button, unsigned state)
{
	struct wpe_input_pointer_event e = {
		.type = type,
		.time = now_ms(),
		.x = (int)px,
		.y = (int)py,
		.button = button,
		.state = state,
		.modifiers = button && state ? wpe_input_pointer_modifier_button1 : 0,
	};
	wpe_view_backend_dispatch_pointer_event(target, &e);
}

static void send_key(uint32_t sym, unsigned short code, gboolean down, gboolean with_shift)
{
	struct wpe_input_keyboard_event e = {
		.time = now_ms(),
		.key_code = sym,
		.hardware_key_code = code + 8u, /* as X11 and xkb count */
		.pressed = down,
		.modifiers = (with_shift ? wpe_input_keyboard_modifier_shift : 0) | (ctrl ? wpe_input_keyboard_modifier_control : 0),
	};
	wpe_view_backend_dispatch_keyboard_event(target, &e);
}

static void press(uint32_t sym, unsigned short code, gboolean with_shift)
{
	send_key(sym, code, TRUE, with_shift);
	send_key(sym, code, FALSE, with_shift);
}

/* ---- the pointer ----------------------------------------------------------- */

static gboolean on_move(gpointer d)
{
	(void)d;
	if (!dx && !dy) {
		mover = 0;
		return G_SOURCE_REMOVE;
	}
	/* slow enough for a single step, fast enough across the screen */
	speed = MIN(speed * 1.06, width / 58.0);
	px = CLAMP(px + dx * speed, 0, width - 1.0);
	py = CLAMP(py + dy * speed, 0, height - 1.0);
	send_pointer(wpe_input_pointer_event_type_motion, 0, 0);
	return G_SOURCE_CONTINUE;
}

static void halt(void)
{
	dx = dy = 0;
}

static void pointer_key(unsigned short code, int value)
{
	int *axis = code == KEY_LEFT || code == KEY_RIGHT ? &dx : &dy;
	int sign = code == KEY_LEFT || code == KEY_UP ? -1 : 1;
	if (value == 2)
		return;
	if (value)
		*axis = sign;
	else if (*axis == sign) /* not when the other direction took over */
		*axis = 0;
	if (value && !mover) {
		speed = width / 420.0;
		mover = g_timeout_add(16, on_move, NULL);
	}
}

/* ---- the page's side: js/web_nav.js ---------------------------------------- */

static void go(const char *text)
{
	char *t = g_strstrip(g_strdup(text));
	if (*t) {
		char *scheme = g_uri_parse_scheme(t);
		/* "example.org:8080" has no scheme, though it looks like one */
		gboolean whole = scheme && (strstr(t, "://") || !strcmp(scheme, "about"));
		char *uri = whole ? g_strdup(t) : g_strconcat("https://", t, NULL);
		webkit_web_view_load_uri(web, uri);
		g_free(uri);
		g_free(scheme);
	}
	g_free(t);
}

/* the page's script waits for what is chosen from the list of a <select>:
 * the number of the entry, -1 for none */
static void answer_list(int n)
{
	if (!list)
		return;
	JSCValue *v = jsc_value_new_number(list_context, n);
	webkit_script_message_reply_return_value(list, v);
	g_object_unref(v);
	webkit_script_message_reply_unref(list);
	g_object_unref(list_context);
	list = NULL;
	list_context = NULL;
}

/* a <select> opens, of a frame perhaps: the top frame shows the entries */
static gboolean on_list(WebKitUserContentManager *m, JSCValue *value, WebKitScriptMessageReply *reply, gpointer d)
{
	(void)m; (void)d;
	answer_list(-1);
	list = webkit_script_message_reply_ref(reply);
	list_context = g_object_ref(jsc_value_get_context(value));
	char *json = jsc_value_to_string(value); /* JSON.stringify()'s, a JavaScript expression as it is */
	char *js = g_strdup_printf("wpeWeb.menu(...%s)", json);
	run(js, NULL);
	g_free(js);
	g_free(json);
	return TRUE;
}

static void on_message(WebKitUserContentManager *m, JSCValue *value, gpointer d)
{
	(void)m; (void)d;
	char *t = jsc_value_to_string(value);
	if (g_str_has_prefix(t, "focus ")) {
		focus = !strcmp(t + 6, "text") ? ON_TEXT : !strcmp(t + 6, "toggle") ? ON_TOGGLE : ON_OTHER;
	} else if (g_str_has_prefix(t, "pad ")) {
		pad = t[4] == '1';
		halt();
		if (!pad)
			answer_list(-1); /* closed without a choice, "pick" comes first */
	} else if (g_str_has_prefix(t, "pick ")) {
		answer_list(atoi(t + 5));
	} else if (!strcmp(t, "open")) {
		/* a click into a text field, of a frame perhaps: the keyboard is the page's */
		run("wpeWeb.open()", NULL);
	} else if (!strcmp(t, "shut")) {
		if (pad)
			run("wpeWeb.shut()", NULL);
	} else if (g_str_has_prefix(t, "go ")) {
		go(t + 3);
	} else if (!strcmp(t, "erase")) {
		press(SYM_BACKSPACE, KEY_BACKSPACE, FALSE);
	} else if (!strcmp(t, "enter")) {
		press(SYM_ENTER, KEY_ENTER, FALSE);
	} else if (g_str_has_prefix(t, "type ")) {
		gunichar c = g_utf8_get_char_validated(t + 5, -1);
		if (c >= 0x20 && c < 0x110000)
			press(c < 0x100 ? c : 0x1000000 | c, 0, g_unichar_isupper(c));
	}
	g_free(t);
}

/* back: what web_nav.js has open, else the page before, else the hint */
static void back_done(GObject *o, GAsyncResult *res, gpointer d)
{
	(void)d;
	WebKitWebView *v = WEBKIT_WEB_VIEW(o);
	JSCValue *r = webkit_web_view_evaluate_javascript_finish(v, res, NULL);
	gboolean handled = r && jsc_value_to_boolean(r);
	if (r)
		g_object_unref(r);
	if (handled || !web)
		return;
	if (webkit_web_view_can_go_back(v))
		webkit_web_view_go_back(v);
	else
		run("wpeWeb.hint('quit')", NULL);
}

static void scroll(int direction)
{
	char x[G_ASCII_DTOSTR_BUF_SIZE], y[G_ASCII_DTOSTR_BUF_SIZE];
	g_ascii_dtostr(x, sizeof(x), pointing ? px / width : 0.5);
	g_ascii_dtostr(y, sizeof(y), pointing ? py / height : 0.5);
	char *js = g_strdup_printf("wpeWeb.scroll(%d,%s,%s,%s)", direction, x, y, pointing ? "true" : "false");
	run(js, NULL);
	g_free(js);
}

void web_address(void)
{
	run("wpeWeb.address()", NULL);
}

/* ---- the keys --------------------------------------------------------------- */

/* a German keyboard: plain, with shift, with AltGr. Latin-1 characters are
 * their own keysyms */
static const struct {
	unsigned short code;
	uint16_t sym[3];
} layout[] = {
	{KEY_1, {'1', '!', 0}},
	{KEY_2, {'2', '"', 0xb2}},
	{KEY_3, {'3', 0xa7, 0xb3}},
	{KEY_4, {'4', '$', 0}},
	{KEY_5, {'5', '%', 0}},
	{KEY_6, {'6', '&', 0}},
	{KEY_7, {'7', '/', '{'}},
	{KEY_8, {'8', '(', '['}},
	{KEY_9, {'9', ')', ']'}},
	{KEY_0, {'0', '=', '}'}},
	{KEY_MINUS, {0xdf, '?', '\\'}},
	{KEY_EQUAL, {0xb4, '`', 0}},
	{KEY_Q, {'q', 'Q', '@'}},
	{KEY_W, {'w', 'W', 0}},
	{KEY_E, {'e', 'E', 0}},
	{KEY_R, {'r', 'R', 0}},
	{KEY_T, {'t', 'T', 0}},
	{KEY_Y, {'z', 'Z', 0}},
	{KEY_U, {'u', 'U', 0}},
	{KEY_I, {'i', 'I', 0}},
	{KEY_O, {'o', 'O', 0}},
	{KEY_P, {'p', 'P', 0}},
	{KEY_LEFTBRACE, {0xfc, 0xdc, 0}},
	{KEY_RIGHTBRACE, {'+', '*', '~'}},
	{KEY_A, {'a', 'A', 0}},
	{KEY_S, {'s', 'S', 0}},
	{KEY_D, {'d', 'D', 0}},
	{KEY_F, {'f', 'F', 0}},
	{KEY_G, {'g', 'G', 0}},
	{KEY_H, {'h', 'H', 0}},
	{KEY_J, {'j', 'J', 0}},
	{KEY_K, {'k', 'K', 0}},
	{KEY_L, {'l', 'L', 0}},
	{KEY_SEMICOLON, {0xf6, 0xd6, 0}},
	{KEY_APOSTROPHE, {0xe4, 0xc4, 0}},
	{KEY_BACKSLASH, {'#', '\'', 0}},
	{KEY_102ND, {'<', '>', '|'}},
	{KEY_Z, {'y', 'Y', 0}},
	{KEY_X, {'x', 'X', 0}},
	{KEY_C, {'c', 'C', 0}},
	{KEY_V, {'v', 'V', 0}},
	{KEY_B, {'b', 'B', 0}},
	{KEY_N, {'n', 'N', 0}},
	{KEY_M, {'m', 'M', 0}},
	{KEY_COMMA, {',', ';', 0}},
	{KEY_DOT, {'.', ':', 0}},
	{KEY_SLASH, {'-', '_', 0}},
	{KEY_GRAVE, {'^', 0xb0, 0}},
	{KEY_SPACE, {' ', ' ', ' '}},
	{KEY_BACKSPACE, {SYM_BACKSPACE, SYM_BACKSPACE, 0}},
	{KEY_TAB, {SYM_TAB, SYM_TAB, 0}},
	{KEY_ENTER, {SYM_ENTER, SYM_ENTER, 0}},
	{KEY_KPENTER, {SYM_ENTER, SYM_ENTER, 0}},
	{KEY_DELETE, {SYM_DELETE, SYM_DELETE, 0}},
	/* the remote's */
	{KEY_PLAY, {' ', ' ', 0}},
	{KEY_PAUSE, {' ', ' ', 0}},
	{KEY_PLAYPAUSE, {' ', ' ', 0}},
	{KEY_FASTFORWARD, {SYM_RIGHT, SYM_RIGHT, 0}},
	{KEY_FORWARD, {SYM_RIGHT, SYM_RIGHT, 0}},
	{KEY_REWIND, {SYM_LEFT, SYM_LEFT, 0}},
};

static void pad_key(unsigned short code, int value)
{
	if (value == 0 || (value == 2 && code == KEY_OK))
		return;
	run(code == KEY_LEFT    ? "wpeWeb.key('left')"
	    : code == KEY_RIGHT ? "wpeWeb.key('right')"
	    : code == KEY_UP    ? "wpeWeb.key('up')"
	    : code == KEY_DOWN  ? "wpeWeb.key('down')"
				: "wpeWeb.key('ok')",
	    NULL);
}

static void focus_key(unsigned short code, int value)
{
	switch (code) {
	case KEY_UP:
		send_key(SYM_UP, code, value != 0, shift);
		break;
	case KEY_DOWN:
		send_key(SYM_DOWN, code, value != 0, shift);
		break;
	case KEY_LEFT:
		send_key(SYM_TAB, KEY_TAB, value != 0, TRUE);
		break;
	case KEY_RIGHT:
		send_key(SYM_TAB, KEY_TAB, value != 0, FALSE);
		break;
	case KEY_OK:
		if (value != 1)
			break;
		if (focus == ON_TEXT)
			run("wpeWeb.open()", NULL);
		else if (focus == ON_TOGGLE)
			press(' ', KEY_SPACE, FALSE);
		else
			press(SYM_ENTER, KEY_ENTER, FALSE);
		break;
	}
}

void web_key(unsigned short code, int value)
{
	if (!web)
		return;
	switch (code) {
	case KEY_LEFTSHIFT:
	case KEY_RIGHTSHIFT:
		shift = value != 0;
		return;
	case KEY_LEFTCTRL:
	case KEY_RIGHTCTRL:
		ctrl = value != 0;
		return;
	case KEY_RIGHTALT:
		altgr = value != 0;
		return;
	case KEY_LEFT:
	case KEY_RIGHT:
	case KEY_UP:
	case KEY_DOWN:
		if (pad)
			pad_key(code, value);
		else if (pointing)
			pointer_key(code, value);
		else
			focus_key(code, value);
		return;
	case KEY_OK:
		if (pad)
			pad_key(code, value);
		else if (!pointing)
			focus_key(code, value);
		else if (value != 2) {
			if (value)
				send_pointer(wpe_input_pointer_event_type_motion, 0, 0);
			send_pointer(wpe_input_pointer_event_type_button, 1, value);
		}
		return;
	case KEY_BLUE:
		if (value != 1)
			return;
		pointing = !pointing;
		halt();
		run(pointing ? "wpeWeb.hint('pointer')" : "wpeWeb.hint('focus')", NULL);
		if (pointing)
			send_pointer(wpe_input_pointer_event_type_motion, 0, 0);
		return;
	case KEY_YELLOW:
		if (value == 1)
			web_address();
		return;
	case KEY_CHANNELUP:
	case KEY_PAGEUP:
		if (value)
			scroll(-1);
		return;
	case KEY_CHANNELDOWN:
	case KEY_PAGEDOWN:
		if (value)
			scroll(1);
		return;
	case KEY_EXIT:
	case KEY_BACK:
	case KEY_ESC:
		if (value == 1)
			run("wpeWeb.back()", back_done);
		return;
	}
	for (size_t i = 0; i < G_N_ELEMENTS(layout); i++)
		if (layout[i].code == code) {
			uint16_t sym = layout[i].sym[altgr ? 2 : shift ? 1 : 0];
			if (sym)
				send_key(sym, code, value != 0, shift);
			return;
		}
}

/* ---- start and stop ------------------------------------------------------------ */

/* the focus must be seen from the sofa, whatever the page makes of it; and
 * <video> has no box of its own without a media backend: the size of an
 * empty one, 16:9, unless the page says otherwise (as an attribute:
 * hbbtv_nativevideo.js) */
static const char kCss[] = ":focus-visible{outline:3px solid #e33 !important;outline-offset:2px !important}"
			   "video{display:inline-block;width:300px;aspect-ratio:16/9}";

/* a new page: no field has the focus, no keyboard is open */
static void on_load_changed(WebKitWebView *v, WebKitLoadEvent e, gpointer d)
{
	(void)v; (void)d;
	if (e == WEBKIT_LOAD_COMMITTED) {
		pad = FALSE;
		focus = ON_OTHER;
		answer_list(-1);
		halt();
	}
}

void web_start(WebKitWebView *view, struct wpe_view_backend *backend, unsigned w, unsigned h, const char *data_dir, const char *lang)
{
	web = view;
	target = backend;
	width = w;
	height = h;
	px = w / 2.0;
	py = h / 2.0;
	pointing = pad = shift = ctrl = altgr = FALSE;
	focus = ON_OTHER;

	WebKitUserContentManager *ucm = webkit_web_view_get_user_content_manager(view);
	webkit_user_content_manager_register_script_message_handler(ucm, "wpeWeb", WORLD);
	g_signal_connect(ucm, "script-message-received::wpeWeb", G_CALLBACK(on_message), NULL);
	webkit_user_content_manager_register_script_message_handler_with_reply(ucm, "wpeWebList", WORLD);
	g_signal_connect(ucm, "script-message-with-reply-received::wpeWebList", G_CALLBACK(on_list), NULL);

	char *path = g_build_filename(data_dir, "web_nav.js", NULL), *source = NULL;
	GError *err = NULL;
	if (g_file_get_contents(path, &source, NULL, &err)) {
		char *text = g_strdup_printf("var wpeGerman=%s;\n%s", lang && !g_ascii_strcasecmp(lang, "DEU") ? "true" : "false", source);
		WebKitUserScript *us = webkit_user_script_new_for_world(text, WEBKIT_USER_CONTENT_INJECT_ALL_FRAMES,
									WEBKIT_USER_SCRIPT_INJECT_AT_DOCUMENT_START, WORLD, NULL, NULL);
		webkit_user_content_manager_add_script(ucm, us);
		webkit_user_script_unref(us);
		g_free(text);
		g_free(source);
	} else {
		fprintf(stderr, "script %s: %s\n", path, err->message);
		g_error_free(err);
	}
	g_free(path);

	WebKitUserStyleSheet *css =
		webkit_user_style_sheet_new(kCss, WEBKIT_USER_CONTENT_INJECT_ALL_FRAMES, WEBKIT_USER_STYLE_LEVEL_USER, NULL, NULL);
	webkit_user_content_manager_add_style_sheet(ucm, css);
	webkit_user_style_sheet_unref(css);
	g_signal_connect(view, "load-changed", G_CALLBACK(on_load_changed), NULL);
}

void web_stop(void)
{
	if (mover)
		g_source_remove(mover);
	mover = 0;
	answer_list(-1);
	web = NULL;
	target = NULL;
}
