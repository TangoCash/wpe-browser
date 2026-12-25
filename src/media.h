/* wpe-browser: the media helper of the web mode (player/), started with the
 * browser and ended with it */
#ifndef WPE_BROWSER_MEDIA_H
#define WPE_BROWSER_MEDIA_H

#include <glib.h>

/* store_dir: where the helper may keep what a page's CDM stores. FALSE: no
 * such program, or it does not come up; the pages do without */
gboolean media_start(const char *program, const char *store_dir, gboolean debug);
unsigned media_port(void);
const char *media_token(void);
void media_stop(void);

#endif
