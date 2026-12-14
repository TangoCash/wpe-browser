/* wpe-browser: the remote control.
 *
 * Every input device with keys is read and grabbed while the browser runs:
 * otherwise the receiver's own software would queue the keys pressed here
 * and act on them once the browser has quit. The keys go to the page as
 * keydown (pressed, repeated) and keyup (released) events with the HbbTV
 * key codes (VK_*, as the polyfill defines them); OK also clicks the
 * focused element. BACK goes to the application
 * first, then to the history; with neither, a hint shows how to quit.
 * MENU and POWER quit. Volume and mute are the receiver's: they are handed
 * to neutrino over its event socket.
 */
#include "browser.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <glib-unix.h>
#include <linux/input.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#define NEUTRINO_SOCKET "/tmp/neutrino.sock"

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

static gboolean pause_next = TRUE; /* the one play/pause key of some remotes */
static gboolean hint_shown;

/* neutrino takes keys from input event providers on its event socket
 * (src/tools/rcsim.c): they go into its key queue as if they came from the
 * remote; its key codes are those of linux/input.h */
static void hand_to_neutrino(int key)
{
	struct {
		unsigned int event_id;     /* the data of the key, none */
		unsigned int initiator_id; /* INITID_GENERIC_INPUT_EVENT_PROVIDER */
		unsigned int data_size;
	} head = {0, 6, sizeof(int)};
	struct sockaddr_un addr;
	memset(&addr, 0, sizeof(addr));
	addr.sun_family = AF_UNIX;
	g_strlcpy(addr.sun_path, NEUTRINO_SOCKET, sizeof(addr.sun_path));
	int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
	if (fd < 0)
		return;
	if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0 || write(fd, &head, sizeof(head)) != (ssize_t)sizeof(head) ||
	    write(fd, &key, sizeof(key)) != (ssize_t)sizeof(key))
		fprintf(stderr, "input: cannot hand key %d to neutrino: %s\n", key, strerror(errno));
	close(fd);
}

static void show_hint(gboolean show)
{
	hint_shown = show;
	char *js = g_strdup_printf(
		"(function(show){var id='__wpe_browser_quit_hint',d=document.getElementById(id);"
		"if(!show){if(d)d.remove();return;}"
		"if(!d){d=document.createElement('div');d.id=id;d.textContent='Press MENU to quit';"
		"d.style.cssText='position:fixed;left:50%%;top:50%%;width:480px;height:120px;margin:-60px 0 0 -240px;"
		"background:#000;color:#fff;font:32px sans-serif;line-height:120px;text-align:center;z-index:2147483647';"
		"(document.body||document.documentElement).appendChild(d);}})(%s)",
		show ? "true" : "false");
	webkit_web_view_evaluate_javascript(view, js, -1, NULL, NULL, NULL, NULL, NULL);
	g_free(js);
}

/* back: the application's own (it cancels the key), else the history; only
 * with neither left the hint how to quit */
static void back_done(GObject *o, GAsyncResult *res, gpointer d)
{
	(void)d;
	JSCValue *v = webkit_web_view_evaluate_javascript_finish(WEBKIT_WEB_VIEW(o), res, NULL);
	gboolean handled = v && jsc_value_to_boolean(v);
	if (v)
		g_object_unref(v);
	if (handled)
		return;
	if (webkit_web_view_can_go_back(view)) {
		webkit_web_view_go_back(view);
		return;
	}
	show_hint(!hint_shown);
}

/* keydown (pressed, held), keyup (released): some applications act on the
 * release (to tell long presses) */
static void send_key(const struct key *k, gboolean up)
{
	int value = k->value;
	if (!up && hint_shown && value != 461)
		show_hint(FALSE);
	char *js = g_strdup_printf(
		"(function(){var k=(typeof window['%s']==='number')?window['%s']:%d;"
		"var t=document.activeElement||document.body||document.documentElement;"
		"var e=new KeyboardEvent('%s',{bubbles:true,cancelable:true,keyCode:k,which:k});"
		"try{Object.defineProperty(e,'keyCode',{value:k});Object.defineProperty(e,'which',{value:k});}catch(x){}"
		"var handled=!t.dispatchEvent(e);"
		"if(k===13&&%d)t.dispatchEvent(new MouseEvent('click',{bubbles:true,cancelable:true}));"
		"return handled;})()",
		k->vk, k->vk, value, up ? "keyup" : "keydown", !up);
	webkit_web_view_evaluate_javascript(view, js, -1, NULL, NULL, NULL, value == 461 && !up ? back_done : NULL, NULL);
	g_free(js);
}

