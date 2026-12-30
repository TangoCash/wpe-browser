# wpe-browser: the HbbTV browser, its libwpe backend and libwpe-hbbtv (what
# makes a web view an HbbTV one, for other WPE browsers too: src/hbbtv.h)
#
#   make [PLATFORM=auto|nxpl|v3d|mali] [B=builddir]
#   make install DESTDIR=... [PREFIX=/usr]
#
# The media helper of the web mode is a program of its own: player/Makefile.
#
# Cross builds: CC, CFLAGS, LDFLAGS and a PKG_CONFIG for the target from the
# environment. With BACKEND=installed the browser links the libWPEBackend-stb
# of the sysroot instead (built and installed on its own, backend/).
CC ?= cc
CFLAGS ?= -O2
PKG_CONFIG ?= pkg-config
PLATFORM ?= auto
BACKEND ?= build
PREFIX ?= /usr
DATADIR ?= $(PREFIX)/share/wpe-browser
# neutrino's own plugin directory, whatever PREFIX the browser has
NEUTRINO_PLUGINDIR ?= /usr/share/tuxbox/neutrino/plugins
B ?= build

PKGS = wpe-webkit-2.0 wpe-1.0 glib-2.0 gio-2.0
SRCS = src/main.c src/input.c src/web.c src/media.c
JS = js/hbbtv_xhtml.js js/hbbtv_polyfill.js js/hbbtv_nativevideo.js js/hbbtv_dash.js js/hbbtv_hls.js js/xmlhttprequest_quirks.js js/web_nav.js js/web_mse.js

ifeq ($(BACKEND),build)
BACKEND_LIB = $(B)/libWPEBackend-stb.so
BACKEND_FLAGS = -I$(B)/include -L$(B)
TARGETS = $(BACKEND_LIB) $(B)/include/wpe-stb/wpe-stb.h
else
BACKEND_FLAGS =
endif

all: $(TARGETS) $(B)/libwpe-hbbtv.a $(B)/wpe-browser

$(B):
	mkdir -p $(B)

$(B)/libWPEBackend-stb.so: backend/*.c backend/*.h | $(B)
	$(MAKE) -C backend B=$(abspath $(B)) PLATFORM=$(PLATFORM) CC="$(CC)" CFLAGS="$(CFLAGS)" LDFLAGS="$(LDFLAGS)" PKG_CONFIG="$(PKG_CONFIG)"

$(B)/include/wpe-stb/wpe-stb.h: backend/wpe-stb.h
	install -D -m 644 $< $@

CFLAGS_ALL = $(CFLAGS) -std=gnu11 -Wall -Wextra -Wno-unused-parameter -DDATADIR='"$(DATADIR)"' -DMEDIAHELPER='"$(PREFIX)/bin/wpe-media"' \
	$(BACKEND_FLAGS) $(shell $(PKG_CONFIG) --cflags $(PKGS))

$(B)/hbbtv.o: src/hbbtv.c src/hbbtv.h $(TARGETS) | $(B)
	$(CC) $(CFLAGS_ALL) -fPIC -c -o $@ $<

$(B)/libwpe-hbbtv.a: $(B)/hbbtv.o
	$(AR) rcs $@ $^

$(B)/wpe-browser: $(SRCS) src/browser.h src/hbbtv.h src/web.h src/media.h $(B)/libwpe-hbbtv.a $(TARGETS) | $(B)
	$(CC) $(CFLAGS_ALL) $(LDFLAGS) -o $@ $(SRCS) $(B)/libwpe-hbbtv.a \
		$(shell $(PKG_CONFIG) --libs $(PKGS)) -lWPEBackend-stb

install: all
	install -D -m 755 $(B)/wpe-browser $(DESTDIR)$(PREFIX)/bin/wpe-browser
	install -d $(DESTDIR)$(DATADIR)
	install -m 644 $(JS) $(DESTDIR)$(DATADIR)/
	install -D -m 644 $(B)/libwpe-hbbtv.a $(DESTDIR)$(PREFIX)/lib/libwpe-hbbtv.a
	install -D -m 644 src/hbbtv.h $(DESTDIR)$(PREFIX)/include/wpe-hbbtv/hbbtv.h
ifeq ($(BACKEND),build)
	install -D -m 755 $(B)/libWPEBackend-stb.so $(DESTDIR)$(PREFIX)/lib/libWPEBackend-stb.so
	install -D -m 644 backend/wpe-stb.h $(DESTDIR)$(PREFIX)/include/wpe-stb/wpe-stb.h
endif

# the neutrino plugins, pointed at the browser of this PREFIX: hbbtv.lua
# starts it with the channel's application (named as openhbbtvbrowser's,
# which it replaces), webbrowser.lua for ordinary web pages
install-wpe-browser-plugin:
	install -d $(DESTDIR)$(NEUTRINO_PLUGINDIR)
	set -e; for p in hbbtv webbrowser; do \
		sed 's#^local BROWSER  = .*#local BROWSER  = "$(PREFIX)/bin/wpe-browser"#' neutrino/$$p.lua > $(DESTDIR)$(NEUTRINO_PLUGINDIR)/$$p.lua; \
		chmod 644 $(DESTDIR)$(NEUTRINO_PLUGINDIR)/$$p.lua; \
		install -m 644 neutrino/$$p.cfg $(DESTDIR)$(NEUTRINO_PLUGINDIR)/$$p.cfg; \
	done

clean:
	rm -rf $(B)

.PHONY: all install install-wpe-browser-plugin clean
