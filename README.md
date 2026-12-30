# wpe-browser

An HbbTV browser for Linux set-top boxes, on [WPE WebKit](https://wpewebkit.org/)
(2.54, libwpe API). It shows the broadcaster's HbbTV application of the current
channel on a transparent page above the TV picture and plays the application's
videos on the receiver's own decoders. With `--web` it shows ordinary web pages
instead, made usable with the remote control, see [Web pages](#web-pages).

Made for receivers running [neutrino](https://github.com/neutrino-images); the
backend covers the Broadcom (Nexus, e.g. hd51, Vu+ 4K; v3dplatform, e.g. the
Edision OS mio 4K) and HiSilicon (Mali-450, e.g. hd60, hd61) boxes.

## Parts

| Path | What |
|------|------|
| `backend/` | `libWPEBackend-stb.so`, a libwpe backend: WebKit renders with EGL straight into a native window of the box's GL driver. One build serves all boxes: the driver libraries are opened at run time (no link to any), and the platform is the first whose driver is there (`WPE_STB_PLATFORM=nxpl|v3d|mali` or the build's `PLATFORM=` fixes it). nxpl: an NXPL window on the Broadcom graphics plane, scaled to the display; each window takes the first free nxpl client ID, so several views or browsers can be on the display at once, a later one above; on the Vu+, whose driver has no `libnexus`, it joins the Nexus server with `NxClient_Join` of `libdvb_client`, and TextureMapper composes instead of Skia (`WPE_STB_SKIA=1` tries Skia, `0` does without it on any box). v3d: a V3D window of the v3dplatform layer (Broadcom drivers without Nexus, e.g. Edision), which renders into `/dev/fb0` as Mali does: as large as the framebuffer, unscaled (one view at a time). mali: an fbdev window on `/dev/fb0` (Mali-450, GLES 2.0), as large as the framebuffer (one view at a time). |
| `src/hbbtv.c` | `libwpe-hbbtv.a` (`<wpe-hbbtv/hbbtv.h>`): what makes a web view an HbbTV one - the scripts, the XHTML type, the keys, the player bridge, the content filter - for other WPE browsers too (an HbbTV view next to their own). |
| `src/web.c`, `js/web_nav.js` | The web mode: tab stops, pointer, on-screen keyboard, address field, scrolling. |
| `src/media.c`, `js/web_mse.js` | The web mode's Media Source and Encrypted Media Extensions, on the media helper. |
| `player/` | `wpe-media`, the media helper: an optional program of its own (GPL) that plays what a page appends, with libeplayer3. |
| `src/` (the rest) | `wpe-browser`: options, the remote control, screenshots. |
| `js/hbbtv_polyfill.js` | The HbbTV/OIPF API (application manager, keysets, video/broadcast and A/V control objects), from [openhbbtvbrowser](https://github.com/oe-alliance/openhbbtvbrowser) (MIT, `js/LICENSE.openhbbtvbrowser`); changed: no dash.js player when the receiver plays the video, and dash.js (1.7 MB of the 2.2 MB bundle, run at the start of every document) left out by `js/strip-dashjs.py`: WebKit has no media backend here. |
| `js/xmlhttprequest_quirks.js` | URL fixes of some applications, from openhbbtvbrowser. |
| `js/hbbtv_dash.js` | A stand-in for dash.js: applications that bring their own would need Media Source Extensions, which WebKit does not have here; the manifest goes to the receiver's player instead. |
| `js/hbbtv_hls.js` | The same for hls.js. |
| `js/hbbtv_xhtml.js` | Applications come as `application/vnd.hbbtv.xhtml+xml`; the browser shows that type as XML, and this script makes `createElement()` create XHTML elements there. |
| `js/hbbtv_nativevideo.js` | `<video>`/`<audio>` on the receiver's player, see below. |
| `neutrino/` | The neutrino plugins: `hbbtv.lua` starts the browser with the application of the channel's AIT, `webbrowser.lua` ("Internet") in the web mode. |

## Video

WebKit is built without a media backend (no GStreamer: the boxes' decoders are
not reachable through it, and software decoding is far too slow). There is no
`HTMLMediaElement` of WebKit's own then. `hbbtv_nativevideo.js` gives `<video>`
and `<audio>` elements the media element interface and hands their sources
(MP4, HLS, DASH over http/https) to the receiver's player:

- the page posts requests to the message handler `hbbtvPlayer`; the browser
  sends them to `http://127.0.0.1/api/v1/hbbtv` (neutrino: `GET` for the state
  `{state, position, duration}`, `POST /play {url, start}`, `/pause`,
  `/resume`, `/stop`, `/seek {position}`, `/window {x, y, width, height,
  page_width, page_height}`; times in ms), with the access token from the
  environment (`HBBTV_TOKEN`), which the page never sees. With libwpe-hbbtv
  the port, the path and the token are the caller's (`HbbtvOptions`);
- the script polls the state twice a second and emulates the element's state
  and events (`play`, `playing`, `timeupdate`, `ended`, ...);
- the picture appears on the video plane below the page: the element and what
  lies behind it are made see-through, the picture follows the element's place
  on the page.

## Keys

All input devices are grabbed while the browser runs. The keys reach the page
as `keydown` (pressed, repeated) and `keyup` (released) events with the HbbTV
key codes (`VK_RED` ... `VK_BACK`); OK also clicks the focused element. BACK
goes to the application first, then to the history; with neither left, a hint
shows how to quit. MENU and POWER quit. Volume and mute are handed to neutrino
(its event socket `/tmp/neutrino.sock`), which handles them as always.

These are the keys of HbbTV applications; the web mode has its own.

## Web pages

`wpe-browser --web [URL]` is for ordinary pages: no HbbTV API, WebKit's own
user agent (`--user-agent` for another), WebKit's web security on, a white
background where the page has none. Without a URL it asks for an address.

| Key | What |
|-----|------|
| arrows | the tab stops: right and left go to the next and the one before, up and down to what lies there |
| OK | follows a link, presses a button, ticks a box; opens the on-screen keyboard in a text field and the choices of a list |
| BLUE | tab stops or pointer: the arrows move it, faster when held, OK clicks |
| YELLOW | another address |
| CH+ CH-, page up and down | scroll |
| EXIT, BACK | close the keyboard or list, leave full screen, the page before; then a hint how to quit |
| play/pause, rewind, forward | space, left and right arrow, as most players on the web have it |
| MENU, POWER | quit |

While the on-screen keyboard is open the arrows move in it only. A USB
keyboard types directly (German layout, as the on-screen one). Pages get real
pointer and key events, so frames of other sites work as well.

`<video>` with a file or an HLS or DASH address plays on neutrino's player as
described above. Pages that feed the video themselves (Media Source
Extensions, most of the large sites) need the media helper `wpe-media`, which
the browser starts and ends (`--media-helper PROGRAM`, `""` for none). It keeps
the segments in memory (up to 48 MB) and plays them on the decoders;
neutrino hands these over for as long, and live TV comes back afterwards. It
listens on a loopback port of its own and wants a token made up at each start.

If Google's Widevine CDM is on the box (libeplayer3 looks for
`/var/tuxbox/config/widevine/libwidevinecdm.so`; it is not part of this
project), pages also find Encrypted Media Extensions. They are told what is
there: software decryption (`SW_SECURE_CRYPTO`), no HDCP. Decrypted media goes
to the decoder and nowhere else.

Limits:

- WebKit runs without a JIT on 32 bit ARM: large sites start slowly;
- Media Source: MP4 with H.264 (up to level 4.2) and AAC, AC-3 or E-AC-3, normal
  speed only, one video at a time;
- services that ask for a certified device or a higher security level refuse to
  play, or play in low quality only;
- addresses in the home network need `--allow-local`, see below.

## The local network

The applications come from the internet. A content filter keeps them away from
the box itself and the home network: loads of `file:`, `localhost`, loopback,
private and link-local addresses fail (the receiver's APIs are on the box; the
player bridge does not go through the page). Names that resolve to such an
address are not caught. `--allow-local` turns the filter off (applications
served on the local network).

## Screenshots

The page lies on a plane the receiver's own screenshot does not see. Writing
`screenshot` into the FIFO (`--command-fifo`, default `/tmp/wpe-browser.cmd`)
makes the browser write the page with its transparency to `--screen-file`
(default `/tmp/wpe-browser.screen`): `"HBBS"`, width, height (32 bit little
endian each), then BGRA rows, not premultiplied. The neutrino plugin uses the
paths neutrino's screenshot reads. `js CODE` in the FIFO runs CODE in the
page and logs the result (JSON), for debugging.

## Usage

```
wpe-browser [--onid N --tsid N --sid N] [--channel NAME] [--app [ORG.]APP=URL]...
            [--red] [--lang DEU] [--size 1280x720]
            [--data /usr/share/wpe-browser] [--profile /var/tuxbox/config/wpe-browser]
            [--command-fifo PATH] [--screen-file PATH] [--enable-script-debugging]
            [--allow-local] URL
wpe-browser --web [--user-agent UA] [--media-helper /usr/bin/wpe-media]
            [--lang DEU] [--size ...] [--data ...] ... [URL]
```

`--app`, once for each application the channel signals (ids hexadecimal), is what
`dvb://current.ait/ORG.APP` addresses are looked up in: from `createApplication()`,
a link, or as the URL to start with. An application that ends itself
(`destroyApplication()` without opening another, `window.close()`) quits the browser.

`--channel` is the name of the service: some applications tell their channels
apart by it.

`--red` presses RED once the page has loaded: a broadcaster's start application
shows a small hint at most until then. The neutrino plugin starts that
application (the AIT's autostart one) this way; it asks only on a channel that
has several and none of them marked.

The profile keeps cookies (`cookies.sqlite`), local storage and IndexedDB of
the applications across starts, so logins stay; the HTTP cache is in
`/tmp/wpe-browser-cache`. Remove the profile directory to log out of everything.

The page is 1280x720, the size HbbTV applications are made for; the nxpl
backend scales it to the display. On Mali and v3d the window has the framebuffer's
size; a larger one zooms the page (viewport included), so that it still
measures 1280 wide. `WEBKIT_SKIA_ENABLE_CPU_RENDERING=1` switches WebKit to CPU
rendering, should a GL driver not cope.

On the Mali-450 WebKit paints with the GPU only with a small patch to its Skia:
the driver's `eglGetProcAddress()` does not know `glGetFloatv`, so the function has
to be in the list of core functions (`GR_GL_CORE_FUNCTIONS_EACH` in
`Source/ThirdParty/skia/src/gpu/ganesh/gl/GrGLCoreFunctions.h`: `M(glGetFloatv) \`).
Without it WebKit paints on the CPU, less than half as fast.

## Building

Needs WPE WebKit 2.54 with the legacy API (`-DENABLE_WPE_LEGACY_API=ON`), libwpe,
GLib and EGL headers. The box's driver is only needed at run time (Broadcom:
`libv3ddriver`, `libnxpl` and `libnexus` (Vu+: `libdvb_client`), or
`libv3dplatform`; HiSilicon:
`libMali`), and `libEGL.so.1` and `libGLESv2.so.2` linked to it, which
WebKit's libepoxy opens.

```
make CC=... CFLAGS=... LDFLAGS=... PKG_CONFIG=... [PLATFORM=auto|nxpl|v3d|mali]
make install DESTDIR=... PREFIX=/usr
make install-wpe-browser-plugin DESTDIR=...
```

`install-wpe-browser-plugin` puts the plugin into neutrino's plugin directory
(`NEUTRINO_PLUGINDIR`, default `/usr/share/tuxbox/neutrino/plugins`, whatever
the `PREFIX`), pointed at `$(PREFIX)/bin/wpe-browser`. `hbbtv.lua` is named as
openhbbtvbrowser's plugin and replaces that.

The media helper is built on its own; it needs FFmpeg, libcurl, zlib, OpenSSL and
the sources of libeplayer3 from
[TangoCash's libstb-hal](https://github.com/TangoCash/tc-libstb-hal):

```
make -C player CC=... CXX=... CFLAGS=... LDFLAGS=... LIBEPLAYER3=/path/to/libstb-hal/libeplayer3
make -C player install DESTDIR=... PREFIX=/usr
```

`BACKEND=installed` builds the browser only, against a `libWPEBackend-stb`
installed on its own. A WebKit configuration that fits (no GStreamer, XSLT, WPE
platform; ICU, libsoup 3 with glib-networking/OpenSSL for https, WOFF2) is the
one of the `wpewebkit` package of the
[neutrino-images build system](https://github.com/TangoCash/tc-buildsystem).

## Status

Tested on an hd51 (Broadcom, nxpl) with neutrino: ZDF mediathek and the KiKA
player (ARD mediathek) - pages, navigation, videos on the receiver's player
(play, pause, back, end), quitting. libwpe-hbbtv as a second view of another
WPE browser on the same box (its own web process and window): ZDF start
application and mediathek with video, the content filter. On a Vu+
(Ultimo 4K) Skia composes too. The web mode on the hd51: tab stops, pointer,
on-screen keyboard, forms, lists and frames; an MP4 file on neutrino's player;
Media Source with clear and encrypted (cenc, cbcs) test streams, jumps, pause
and a change of quality. The sound of the media helper has not been
checked yet. The v3d backend builds but has not run on a
box yet.

## License

MIT, see `LICENSE`. `js/hbbtv_polyfill.js` and `js/xmlhttprequest_quirks.js`:
MIT, openhbbtvbrowser (`js/LICENSE.openhbbtvbrowser`). The plugins in `neutrino/`:
WTFPLv2. `player/`: GPL-2.0-or-later (`player/LICENSE`), as libeplayer3, which it
links; the browser only talks to it over a socket.
