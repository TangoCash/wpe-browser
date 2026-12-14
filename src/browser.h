/* wpe-browser: what the parts share */
#ifndef WPE_BROWSER_H
#define WPE_BROWSER_H

#include <wpe/webkit.h>

extern WebKitWebView *view;

/* main.c */
void browser_quit(void);

/* input.c: the input devices, grabbed while the browser runs */
void input_start(void);
void input_stop(void);

/* player.c: the receiver's player for the page (message handler
 * "hbbtvPlayer"), see js/hbbtv_nativevideo.js */
void player_register(WebKitUserContentManager *ucm);
/* stops what a page left playing (a new page, the end) */
void player_stop(void);

#endif
