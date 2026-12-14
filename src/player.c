/* wpe-browser: the receiver's player, for js/hbbtv_nativevideo.js.
 *
 * The page posts {method, path, body} to the message handler "hbbtvPlayer";
 * the request goes to the receiver's API /api/v1/hbbtv<path> on the box
 * itself (neutrino: GET for the state; POST play, pause, resume, stop, seek,
 * window). The answer's body comes back as the result of the message on a
 * 2xx, an error otherwise. The access token (HBBTV_TOKEN, from whoever
 * started the browser) is added here: the page never sees it. Requests run
 * in a thread, the main loop goes on.
 */
#include "browser.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#define API_PORT 80
#define API_PATH "/api/v1/hbbtv"

struct request {
	char *method, *path, *body;
	WebKitScriptMessageReply *reply;
	JSCContext *context;
	/* result */
	int status;
	GString *answer;
};

static gboolean playing; /* a play went through and no stop since */

static void request_free(struct request *r)
{
	g_free(r->method);
	g_free(r->path);
	g_free(r->body);
	if (r->reply)
		webkit_script_message_reply_unref(r->reply);
	if (r->context)
		g_object_unref(r->context);
	if (r->answer)
		g_string_free(r->answer, TRUE);
	g_free(r);
}

/* HTTP/1.0 to the box itself; the status, the body in *answer */
static int api(const char *method, const char *path, const char *body, GString *answer)
{
	int status = 0;
	int fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
	if (fd < 0)
		return 0;
	struct timeval tv = {5, 0};
	setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
	setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
	struct sockaddr_in addr;
	memset(&addr, 0, sizeof(addr));
	addr.sin_family = AF_INET;
	addr.sin_port = htons(API_PORT);
	addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) == 0) {
		GString *req = g_string_new(NULL);
		const char *token = getenv("HBBTV_TOKEN");
		size_t len = body ? strlen(body) : 0;
		g_string_append_printf(req, "%s " API_PATH "%s HTTP/1.0\r\nHost: 127.0.0.1\r\n", method, path);
		if (token && *token)
			g_string_append_printf(req, "Authorization: Bearer %s\r\n", token);
		if (len)
			g_string_append(req, "Content-Type: application/json\r\n");
		g_string_append_printf(req, "Content-Length: %zu\r\n\r\n", len);
		if (len)
			g_string_append_len(req, body, len);
		if (write(fd, req->str, req->len) == (ssize_t)req->len) {
			GString *resp = g_string_new(NULL);
			char buf[1024];
			ssize_t n;
			while ((n = read(fd, buf, sizeof(buf))) > 0)
				g_string_append_len(resp, buf, n);
			const char *split = strstr(resp->str, "\r\n\r\n");
			if (sscanf(resp->str, "HTTP/1.%*d %d", &status) != 1)
				status = 0;
			if (answer && split)
				g_string_assign(answer, split + 4);
			if (status < 200 || status > 299) {
				const char *eol = strstr(resp->str, "\r\n");
				fprintf(stderr, "player: %s %s: %.*s\n", method, path, eol ? (int)(eol - resp->str) : 40, resp->str);
			}
			g_string_free(resp, TRUE);
		}
		g_string_free(req, TRUE);
	}
	close(fd);
	return status;
}

static void request_thread(GTask *task, gpointer source, gpointer data, GCancellable *c)
{
	(void)source; (void)c;
	struct request *r = data;
	r->answer = g_string_new(NULL);
	r->status = api(r->method, r->path, r->body, r->answer);
	g_task_return_boolean(task, TRUE);
}

static void request_done(GObject *source, GAsyncResult *res, gpointer d)
{
	(void)source; (void)d;
	struct request *r = g_task_get_task_data(G_TASK(res));
	gboolean ok = r->status >= 200 && r->status <= 299;
	if (ok && !strcmp(r->method, "POST")) {
		if (!strcmp(r->path, "/play"))
			playing = TRUE;
		else if (!strcmp(r->path, "/stop"))
			playing = FALSE;
	}
	if (ok) {
		g_strstrip(r->answer->str);
		JSCValue *v = jsc_value_new_string(r->context, r->answer->str);
		webkit_script_message_reply_return_value(r->reply, v);
		g_object_unref(v);
	} else {
		char *msg = r->status ? g_strdup_printf("HTTP %d", r->status) : g_strdup("no answer");
		webkit_script_message_reply_return_error_message(r->reply, msg);
		g_free(msg);
	}
}

static char *property(JSCValue *obj, const char *name)
{
	JSCValue *v = jsc_value_object_get_property(obj, name);
	char *s = v && jsc_value_is_string(v) ? jsc_value_to_string(v) : NULL;
	if (v)
		g_object_unref(v);
	return s;
}

/* "" or /word: the routes of the API, nothing else */
static gboolean valid_path(const char *p)
{
	if (!*p)
		return TRUE;
	if (*p != '/' || strlen(p) > 32)
		return FALSE;
	for (p++; *p; p++)
		if (!g_ascii_islower(*p))
			return FALSE;
	return TRUE;
}

static gboolean on_message(WebKitUserContentManager *m, JSCValue *value, WebKitScriptMessageReply *reply, gpointer d)
{
	(void)m; (void)d;
	if (!jsc_value_is_object(value)) {
		webkit_script_message_reply_return_error_message(reply, "bad request");
		return TRUE;
	}
	struct request *r = g_new0(struct request, 1);
	r->method = property(value, "method");
	r->path = property(value, "path");
	r->body = property(value, "body");
	if (!r->method || !r->path || (strcmp(r->method, "GET") && strcmp(r->method, "POST")) || !valid_path(r->path)) {
		webkit_script_message_reply_return_error_message(reply, "bad request");
		request_free(r);
		return TRUE;
	}
	r->reply = webkit_script_message_reply_ref(reply);
	r->context = g_object_ref(jsc_value_get_context(value));
	GTask *task = g_task_new(NULL, NULL, request_done, NULL);
	g_task_set_task_data(task, r, (GDestroyNotify)request_free);
	g_task_run_in_thread(task, request_thread);
	g_object_unref(task);
	return TRUE;
}

void player_register(WebKitUserContentManager *ucm)
{
	webkit_user_content_manager_register_script_message_handler_with_reply(ucm, "hbbtvPlayer", NULL);
	g_signal_connect(ucm, "script-message-with-reply-received::hbbtvPlayer", G_CALLBACK(on_message), NULL);
}

void player_stop(void)
{
	if (!playing)
		return;
	playing = FALSE;
	/* also brings live TV back */
	api("POST", "/stop", NULL, NULL);
}
