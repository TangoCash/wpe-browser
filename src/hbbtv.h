/* wpe-hbbtv: an HbbTV application in a WPE WebKit web view.
 *
 * What wpe-browser makes of a web view, for other WPE browsers too (as a
 * second view next to their own, for example): the HbbTV/OIPF API of the
 * polyfill, the applications' XHTML, the remote's keys as HbbTV key events,
 * and the page's videos on the receiver's player, through its HTTP API on
 * the box (see js/hbbtv_nativevideo.js and README.md). Everything runs in
 * the main loop of the UI process.
 *
 *   static library libwpe-hbbtv.a, header <wpe-hbbtv/hbbtv.h>; the scripts
 *   in the data directory (default /usr/share/wpe-browser)
 */
#ifndef WPE_HBBTV_H
#define WPE_HBBTV_H

#include <wpe/webkit.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
	/* the scripts (js/); NULL: the default */
	const char *data_dir;
	/* preferred language, ISO 639-2 ("DEU"); NULL: DEU */
	const char *lang;
	/* the application's service; negative: none */
	int onid, tsid, sid;
	/* its name (UTF-8), some applications go by that; NULL: none */
	const char *channel;
	/* the polyfill's and the video script's log */
	gboolean debug;
	/* the width of the view's surface: wider than 1280 (Mali takes the
	   framebuffer's size), the page is zoomed to measure 1280 */
	unsigned view_width;
	/* the receiver's player: HTTP on 127.0.0.1:api_port, the routes below
	   api_path (GET for the state; POST play, pause, resume, stop, seek,
	   window), with "Authorization: Bearer api_token" when there is one */
	unsigned api_port;
	const char *api_path;
	const char *api_token;
	/* added to the view's content filters (hbbtv_filter_new) */
	WebKitUserContentFilter *filter;
	/* the applications the channel signals (AIT), for addresses like
	   dvb://current.ait/<organisation>.<application>: NULL-terminated,
	   each "[ORGANISATION.]APPLICATION=URL", the ids hexadecimal as there;
	   NULL: none */
	const char *const *apps;
	/* not HbbTV but the open web: no HbbTV API and applications' quirks,
	   WebKit's own user agent, its web security on, a white page (the
	   video plane shows only while something plays); the videos on the
	   receiver's player as ever. The keys are the caller's then */
	gboolean web;
	/* with web, instead of WebKit's own user agent; NULL: that */
	const char *user_agent;
	/* with web: the media helper (player/) on 127.0.0.1:media_port, for
	   Media Source Extensions (js/web_mse.js), with "Authorization: Bearer
	   media_token"; 0: none, the pages find no MediaSource */
	unsigned media_port;
	const char *media_token;
} HbbtvOptions;

/* A web view for HbbTV applications on backend. related: a view whose web
 * process and network session it shares, else NULL and session (NULL:
 * an ephemeral one). Transparent, the video plane below it. Its signal
 * "close" is the caller's: the application ends (destroyApplication()
 * without another one opened, window.close()). */
WebKitWebView *hbbtv_view_new(WebKitWebViewBackend *backend, WebKitWebView *related, WebKitNetworkSession *session,
			      const HbbtvOptions *options);

/* Loads uri, which may be a dvb://current.ait/ one (HbbtvOptions.apps).
 * FALSE: the channel has no such application, nothing is loaded. */
gboolean hbbtv_view_load(WebKitWebView *view, const char *uri);

/* A key of linux/input.h to the page (value 1 pressed, 2 repeated, 0
 * released) as keydown/keyup with its HbbTV key code; OK also clicks.
 * BACK goes to the application first, then the history, then shows how to
 * quit. FALSE: not an HbbTV key (MENU, POWER, volume, ...): the caller's. */
gboolean hbbtv_view_key(WebKitWebView *view, unsigned short code, int value);

/* Ends what the view's page plays on the receiver's player or the helper (the page goes
 * away, the browser quits); synchronous. Nothing playing: nothing to do. */
void hbbtv_view_stop_player(WebKitWebView *view);

/* A content filter that keeps the pages away from the box itself and the
 * local network (loopback, private addresses, file:): the applications come
 * from the internet, the box's own APIs and the home network are none of
 * theirs. Compiled into store_dir; done(filter or NULL, user) in the main
 * loop. */
void hbbtv_filter_new(const char *store_dir, void (*done)(WebKitUserContentFilter *filter, void *user), void *user);

/* What the box's GL needs in the settings of a web view, for any view of a
 * WPE browser on wpebackend-stb (hbbtv_view_new() does it for its own):
 * where Skia has no GPU context (wpe_stb_skia_composition(), Mali), WebKit
 * composes with TextureMapper, or its web process dies at the first frame. */
void hbbtv_settings_for_box(WebKitSettings *settings);

#ifdef __cplusplus
}
#endif

#endif
