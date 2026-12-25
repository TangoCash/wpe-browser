/* wpe-media: the player behind the Media Source Extensions of wpe-browser's
 * web mode (../js/web_mse.js), a program of its own.
 *
 * The page appends its segments; they are kept here and played on the box's
 * decoders by libeplayer3, which reads them back over HTTP from this program
 * - as they came, encrypted ones still encrypted. Google's CDM, where the box
 * has it, answers the page's Encrypted Media Extensions; it decrypts within
 * the player (cdm.h). Nothing decrypted leaves the program.
 *
 *   WPE_MEDIA_TOKEN=... [WPE_MEDIA_STORE=folder] wpe-media [--debug]
 *
 * prints "port N", the loopback port it listens on, and runs until its
 * standard input ends. Requests need "Authorization: Bearer TOKEN"; bodies
 * are plain text, answers JSON:
 *
 *   POST /append  "ID OFFSET BASE64"   ranges, full; init, video, w, h, pssh
 *   POST /remove  "ID START END"       ranges, full
 *   POST /abort, /drop  "ID"           a SourceBuffer's parser, all of it
 *   POST /eos     "1" | "0"            endOfStream(), and more after all
 *   POST /play    "MILLISECONDS"       from there
 *   POST /pause, /resume
 *   POST /stop                         /reset: and forgets the media; both
 *                                      answer once the decoders are free
 *   GET  /state                        state, position (ms), error, full
 *   POST /window  {x, y, width, height, page_width, page_height}
 *   POST /cdm...                       cdm.h
 *
 * License: GPL-2.0-or-later
 */
#include "cdm.h"
#include "eplayer.h"
#include "store.h"

#include <arpa/inet.h>
#include <chrono>
#include <csignal>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <netinet/in.h>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>

static Store store;
static std::string token;
static unsigned port;

