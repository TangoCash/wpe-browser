// libeplayer3, as wpe-media drives it: FFmpeg demuxes, libeplayer3's writers
// feed the box's decoders (/dev/dvb/adapter0/video0, audio0). It has one
// global context, so there is one player.
// License: GPL-2.0-or-later
#pragma once
#include <cstdint>
#include <string>

namespace eplayer {
/** libeplayer3's log on stderr; `debug`: all of it */
void logging(bool debug);
/** opens and starts the video, and the audio when it comes on its own
 *  (else empty); "" or why it does not play */
std::string start(const std::string &url, const std::string &audio);
void stop();
/** ended by itself: the end of the input, or it broke */
bool ended();
bool pause();
bool resume();
/** milliseconds since the start of the input */
int64_t position();
} // namespace eplayer
