#!/usr/bin/env python3
"""strip-dashjs.py IN OUT - the HbbTV polyfill bundle without dash.js

openhbbtvbrowser's hbbtv_polyfill.js is a webpack bundle of 2.2 MB, 1.7 MB
of it dash.js (with imsc, codem-isoboxer and node shims): imported at module
level, so parsed and run at the start of every document and frame. Here the
receiver plays the videos (hbbtv_nativevideo.js) and WebKit has no media
backend, dash.js can't play anything. This keeps the modules the entry needs
with dash.js replaced by an empty module, and lets the A/V control object
take its non-dash path when there is no dash.js player.

IN is the bundle with the native video change (wpe-browser's
js/hbbtv_polyfill.js up to 3c7ef67).
"""
import re
import sys

DASHJS = "./node_modules/dashjs/build/es5/index.js"
AVCONTROL = "./src/js/hbbtv-polyfill/a-v-control-embedded-object.js"
DASH_CHECK = "if (this.isDashVideo && !window.HBBTV_NATIVE_VIDEO) {"


def main(src, dst):
    s = open(src, encoding="utf-8").read()
    starts = [(m.start(), m.group(1).strip('"'))
              for m in re.finditer(r'^/\*\*\*/ ("[^"]+"|\d+):', s, re.M)]
    entry = re.search(r'__webpack_require__\.s = "([^"]+)"', s).group(1)
    head = s[:starts[0][0]]
    mods = {}
    for i, (pos, name) in enumerate(starts):
        end = starts[i + 1][0] if i + 1 < len(starts) else len(s)
        text = s[pos:end]
        mods[name] = text[:text.rindex("/***/ })") + len("/***/ })")]

    # the modules the entry reaches, dash.js not followed
    keep, todo = [], [entry]
    while todo:
        name = todo.pop()
        if name in keep:
            continue
        keep.append(name)
        if name != DASHJS:
            todo += [d for d in re.findall(r'__webpack_require__\(/\*![^*]*\*/ "([^"]+)"\)', mods[name])
                     if d in mods]

    av = mods[AVCONTROL]
    if av.count(DASH_CHECK) != 1:
        sys.exit("%s: the dash.js check of %s is not there" % (src, AVCONTROL))
    mods[AVCONTROL] = av.replace(
        DASH_CHECK,
        'if (this.isDashVideo && !window.HBBTV_NATIVE_VIDEO && dashjs__WEBPACK_IMPORTED_MODULE_0__["MediaPlayer"]) {')
    mods[DASHJS] = ('/***/ "%s":\n'
                    "/*!*** dash.js left out (js/strip-dashjs.py) ***!*/\n"
                    "/***/ (function(module, exports) {\n\nmodule.exports = {};\n\n/***/ })" % DASHJS)

    out = head + ",\n\n".join(mods[n] for n in sorted(keep)) + "\n\n/******/ });\n"
    open(dst, "w", encoding="utf-8").write(out)
    print("%s: %d modules of %d, %d -> %d bytes" % (dst, len(keep), len(mods), len(s.encode()), len(out.encode())))


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    main(sys.argv[1], sys.argv[2])
