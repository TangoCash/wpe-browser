# wpebackend-stb: CC, CFLAGS, LDFLAGS and PKG_CONFIG from the buildsystem;
# PLATFORM = nxpl (Broadcom) or mali (HiSilicon)
PKG_CONFIG ?= pkg-config
PLATFORM ?= nxpl
B ?= .

LIB = $(B)/libWPEBackend-stb.so

LIBS_nxpl = -lnxpl -lnexus -lv3ddriver
# (EGL comes with WebKit; the fbdev window is a plain struct)
LIBS_mali =

all: $(LIB)

$(LIB): wpebackend-stb.c platform-$(PLATFORM).c platform.h wpe-stb.h
	$(CC) $(CFLAGS) -fPIC -shared -fvisibility=hidden -Wall -o $@ \
		wpebackend-stb.c platform-$(PLATFORM).c \
		$(shell $(PKG_CONFIG) --cflags wpe-1.0 glib-2.0) \
		$(LDFLAGS) -Wl,-soname,libWPEBackend-stb.so \
		$(shell $(PKG_CONFIG) --libs wpe-1.0 glib-2.0) $(LIBS_$(PLATFORM))

.PHONY: all
