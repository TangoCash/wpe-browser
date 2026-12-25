/* wpe-browser: the remote control.
 *
 * Every input device with keys is read and grabbed while the browser runs:
 * otherwise the receiver's own software would queue the keys pressed here
 * and act on them once the browser has quit. The keys go to the page
 * (hbbtv_view_key, hbbtv.c; with --web web_key, web.c). MENU and POWER quit. Volume and mute are the
 * receiver's: they are handed to neutrino over its event socket.
 */
#include "browser.h"
#include "web.h"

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

static void key_event(unsigned short code, int value)
{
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
		if (value != 0)
			hand_to_neutrino(code);
		return;
	}
	if (web_mode)
		web_key(code, value);
	else if (!browser_keep_key(code, value) && view)
		hbbtv_view_key(view, code, value);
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
