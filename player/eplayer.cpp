// libeplayer3 without libstb-hal: the calls as its cPlayback
// (libarmbox/playback_libeplayer3.cpp) makes them.
// License: GPL-2.0-or-later
#include "eplayer.h"

#include <cstdarg>
#include <cstdio>
#include <cstring>

extern "C" {
#include <common.h>
extern OutputHandler_t OutputHandler;
extern PlaybackHandler_t PlaybackHandler;
extern ContainerHandler_t ContainerHandler;
extern ManagerHandler_t ManagerHandler;
extern int32_t ffmpeg_av_dict_set(const char *key, const char *value, int32_t flags);
extern void progressive_playback_set(int32_t val);
}
// the C sources are built with 64 bits: one size, or the fields behind an
// off_t are written to the wrong place
static_assert(sizeof(off_t) == 8, "build with -D_FILE_OFFSET_BITS=64, as libeplayer3");

static bool debugging;
static bool active;

static void log(const char *fmt, va_list ap)
{
	char b[1024];
	vsnprintf(b, sizeof(b), fmt, ap);
	size_t n = strlen(b);
	while (n && (b[n - 1] == '\n' || b[n - 1] == '\r'))
		b[--n] = 0;
	if (n)
		fprintf(stderr, "eplayer3: %s\n", b);
}

/* libstb-hal's log functions, as libeplayer3 calls them */
extern "C" void _hal_info(int, const void *, const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	log(fmt, ap);
	va_end(ap);
}

extern "C" void _hal_debug(int, const void *, const char *fmt, ...)
{
	if (!debugging)
		return;
	va_list ap;
	va_start(ap, fmt);
	log(fmt, ap);
	va_end(ap);
}

static Context_t *context()
{
	static Context_t c = {&PlaybackHandler, &ContainerHandler, &OutputHandler, &ManagerHandler};
	return &c;
}

static void outputs(Context_t *c, int command)
{
	for (const char *o : {"audio", "video", "subtitle"})
		c->output->Command(c, (OutputCmd_t)command, (void *)o);
}

namespace eplayer {

void logging(bool debug)
{
	debugging = debug;
}

std::string start(const std::string &url, const std::string &audio)
{
	stop();
	Context_t *c = context();
	progressive_playback_set(0);
	/* nothing of the last stream carries over */
	c->playback->abortRequested = 0;
	c->playback->decryptionKeys[0] = 0;
	/* some, or libeplayer3 does not ask for the CDM (cdm.cpp) */
	strcpy(c->playback->drmhandlerParameters, "{}");
	ffmpeg_av_dict_set("headers", nullptr, 0);

	outputs(c, OUTPUT_ADD);
	PlayFiles_t files = {};
	files.szFirstFile = (char *)url.c_str();
	files.szSecondFile = audio.empty() ? nullptr : (char *)audio.c_str();
	if (c->playback->Command(c, PLAYBACK_OPEN, &files) != 0) {
		std::string error = c->playback->lastOpenErrorMessage[0] ? c->playback->lastOpenErrorMessage : "the stream does not open";
		outputs(c, OUTPUT_DEL);
		c->playback->Command(c, PLAYBACK_CLOSE, nullptr);
		return error;
	}
	c->output->Command(c, OUTPUT_OPEN, nullptr);
	active = true;
	if (c->playback->Command(c, PLAYBACK_PLAY, nullptr) != 0) {
		stop();
		return "the playback does not start";
	}
	return "";
}

void stop()
{
	if (!active)
		return;
	Context_t *c = context();
	c->playback->Command(c, PLAYBACK_STOP, nullptr);
	c->output->Command(c, OUTPUT_CLOSE, nullptr);
	outputs(c, OUTPUT_DEL);
	c->playback->Command(c, PLAYBACK_CLOSE, nullptr);
	c->playback->abortRequested = 0;
	c->playback->readCount = 0;
	active = false;
}

bool ended()
{
	return active && !context()->playback->isPlaying;
}

bool pause()
{
	return active && context()->playback->Command(context(), PLAYBACK_PAUSE, nullptr) == 0;
}

bool resume()
{
	return active && context()->playback->Command(context(), PLAYBACK_CONTINUE, nullptr) == 0;
}

int64_t position()
{
	int64_t pts = 0; /* 90 kHz */
	if (active)
		context()->playback->Command(context(), PLAYBACK_PTS, &pts);
	return pts > 0 ? pts / 90 : 0;
}

} // namespace eplayer