static void say(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void say(const char *fmt, ...)
{
	char b[512];
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(b, sizeof(b), fmt, ap);
	va_end(ap);
	fprintf(stderr, "wpe-media: %s\n", b);
}

/* ---- the player: one thread owns it --------------------------------------------- */

enum class Do { Nothing, Play, Stop, Pause, Resume };

static std::mutex playerLock; // of what follows; never taken with store.m held
static std::condition_variable playerCond;
static std::vector<std::pair<Do, double>> orders;
static std::string state = "idle", error;
static double position;   // seconds
static bool busy;         // libeplayer3 has the decoders, or is about to

static void set(const char *s)
{
	std::lock_guard<std::mutex> l(playerLock);
	if (state != s)
		say("%s", s);
	state = s;
	busy = state == "starting" || state == "playing" || state == "paused";
	playerCond.notify_all();
}

static void stopPlayer()
{
	{
		/* its streams end */
		std::lock_guard<std::mutex> l(store.m);
		store.feed++;
		store.changed.notify_all();
	}
	cdmhost::abort(true);
	eplayer::stop();
}

/* from `at`; `base`: where the streams begin, the segment before it */
static bool startPlayer(double at, double &base)
{
	stopPlayer();
	std::string video, audio;
	base = 1e18;
	{
		std::lock_guard<std::mutex> l(store.m);
		store.switchAt = -1;
		for (auto &t : store.tracks) {
			const Segment *s = store.at(t.second, at);
			if (!s)
				continue;
			base = std::min(base, s->start);
			(t.second.video ? video : audio) = "http://127.0.0.1:" + std::to_string(port) + "/stream/" + token + "/" +
							   std::to_string(t.first) + "/" + std::to_string(store.feed) + "/" + std::to_string(at);
		}
	}
	std::string e = "nothing is buffered there";
	if (base < 1e17) {
		cdmhost::base(base);
		cdmhost::abort(false);
		e = video.empty() ? eplayer::start(audio, "") : eplayer::start(video, audio);
	}
	say("play at %.3f, streams from %.3f%s%s", at, base < 1e17 ? base : 0, e.empty() ? "" : ": ", e.c_str());
	std::lock_guard<std::mutex> l(playerLock);
	error = e;
	return e.empty();
}

static void playerThread()
{
	double base = 0, from = 0;
	bool on = false;
	for (;;) {
		std::pair<Do, double> order{Do::Nothing, 0};
		{
			std::unique_lock<std::mutex> l(playerLock);
			playerCond.wait_for(l, std::chrono::milliseconds(on ? 100 : 1000), [] { return !orders.empty(); });
			if (!orders.empty()) {
				order = orders.front();
				orders.erase(orders.begin());
			}
			if (order.first == Do::Play)
				position = from = order.second;
		}
		switch (order.first) {
		case Do::Play:
			set("starting");
			on = startPlayer(from, base);
			set(on ? "playing" : "error");
			break;
		case Do::Stop:
			if (on)
				stopPlayer();
			on = false;
			set("idle");
			break;
		case Do::Pause:
			if (on && eplayer::pause())
				set("paused");
			break;
		case Do::Resume:
			if (on && eplayer::resume())
				set("playing");
			break;
		case Do::Nothing:
			break;
		}
		if (!on)
			continue;

		int64_t ms = eplayer::position();
		double now = base + ms / 1000.0, end, next;
		bool complete;
		{
			std::lock_guard<std::mutex> l(store.m);
			end = store.end();
			next = store.switchAt;
			complete = store.complete;
			// right after the start there is no clock yet, the driver's value is junk
			if (ms > 0 && now < end + 1)
				store.position = now;
			else
				now = from;
		}
		{
			std::lock_guard<std::mutex> l(playerLock);
			position = std::max(from, now);
		}
		bool ended = eplayer::ended();
		if (next >= 0 && (ended || now >= next - 0.15)) {
			/* another quality: libeplayer3 opens its input anew */
			from = next;
			on = startPlayer(from, base);
			if (!on)
				set("error");
		} else if (ended) {
			stopPlayer();
			on = false;
			set(complete ? "ended" : "starved");
		}
	}
}

/* `wait`: until the decoders are free */
static void order(Do what, double at = 0, bool wait = false)
{
	std::unique_lock<std::mutex> l(playerLock);
	if (what == Do::Play || what == Do::Stop) {
		/* what came before is void, and a start that waits for a key ends */
		orders.clear();
		if (busy)
			cdmhost::abort(true);
	}
	orders.push_back({what, at});
	playerCond.notify_all();
	if (wait)
		playerCond.wait_for(l, std::chrono::seconds(4), [] { return orders.empty() && !busy; });
}

/* ---- the requests ------------------------------------------------------------------ */

static bool sendAll(int fd, const std::string &data)
{
	for (size_t p = 0; p < data.size();) {
		ssize_t n = send(fd, data.data() + p, data.size() - p, MSG_NOSIGNAL);
		if (n <= 0)
			return false;
		p += (size_t)n;
	}
	return true;
}

/* what libeplayer3 reads: the init segment and one media segment after the
 * other from `at` on, waiting for those still to come */
static void stream(int fd, int id, int feed, double at)
{
	if (!sendAll(fd, "HTTP/1.0 200 OK\r\nContent-Type: video/mp4\r\nConnection: close\r\n\r\n"))
		return;
	Segment last{};
	for (;;) {
		Segment next;
		{
			std::unique_lock<std::mutex> l(store.m);
			for (;;) {
				auto t = store.tracks.find(id);
				if (feed != store.feed || t == store.tracks.end())
					return;
				const Segment *s = last.init ? store.after(t->second, last.start, last.end) : store.at(t->second, at);
				if (s) {
					next = *s;
					break;
				}
				if (store.complete)
					return;
				store.changed.wait_for(l, std::chrono::milliseconds(500));
			}
			if (store.switchAt >= 0 && next.start >= store.switchAt - 0.05)
				return;
			if (last.init && next.init != last.init && *next.init != *last.init) {
				/* the playback goes on there with new streams */
				if (store.switchAt < 0 || next.start < store.switchAt)
					store.switchAt = next.start;
				return;
			}
		}
		if (!last.init && !sendAll(fd, *next.init))
			return;
		if (!sendAll(fd, *next.data))
			return;
		last = next;
	}
}

static double number(const std::string &json, const char *key)
{
	size_t p = json.find("\"" + std::string(key) + "\":");
	return p == std::string::npos ? 0 : atof(json.c_str() + p + strlen(key) + 3);
}

/* the driver counts in a PAL picture, in hexadecimal */
static void window(const std::string &b)
{
	double w = number(b, "page_width"), h = number(b, "page_height");
	bool whole = w <= 0 || h <= 0;
	const int value[] = {
		whole ? 0 : (int)(number(b, "x") * 720 / w),
		whole ? 0 : (int)(number(b, "y") * 576 / h),
		whole ? 720 : (int)(number(b, "width") * 720 / w),
		whole ? 576 : (int)(number(b, "height") * 576 / h),
		1,
	};
	const char *name[] = {"left", "top", "width", "height", "apply"};
	for (int i = 0; i < 5; i++) {
		FILE *f = fopen((std::string("/proc/stb/vmpeg/0/dst_") + name[i]).c_str(), "w");
		if (f) {
			fprintf(f, "%x", std::max(0, value[i]));
			fclose(f);
		}
	}
}

static std::string describe(const Track &t)
{
	std::string r = "\"ranges\":[";
	char b[64];
	const char *comma = "";
	for (auto &p : store.ranges(t)) {
		snprintf(b, sizeof(b), "%s[%.4f,%.4f]", comma, p.first, p.second);
		r += b;
		comma = ",";
	}
	return r + "],\"full\":" + (store.full() ? "true" : "false");
}

/* the first word of a body; the rest stays */
static std::string word(std::string &body)
{
	size_t p = body.find(' ');
	std::string w = body.substr(0, p);
	body.erase(0, p == std::string::npos ? p : p + 1);
	return w;
}

/* "": no such request */
static std::string handle(const std::string &path, std::string body)
{
	if (path == "/append") {
		int id = atoi(word(body).c_str());
		double offset = atof(word(body).c_str());
		std::string data = cdmhost::unbase64(body);
		std::lock_guard<std::mutex> l(store.m);
		Track &t = store.tracks[id];
		Blob was = t.init;
		store.append(t, data, offset);
		std::string r = "{" + describe(t);
		if (t.init && t.init != was)
			r += ",\"init\":true,\"video\":" + std::string(t.video ? "true" : "false") + ",\"w\":" + std::to_string(t.width) +
			     ",\"h\":" + std::to_string(t.height) + ",\"pssh\":\"" + cdmhost::base64(t.pssh) + "\"";
		return r + "}";
	}
	if (path == "/remove") {
		int id = atoi(word(body).c_str());
		double from = atof(word(body).c_str()), to = atof(body.c_str());
		std::lock_guard<std::mutex> l(store.m);
		Track &t = store.tracks[id];
		store.remove(t, from - 0.02, to);
		return "{" + describe(t) + "}";
	}
	if (path == "/abort") {
		std::lock_guard<std::mutex> l(store.m);
		Track &t = store.tracks[atoi(body.c_str())];
		t.pending.clear();
		t.moof.clear();
		return "{}";
	}
	if (path == "/drop") {
		std::lock_guard<std::mutex> l(store.m);
		store.drop(atoi(body.c_str()));
		return "{}";
	}
	if (path == "/eos") {
		std::lock_guard<std::mutex> l(store.m);
		store.complete = body == "1";
		store.changed.notify_all();
		return "{}";
	}
	if (path == "/play")
		return order(Do::Play, atof(body.c_str()) / 1000), "{}";
	if (path == "/pause")
		return order(Do::Pause), "{}";
	if (path == "/resume")
		return order(Do::Resume), "{}";
	if (path == "/stop" || path == "/reset") {
		order(Do::Stop, 0, true);
		if (path == "/reset") {
			window("");
			std::lock_guard<std::mutex> l(store.m);
			store.reset();
		}
		return "{}";
	}
	if (path == "/window")
		return window(body), "{}";
	if (path == "/state") {
		bool full;
		{
			std::lock_guard<std::mutex> l(store.m);
			full = store.full();
		}
		std::lock_guard<std::mutex> l(playerLock);
		std::string why = state == "error" ? error : "";
		for (char &c : why)
			if (c == '"' || c == '\\' || (unsigned char)c < ' ')
				c = ' ';
		return "{\"state\":\"" + state + "\",\"position\":" + std::to_string((long)(position * 1000)) + ",\"error\":\"" + why +
		       "\",\"full\":" + (full ? "true" : "false") + "}";
	}
	if (path == "/cdmpresent")
		return cdmhost::present() ? "{\"ok\":1}" : "{\"err\":\"no CDM\"}";
	if (path == "/cdmopen")
		return cdmhost::open(body == "1");
	if (path == "/cdmuse")
		return cdmhost::use(body);
	if (path == "/cdmpoll")
		return cdmhost::poll(body, 3000);
	if (path == "/cdmclose")
		return cdmhost::close(body);
	if (path == "/cdmcert") {
		std::string cdm = word(body);
		return cdmhost::certificate(cdm, cdmhost::unbase64(body));
	}
	if (path == "/cdmupdate") {
		std::string session = word(body);
		return cdmhost::update(session, cdmhost::unbase64(body));
	}
	if (path == "/cdmcreate") {
		std::string cdm = word(body), type = word(body);
		return cdmhost::create(cdm, type, cdmhost::unbase64(body));
	}
	return "";
}

static void serve(int fd)
{
	std::string in;
	char buf[65536];
	size_t head = std::string::npos, length = 0;
	while (head == std::string::npos || in.size() < head + 4 + length) {
		ssize_t n = recv(fd, buf, sizeof(buf), 0);
		if (n <= 0 || in.size() > 64u << 20 || (head == std::string::npos && in.size() > 16384))
			return;
		in.append(buf, (size_t)n);
		if (head == std::string::npos && (head = in.find("\r\n\r\n")) != std::string::npos) {
			size_t p = in.find("\r\nContent-Length: ");
			length = p < head ? strtoul(in.c_str() + p + 18, nullptr, 10) : 0;
		}
	}
	char path[256] = "";
	int id, feed;
	double at;
	sscanf(in.c_str(), "%*7s %255s", path);
	std::string own = "/stream/" + token + "/";
	if (!strncmp(path, own.c_str(), own.size())) {
		if (sscanf(path + own.size(), "%d/%d/%lf", &id, &feed, &at) == 3)
			stream(fd, id, feed, at);
		return;
	}
	size_t p = in.find("\r\nAuthorization: Bearer " + token + "\r\n");
	if (p == std::string::npos || p > head) {
		sendAll(fd, "HTTP/1.0 403 Forbidden\r\nContent-Length: 0\r\n\r\n");
		return;
	}
	std::string answer = handle(path, in.substr(head + 4, length));
	sendAll(fd, std::string(answer.empty() ? "HTTP/1.0 404 Not Found" : "HTTP/1.0 200 OK") +
			    "\r\nContent-Type: application/json\r\nContent-Length: " + std::to_string(answer.size()) + "\r\n\r\n" + answer);
}

/* the browser is gone, or wants us to go: the decoders are given back */
static void leave()
{
	order(Do::Stop, 0, true);
	window("");
	say("quit");
	_exit(0);
}

int main(int argc, char **argv)
{
	signal(SIGPIPE, SIG_IGN);
	const char *t = getenv("WPE_MEDIA_TOKEN"), *folder = getenv("WPE_MEDIA_STORE");
	if (!t || strlen(t) < 16 || strlen(t) > 64 || t[strspn(t, "0123456789abcdef")]) {
		fprintf(stderr, "wpe-media is started by wpe-browser --web\n");
		return 1;
	}
	token = t;
	unsetenv("WPE_MEDIA_TOKEN");
	eplayer::logging(argc > 1 && !strcmp(argv[1], "--debug"));
	if (folder && *folder)
		cdmhost::store(std::string(folder) + "/cdm");

	int s = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
	sockaddr_in a{};
	socklen_t size = sizeof(a);
	a.sin_family = AF_INET;
	a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	if (s < 0 || bind(s, (sockaddr *)&a, sizeof(a)) < 0 || listen(s, 16) < 0 || getsockname(s, (sockaddr *)&a, &size) < 0) {
		perror("wpe-media");
		return 1;
	}
	port = ntohs(a.sin_port);
	/* the libraries may write to standard output too: that is closed */
	printf("port %u\n", port);
	fflush(stdout);
	dup2(STDERR_FILENO, STDOUT_FILENO);

	std::thread(playerThread).detach();
	std::thread([] {
		char c[64];
		while (read(STDIN_FILENO, c, sizeof(c)) > 0)
			;
		leave();
	}).detach();
	for (;;) {
		int fd = accept4(s, nullptr, nullptr, SOCK_CLOEXEC);
		if (fd < 0) {
			usleep(100 * 1000);
			continue;
		}
		std::thread([fd] {
			serve(fd);
			shutdown(fd, SHUT_WR);
			close(fd);
		}).detach();
	}
}
