/* wpe-browser: the media helper of the web mode.
 *
 * WebKit has no media backend here, so no Media Source Extensions either.
 * The helper (player/, a program of its own: it links libeplayer3 and FFmpeg
 * and is optional) takes the segments a page appends and plays them on the
 * receiver's decoders. It listens on a loopback port the kernel chooses and
 * says which on its standard output; requests need a token made up here, so
 * that no other page or program on the box can drive it. It ends when its
 * standard input does: with the browser, whatever becomes of that.
 */
#include "media.h"

#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/poll.h>
#include <sys/wait.h>
#include <unistd.h>

static GPid pid;
static int life = -1; /* the helper's standard input */
static unsigned port;
static char *token;

unsigned media_port(void)
{
	return port;
}

const char *media_token(void)
{
	return token;
}

static char *make_token(void)
{
	guint8 bytes[16];
	char *text = NULL;
	FILE *f = fopen("/dev/urandom", "rb");
	if (f && fread(bytes, 1, sizeof(bytes), f) == sizeof(bytes)) {
		GString *s = g_string_new(NULL);
		for (size_t i = 0; i < sizeof(bytes); i++)
			g_string_append_printf(s, "%02x", bytes[i]);
		text = g_string_free(s, FALSE);
	}
	if (f)
		fclose(f);
	return text;
}

/* "port N\n", the helper's first line */
static unsigned read_port(int fd)
{
	char line[32];
	size_t n = 0;
	struct pollfd p = {fd, POLLIN, 0};
	while (n < sizeof(line) - 1 && poll(&p, 1, 3000) > 0) {
		ssize_t r = read(fd, line + n, 1);
		if (r <= 0 || line[n] == '\n')
			break;
		n++;
	}
	line[n] = 0;
	unsigned value = 0;
	return sscanf(line, "port %u", &value) == 1 && value < 65536 ? value : 0;
}

gboolean media_start(const char *program, const char *store_dir, gboolean debug)
{
	if (!program || !*program || access(program, X_OK) != 0)
		return FALSE;
	token = make_token();
	if (!token)
		return FALSE;
	char *argv[] = {(char *)program, debug ? "--debug" : NULL, NULL};
	/* in the environment, not among the arguments anybody can read */
	char **env = g_environ_setenv(g_get_environ(), "WPE_MEDIA_TOKEN", token, TRUE);
	env = g_environ_setenv(env, "WPE_MEDIA_STORE", store_dir, TRUE);
	int out = -1;
	GError *err = NULL;
	/* the pipes are not for the processes WebKit starts: they would keep it alive */
	if (g_spawn_async_with_pipes(NULL, argv, env, G_SPAWN_DO_NOT_REAP_CHILD | G_SPAWN_CLOEXEC_PIPES, NULL, NULL, &pid, &life, &out, NULL, &err)) {
		port = read_port(out);
		close(out);
	} else {
		fprintf(stderr, "%s: %s\n", program, err->message);
		g_error_free(err);
	}
	g_strfreev(env);
	if (!port) {
		media_stop();
		return FALSE;
	}
	fprintf(stderr, "media helper %s, port %u\n", program, port);
	return TRUE;
}

/* the helper gives the decoders back before it goes */
void media_stop(void)
{
	if (life >= 0)
		close(life);
	life = -1;
	if (pid > 0) {
		int tries = 0;
		while (waitpid(pid, NULL, WNOHANG) == 0) {
			if (++tries == 80)
				kill(pid, SIGKILL);
			g_usleep(100 * 1000);
		}
		g_spawn_close_pid(pid);
	}
	pid = 0;
	port = 0;
	g_free(token);
	token = NULL;
}
