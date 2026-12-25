# wpe-media: the player for wpe-browser's web mode (main.cpp). GPL-2.0-or-later,
# see LICENSE; a program of its own next to the MIT licensed browser.
#
#   make LIBEPLAYER3=/path/to/libstb-hal/libeplayer3 [B=builddir]
#   make install DESTDIR=... [PREFIX=/usr]
#
# Cross builds: CC, CXX, CFLAGS, LDFLAGS from the environment. Needs FFmpeg
# (with this libeplayer3's requirements), libcurl, zlib, OpenSSL.
# libeplayer3: github.com/TangoCash/tc-libstb-hal, with container_drm_cdm.cpp.
CC ?= cc
CXX ?= c++
CFLAGS ?= -O2
CXXFLAGS ?= $(CFLAGS)
PREFIX ?= /usr
B ?= build

ifeq ($(wildcard $(LIBEPLAYER3)/container/container_drm_cdm.cpp),)
ifeq ($(filter clean,$(MAKECMDGOALS)),)
$(error LIBEPLAYER3=$(LIBEPLAYER3) has no libeplayer3 with container/container_drm_cdm.cpp)
endif
endif

# as libeplayer3/Makefile.am lists them; container_drm_cdm.cpp is ours, cdm.cpp
SRCS_EPLAYER3 = \
	container/container.c container/container_ffmpeg.c \
	container/container_drmhandler.c container/container_drm.c container/hls_timeline.c \
	manager/manager.c manager/audio.c manager/video.c manager/chapter.c manager/subtitle.c \
	output/graphic_window.c output/graphic_subtitle.c output/output_subtitle.c output/output.c \
	output/writer/common/pes.c output/writer/common/misc.c output/writer/common/writer.c \
	output/linuxdvb_buffering.c playback/playback.c \
	external/ffmpeg/src/bitstream.c external/ffmpeg/src/latmenc.c \
	external/ffmpeg/src/mpeg4audio.c external/ffmpeg/src/xiph.c external/plugins/src/png.c \
	output/linuxdvb_mipsel.c output/writer/mipsel/writer.c \
	output/writer/mipsel/aac.c output/writer/mipsel/ac3.c output/writer/mipsel/bcma.c \
	output/writer/mipsel/mp3.c output/writer/mipsel/pcm.c output/writer/mipsel/lpcm.c \
	output/writer/mipsel/dts.c output/writer/mipsel/amr.c output/writer/mipsel/h265.c \
	output/writer/mipsel/h264.c output/writer/mipsel/mjpeg.c output/writer/mipsel/mpeg2.c \
	output/writer/mipsel/mpeg4.c output/writer/mipsel/divx3.c output/writer/mipsel/vp.c \
	output/writer/mipsel/wmv.c output/writer/mipsel/vc1.c
OBJS = $(addprefix $(B)/eplayer3/,$(SRCS_EPLAYER3:.c=.o)) $(B)/main.o $(B)/cdm.o $(B)/eplayer.o

# one size of off_t in libeplayer3's structs, here and there
FLAGS = -D_LARGEFILE_SOURCE -D_FILE_OFFSET_BITS=64 -D_LARGEFILE64_SOURCE \
	-Icompat -I$(LIBEPLAYER3)/include -I$(LIBEPLAYER3)/container -I$(LIBEPLAYER3)/external
LIBS = -lavformat -lavcodec -lavutil -lswresample -lswscale -lcurl -lz -lcrypto -ldl -lpthread

all: $(B)/wpe-media

$(B)/eplayer3/%.o: $(LIBEPLAYER3)/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(FLAGS) -MMD -MP -c -o $@ $<

$(B)/%.o: %.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -std=c++17 -Wall -Wextra -Wno-unused-parameter -Wno-psabi $(FLAGS) -MMD -MP -c -o $@ $<

$(B)/wpe-media: $(OBJS)
	$(CXX) $(LDFLAGS) -o $@ $(OBJS) $(LIBS)

install: all
	install -D -m 755 $(B)/wpe-media $(DESTDIR)$(PREFIX)/bin/wpe-media

clean:
	rm -rf $(B)

-include $(OBJS:.o=.d)

.PHONY: all install clean
