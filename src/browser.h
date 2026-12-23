/* wpe-browser: what the parts share */
#ifndef WPE_BROWSER_H
#define WPE_BROWSER_H

#include "hbbtv.h"

extern WebKitWebView *view;

/* main.c */
void browser_quit(void);
/* the viewer uses the remote: no RED from --red any more */
void browser_key_pressed(void);

/* input.c: the input devices, grabbed while the browser runs; the keys go
 * to the page (hbbtv_view_key), MENU and POWER quit, volume and mute go to
 * neutrino */
void input_start(void);
void input_stop(void);

#endif