static void key_event(unsigned short code, int value)
{
	gboolean up = value == 0;
	switch (code) {
	case KEY_MENU:
	case KEY_POWER:
		if (value == 1)
			browser_quit();
		return;
	case KEY_MUTE:
		if (value == 1)
			hand_to_neutrino(code);
		return;
	case KEY_VOLUMEUP:
	case KEY_VOLUMEDOWN: /* held keys repeat */
		if (!up)
			hand_to_neutrino(code);
		return;
	case KEY_PLAYPAUSE: {
		/* applications know VK_PLAY and VK_PAUSE (both in the HbbTV key set) */
		static const struct key pause = {KEY_PAUSE, "VK_PAUSE", 19}, play = {KEY_PLAY, "VK_PLAY", 415};
		static const struct key *down;
		if (up) {
			if (down)
				send_key(down, TRUE);
			down = NULL;
			return;
		}
		if (value == 1) {
			down = pause_next ? &pause : &play;
			pause_next = !pause_next;
		}
		if (down)
			send_key(down, FALSE);
		return;
	}
	case KEY_PAUSE:
		pause_next = FALSE;
		break;
	case KEY_PLAY:
		pause_next = TRUE;
		break;
	}
	for (size_t i = 0; i < G_N_ELEMENTS(keys); i++)
		if (keys[i].code == code) {
			send_key(&keys[i], up);
			return;
		}
}

/* ---- the devices --------------------------------------------------- */

struct device {
	int fd;
	guint watch;
	char path[300];
	char name[128];
};
static GHashTable *devices; /* path -> struct device */
static guint scan_id;

static void device_free(gpointer p)
{
	struct device *dv = p;
	if (dv->watch)
		g_source_remove(dv->watch);
	ioctl(dv->fd, EVIOCGRAB, 0);
	close(dv->fd);
	g_free(dv);
}

static gboolean on_input(gint fd, GIOCondition cond, gpointer data)
{
	(void)cond;
	struct device *dv = data;
	struct input_event ev[32];
	for (;;) {
		ssize_t n = read(fd, ev, sizeof(ev));
		if (n < 0) {
			if (errno == EINTR)
				continue;
			if (errno != EAGAIN) {
				fprintf(stderr, "input: %s \"%s\" gone\n", dv->path, dv->name);
				dv->watch = 0;
				g_hash_table_remove(devices, dv->path);
				return G_SOURCE_REMOVE;
			}
			return G_SOURCE_CONTINUE;
		}
		for (size_t i = 0; i < (size_t)n / sizeof(ev[0]); i++)
			if (ev[i].type == EV_KEY)
				key_event(ev[i].code, ev[i].value);
		if ((size_t)n < sizeof(ev))
			return G_SOURCE_CONTINUE;
	}
}

static void open_device(const char *path)
{
	int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
	if (fd < 0)
		return;
	unsigned long evb = 0;
	if (ioctl(fd, EVIOCGBIT(0, sizeof(evb)), &evb) < 0 || !(evb & (1UL << EV_KEY))) {
		close(fd);
		return;
	}
	struct device *dv = g_new0(struct device, 1);
	dv->fd = fd;
	g_strlcpy(dv->path, path, sizeof(dv->path));
	ioctl(fd, EVIOCGNAME(sizeof(dv->name) - 1), dv->name);
	if (ioctl(fd, EVIOCGRAB, 1) < 0)
		fprintf(stderr, "input: %s: cannot grab: %s\n", path, strerror(errno));
	dv->watch = g_unix_fd_add(fd, G_IO_IN | G_IO_ERR | G_IO_HUP, on_input, dv);
	g_hash_table_insert(devices, dv->path, dv);
	fprintf(stderr, "input: %s \"%s\"\n", path, dv->name);
}

static gboolean scan(gpointer d)
{
	(void)d;
	DIR *dir = opendir("/dev/input");
	if (!dir)
		return G_SOURCE_CONTINUE;
	struct dirent *e;
	while ((e = readdir(dir))) {
		if (strncmp(e->d_name, "event", 5))
			continue;
		char path[sizeof(((struct device *)0)->path)];
		if (snprintf(path, sizeof(path), "/dev/input/%s", e->d_name) >= (int)sizeof(path))
			continue;
		if (!g_hash_table_contains(devices, path))
			open_device(path);
	}
	closedir(dir);
	return G_SOURCE_CONTINUE;
}

void input_start(void)
{
	devices = g_hash_table_new_full(g_str_hash, g_str_equal, NULL, device_free);
	scan(NULL);
	scan_id = g_timeout_add_seconds(2, scan, NULL); /* hot-plugged devices */
}

void input_stop(void)
{
	if (scan_id)
		g_source_remove(scan_id);
	scan_id = 0;
	if (devices)
		g_hash_table_destroy(devices);
	devices = NULL;
}
