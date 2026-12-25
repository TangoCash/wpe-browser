/* wpe-browser: the web mode (--web), for pages made for the desk */
#ifndef WPE_BROWSER_WEB_H
#define WPE_BROWSER_WEB_H

#include <wpe/webkit.h>

/* the remote control and USB keyboards on the pages of view, which draws on
 * backend, width x height; the scripts in data_dir. lang: ISO 639-2, the
 * language of the few texts (DEU, else English) */
void web_start(WebKitWebView *view, struct wpe_view_backend *backend, unsigned width, unsigned height, const char *data_dir,
	       const char *lang);
/* a key of linux/input.h (value 1 pressed, 2 repeated, 0 released) */
void web_key(unsigned short code, int value);
/* asks for an address */
void web_address(void);
void web_stop(void);

#endif
