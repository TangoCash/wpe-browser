/* wpe-browser: what the parts share */
#ifndef WPE_BROWSER_H
#define WPE_BROWSER_H

#include "hbbtv.h"

extern WebKitWebView *view;
/* --web: the keys go to web.c instead of the HbbTV view */
extern gboolean web_mode;

/* main.c */
void browser_quit(void);
/* a key of the remote (value 1 down, 2 repeated, 0 up): TRUE when it is not
 * for the page, as the RED of --red is still to come */
gboolean browser_keep_key(int code, int value);

/* input.c: the input devices, grabbed while the browser runs; the keys go
 * to the page (hbbtv_view_key; web_key with --web), MENU and POWER quit, volume and mute go to
 * neutrino */
void input_start(void);
void input_stop(void);

#endif
