# wpebackend-stb: CC, CFLAGS, LDFLAGS and PKG_CONFIG from the buildsystem.
# All platforms are built in and the one of the box's driver is chosen at
# run time (platform.c), so one build runs on all boxes; the driver
# libraries are opened with dlopen(), none is linked. PLATFORM = nxpl
# (Broadcom, Nexus), v3d (Broadcom, v3dplatform layer) or mali (HiSilicon)
# fixes the platform instead (WPE_STB_PLATFORM in the environment too).
PKG_CONFIG ?= pkg-config
PLATFORM ?= auto
B ?= .

LIB = $(B)/libWPEBackend-stb.so

SRCS = wpebackend-stb.c platform.c platform-nxpl.c platform-v3d.c platform-mali.c fb.c
DEFS = $(if $(filter-out auto,$(PLATFORM)),-DWPE_STB_PLATFORM_DEFAULT='"$(PLATFORM)"')

all: $(LIB)

# fb.c: fb0, for the platforms that render into it (mali, v3d)
$(LIB): $(SRCS) platform.h fb.h wpe-stb.h
	$(CC) $(CFLAGS) $(DEFS) -fPIC -shared -fvisibility=hidden -Wall -o $@ \
		$(SRCS) \
		$(shell $(PKG_CONFIG) --cflags wpe-1.0 glib-2.0) \
		$(LDFLAGS) -Wl,-soname,libWPEBackend-stb.so \
		$(shell $(PKG_CONFIG) --libs wpe-1.0 glib-2.0) -ldl

.PHONY: all
