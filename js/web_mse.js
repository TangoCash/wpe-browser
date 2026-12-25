/* Media Source Extensions and Encrypted Media Extensions for the web mode:
 * WebKit is built without a media backend and has neither.
 *
 * The page's segments go to the media helper (player/, wpe-media) through the
 * message handler "webMedia" (src/hbbtv.c), which plays them on the
 * receiver's decoders; the picture is on the video plane below the page, as
 * that of hbbtv_nativevideo.js, whose holes this uses. The page does the rest
 * itself, as in any browser: manifests, qualities, licenses. Its key sessions
 * are those of the CDM in the helper, where the box has one.
 *
 * MP4 segments with H.264 (up to level 4.2) and AAC, AC-3 or E-AC-3; no
 * playback rates but 1, no text tracks. Injected only when the helper runs.
 */
(function () {
    var holes = window.__webMedia;
    delete window.__webMedia;
    var handler = window.webkit && webkit.messageHandlers && webkit.messageHandlers.webMedia;
    if (!holes || !holes.punch || !handler || window.MediaSource)
        return;
    var post = handler.postMessage.bind(handler);
    var debug = !!window.HBBTV_POLYFILL_DEBUG;
    function log(m) {
        if (debug)
            console.log('mse: ' + m);
    }
    function request(method, path, body) {
        return post({ method: method, path: path, body: body || '' }).then(function (t) {
            return t ? JSON.parse(t) : {};
        });
    }
    function call(path, body) {
        return request('POST', path, body);
    }
    function bytes(d) { return ArrayBuffer.isView(d) ? new Uint8Array(d.buffer, d.byteOffset, d.byteLength) : new Uint8Array(d); }
    function b64(d) { return bytes(d).toBase64(); }
    function unb64(s) { return Uint8Array.fromBase64(s); }
    function err(name, msg) { return new DOMException(msg || name, name); }
    function fire(t, type, Ev, init) { t.dispatchEvent(Ev ? new Ev(type, init) : new Event(type)); }
    function later(fn) { setTimeout(fn, 0); }
    function handlers(cls, types) {
        types.forEach(function (type) {
            var k = Symbol(type);
            Object.defineProperty(cls.prototype, 'on' + type, { configurable: true, enumerable: true,
                get: function () { return this[k] || null; },
                set: function (f) { if (this[k]) this.removeEventListener(type, this[k]); this[k] = typeof f === 'function' ? f : null; if (this[k]) this.addEventListener(type, this[k]); } });
        });
    }
    var inner = Symbol('inner');

    class TimeRanges {
        constructor(l) { this[inner] = l; }
        get length() { return this[inner].length; }
        start(i) { if (!(i in this[inner])) throw err('IndexSizeError'); return this[inner][i][0]; }
        end(i) { if (!(i in this[inner])) throw err('IndexSizeError'); return this[inner][i][1]; }
    }
    if (!window.TimeRanges) window.TimeRanges = TimeRanges;

    /* ---- MediaSource ------------------------------------------------- */

    function supported(type) {
        var m = /^\s*(video|audio)\/mp4\s*(?:;\s*codecs\s*=\s*"?([^"]*)"?)?/i.exec(String(type || ''));
        if (!m) return false;
        return (m[2] || '').split(',').every(function (c) {
            c = c.trim();
            var a = /^avc[13]\.([0-9a-f]{2})[0-9a-f]{2}([0-9a-f]{2})$/i.exec(c);
            if (a) return parseInt(a[2], 16) <= 42 && [66, 77, 88, 100].indexOf(parseInt(a[1], 16)) >= 0;
            return !c || /^mp4a\.40\.(2|5|29)$/i.test(c) || /^(ac-3|ec-3)$/i.test(c);
        });
    }

    var ids = 0;
    class SourceBufferList extends EventTarget {
        constructor() { super(); this[inner] = []; }
        get length() { return this[inner].length; }
        [Symbol.iterator]() { return this[inner][Symbol.iterator](); }
    }
    for (let i = 0; i < 8; i++) Object.defineProperty(SourceBufferList.prototype, i, { configurable: true, get: function () { return this[inner][i]; } });
    handlers(SourceBufferList, ['addsourcebuffer', 'removesourcebuffer']);

    class SourceBuffer extends EventTarget {
        constructor(ms, type) {
            super();
            this[inner] = { ms: ms, id: ++ids, type: type, ranges: [], updating: false, op: 0, offset: 0, init: null, from: 0, to: Infinity, mode: 'segments' };
        }
        get updating() { return this[inner].updating; }
        get buffered() { this[inner].check(); return new TimeRanges(this[inner].ranges.slice()); }
        get timestampOffset() { return this[inner].offset; }
        set timestampOffset(v) { this[inner].check(true); this[inner].offset = Number(v) || 0; }
        get mode() { return this[inner].mode; }
        set mode(v) { this[inner].check(true); this[inner].mode = String(v); }
        get appendWindowStart() { return this[inner].from; }
        set appendWindowStart(v) { this[inner].check(true); this[inner].from = Number(v); }
        get appendWindowEnd() { return this[inner].to; }
        set appendWindowEnd(v) { this[inner].check(true); this[inner].to = Number(v); }
        get audioTracks() { return []; }
        get videoTracks() { return []; }
        get textTracks() { return []; }
        appendBuffer(d) {
            var s = this[inner];
            s.check(true);
            if (s.ms[inner].el && s.ms[inner].el.error) throw err('InvalidStateError');
            /* the page makes room (remove()), or waits until some is played */
            if (s.ms[inner].full) throw err('QuotaExceededError');
            s.ms[inner].reopen();
            var text = s.id + ' ' + s.offset + ' ' + b64(d);
            run(this, function () { return call('/append', text).then(function (r) { took(s, r); }); });
        }
        appendBufferAsync(d) { var sb = this; return new Promise(function (ok) { sb.addEventListener('updateend', ok, { once: true }); sb.appendBuffer(d); }); }
        abort() {
            var s = this[inner];
            s.check();
            s.op++;
            call('/abort', String(s.id));
            s.from = 0; s.to = Infinity;
            if (s.updating) { s.updating = false; fire(this, 'abort'); fire(this, 'updateend'); }
        }
        remove(a, b) {
            var s = this[inner];
            s.check(true);
            if (!(a >= 0) || !(b > a)) throw new TypeError('range');
            s.ms[inner].reopen();
            run(this, function () { return call('/remove', s.id + ' ' + a + ' ' + (b === Infinity ? 1e15 : b)).then(function (r) { took(s, r); }); });
        }
        changeType(t) { this[inner].check(true); if (!supported(t)) throw err('NotSupportedError'); this[inner].type = t; }
    }
    handlers(SourceBuffer, ['updatestart', 'update', 'updateend', 'error', 'abort']);
    function took(s, r) {
        s.ranges = r.ranges || s.ranges;
        s.ms[inner].full = r.full;
        if (r.init) { s.init = r; log('init ' + s.id + ' ' + r.w + 'x' + r.h); }
        var el = s.ms[inner].el;
        if (el) {
            if (r.init && r.pssh) fire(el, 'encrypted', MediaEncryptedEvent, { initDataType: 'cenc', initData: unb64(r.pssh).buffer });
            later(function () { el[media] && el[media].tick(); });
        }
    }
    function run(sb, work) {
        var s = sb[inner], op = ++s.op;
        s.updating = true;
        later(function () { if (op === s.op) fire(sb, 'updatestart'); });
        work().then(function () {
            if (op !== s.op) return;
            s.updating = false;
            fire(sb, 'update');
            fire(sb, 'updateend');
        }, function (e) {
            if (op !== s.op) return;
            log('append failed: ' + e);
            s.updating = false;
            fire(sb, 'error');
            fire(sb, 'updateend');
        });
    }

    var sources = {};
    class MediaSource extends EventTarget {
        constructor() {
            super();
            var ms = this;
            this[inner] = { state: 'closed', duration: NaN, el: null, list: new SourceBufferList(),
                reopen: function () { if (this.state === 'ended') { this.state = 'open'; call('/eos', '0'); fire(ms, 'sourceopen'); } } };
        }
        static isTypeSupported(t) { return supported(t); }
        static get canConstructInDedicatedWorker() { return false; }
        get readyState() { return this[inner].state; }
        get sourceBuffers() { return this[inner].list; }
        get activeSourceBuffers() { return this[inner].list; }
        get duration() { return this[inner].state === 'closed' ? NaN : this[inner].duration; }
        set duration(v) {
            v = Number(v);
            if (!(v >= 0)) throw new TypeError('duration');
            if (this[inner].state !== 'open') throw err('InvalidStateError');
            if (v === this[inner].duration) return;
            this[inner].duration = v;
            if (this[inner].el) fire(this[inner].el, 'durationchange');
        }
        addSourceBuffer(t) {
            var s = this[inner];
            if (!t) throw new TypeError('type');
            if (!supported(t)) throw err('NotSupportedError');
            if (s.state !== 'open') throw err('InvalidStateError');
            var sb = new SourceBuffer(this, t);
            sb[inner].check = function (idle) {
                if (s.list[inner].indexOf(sb) < 0 || (idle && sb[inner].updating)) throw err('InvalidStateError');
            };
            s.list[inner].push(sb);
            log('addSourceBuffer ' + t);
            later(function () { fire(s.list, 'addsourcebuffer'); });
            return sb;
        }
        removeSourceBuffer(sb) {
            var l = this[inner].list, i = l[inner].indexOf(sb);
            if (i < 0) throw err('NotFoundError');
            sb[inner].op++;
            l[inner].splice(i, 1);
            call('/drop', String(sb[inner].id));
            later(function () { fire(l, 'removesourcebuffer'); });
        }
        endOfStream(e) {
            var s = this[inner];
            if (s.state !== 'open' || s.list[inner].some(function (b) { return b.updating; })) throw err('InvalidStateError');
            s.state = 'ended';
            if (!e) {
                var end = s.list[inner].reduce(function (m, b) { var r = b[inner].ranges; return r.length ? Math.max(m, r[r.length - 1][1]) : m; }, 0);
                if (end && end !== s.duration) { s.duration = end; if (s.el) fire(s.el, 'durationchange'); }
                call('/eos', '1');
            }
            var ms = this;
            later(function () { fire(ms, 'sourceended'); });
        }
        setLiveSeekableRange(a, b) { this[inner].live = [a, b]; }
        clearLiveSeekableRange() { this[inner].live = null; }
    }
    handlers(MediaSource, ['sourceopen', 'sourceended', 'sourceclose']);

    var createURL = URL.createObjectURL, revokeURL = URL.revokeObjectURL;
    URL.createObjectURL = function (o) {
        if (!(o instanceof MediaSource)) return createURL.apply(URL, arguments);
        var u = 'blob:' + location.origin + '/mse-' + (++ids);
        sources[u] = o;
        return u;
    };
    URL.revokeObjectURL = function (u) { if (sources[u]) delete sources[u]; else revokeURL.call(URL, u); };

    /* ---- the element -------------------------------------------------- */

    var media = Symbol('media');
    var V = HTMLVideoElement.prototype, M = HTMLMediaElement.prototype;
    function own(name) { for (var p = V; p; p = Object.getPrototypeOf(p)) { var d = Object.getOwnPropertyDescriptor(p, name); if (d) return d; } }

    function Player(el, ms) {
        var p = this;
        this.el = el; this.ms = ms;
        this.time = 0; this.at = 0; this.paused = !el.autoplay; this.ended = false; this.ready = 0; this.seeking = false;
        this.run = '';      // '', starting, playing, paused: the receiver's player
        this.op = 0; this.rate = 1; this.waiting = false; this.closed = false; this.punched = 0; this.win = '';
        this.moved = function () { p.punched = 0; };
        window.addEventListener('scroll', this.moved, true);
        this.timer = setInterval(function () { p.tick(); }, 250);
        call('/reset', '').then(function () {
            if (p.closed) return;
            ms[inner].el = el;
            ms[inner].state = 'open';
            fire(ms, 'sourceopen');
        });
    }
    Player.prototype = {
        now: function () {
            if (this.run !== 'playing' || this.waiting) return this.time;
            var t = this.time + (performance.now() - this.at) / 1000;
            return Math.min(t, this.time + 1.5);
        },
        buffered: function () {
            var l = this.ms[inner].list[inner];
            if (!l.length) return [];
            var ended = this.ms[inner].state === 'ended', last = 0;
            l.forEach(function (b) { b[inner].ranges.forEach(function (r) { last = Math.max(last, r[1]); }); });
            return l.map(function (b) {
                var r = b[inner].ranges.map(function (x) { return x.slice(); });
                if (ended && r.length) r[r.length - 1][1] = last;
                return r;
            }).reduce(function (a, b) {
                var out = [];
                a.forEach(function (x) { b.forEach(function (y) { var s = Math.max(x[0], y[0]), e = Math.min(x[1], y[1]); if (e > s) out.push([s, e]); }); });
                return out;
            });
        },
        ahead: function () {
            var t = this.now(), n = -1;
            this.buffered().forEach(function (r) { if (t >= r[0] - 0.12 && t < r[1]) n = r[1] - t; });
            return n;
        },
        setReady: function (r) {
            var was = this.ready;
            this.ready = r;
            if (!this.data && r >= 2) { this.data = true; fire(this.el, 'loadeddata'); }
            if (was < 3 && r >= 3) fire(this.el, 'canplay');
            if (was < 4 && r >= 4) fire(this.el, 'canplaythrough');
        },
        tick: function () {
            if (this.closed) return;
            var p = this, el = this.el, s = this.ms[inner], l = s.list[inner];
            if (!l.length || s.state === 'closed') return;
            if (this.ready < 1) {
                if (!l.every(function (b) { return b[inner].init; })) return;
                this.ready = 1;
                fire(el, 'durationchange');
                fire(el, 'loadedmetadata');
            }
            var a = this.ahead(), eos = s.state === 'ended';
            var full = eos && (this.now() >= s.duration - 0.3 || (a > 0 && this.now() + a >= s.duration - 0.2));
            if (this.seeking && a > 0 && this.run === '') {
                this.seeking = false;
                this.setReady(Math.max(2, this.ready));
                fire(el, 'timeupdate');
                fire(el, 'seeked');
            }
            this.setReady(a <= 0 ? 1 : a < 0.4 && !full ? 2 : a < 2 && !full ? 3 : 4);
            if (!this.paused && !this.ended && this.run === '' && (a >= 3 || full)) this.start();
            if (this.run === 'playing' && this.waiting && (a >= 1 || full)) {
                this.waiting = false;
                this.at = performance.now();
                if (this.starved) {
                    this.starved = false;
                    this.run = '';
                    this.start();
                } else {
                    call('/resume', '');
                    fire(el, 'playing');
                }
            } else if (this.run === 'playing' && !this.waiting && a < 0.25 && !full) {
                this.time = this.now();
                this.waiting = true;
                call('/pause', '');
                log('waiting at ' + this.time);
                fire(el, 'waiting');
            }
            this.poll();
            if (this.run && Date.now() - this.punched > 2000) { this.punched = Date.now(); holes.unpunch(); holes.punch(el); this.window(); }
        },
        start: function () {
            this.op++;
            this.run = 'starting';
            log('play at ' + this.time);
            call('/play', String(Math.round(this.time * 1000)));
        },
        poll: function () {
            var p = this, op = this.op, n = Date.now();
            if (!this.run || this.polling || n - (this.polled || 0) < 450) return;
            this.polling = true;
            this.polled = n;
            request('GET', '/state').then(function (r) {
                p.polling = false;
                if (p.closed || op !== p.op) return;
                var el = p.el;
                p.ms[inner].full = r.full;
                if (r.state === 'playing' && p.run === 'starting') {
                    p.run = 'playing';
                    p.time = Math.max(p.time, r.position / 1000);
                    p.at = performance.now();
                    if (p.paused) { p.run = 'paused'; call('/pause', ''); }
                    else fire(el, 'playing');
                } else if (r.state === 'playing' && p.run === 'playing') {
                    if (!p.waiting && Math.abs(p.now() - r.position / 1000) > 0.08) { p.time = r.position / 1000; p.at = performance.now(); }
                    else if (!p.waiting) { p.time = p.now(); p.at = performance.now(); }
                    fire(el, 'timeupdate');
                } else if (r.state === 'ended' && p.run === 'playing') {
                    p.run = '';
                    p.time = isFinite(p.ms[inner].duration) ? p.ms[inner].duration : p.time;
                    p.ended = true; p.paused = true;
                    fire(el, 'timeupdate'); fire(el, 'pause'); fire(el, 'ended');
                } else if (r.state === 'starved' && p.run === 'playing' && !p.starved) {
                    p.starved = true;
                    if (!p.waiting) { p.time = p.now(); p.waiting = true; fire(el, 'waiting'); }
                } else if (r.state === 'error') {
                    p.run = '';
                    p.paused = true;
                    p.error = { code: 3, message: r.error, MEDIA_ERR_DECODE: 3 };
                    console.error('media: ' + r.error);
                    fire(el, 'error');
                }
            }, function () { p.polling = false; });
        },
        window: function () {
            var r = this.el.getBoundingClientRect();
            var x = Math.max(0, r.left), y = Math.max(0, r.top);
            var w = JSON.stringify({
                x: Math.round(x), y: Math.round(y),
                width: Math.round(Math.min(r.right, innerWidth) - x), height: Math.round(Math.min(r.bottom, innerHeight) - y),
                page_width: innerWidth, page_height: innerHeight
            });
            if (w !== this.win && r.width > 0) { this.win = w; call('/window', w); }
        },
        seek: function (t) {
            t = Math.max(0, Number(t) || 0);
            if (isFinite(this.ms[inner].duration)) t = Math.min(t, this.ms[inner].duration);
            log('seek to ' + t);
            this.op++;
            if (this.run) call('/stop', '');
            this.run = ''; this.time = t; this.waiting = false; this.starved = false; this.ended = false; this.seeking = true;
            var el = this.el, p = this;
            later(function () { fire(el, 'seeking'); p.tick(); });
        },
        play: function () {
            var el = this.el;
            if (this.ended) { this.ended = false; this.seek(0); }
            if (this.paused) {
                this.paused = false;
                later(function () { fire(el, 'play'); });
                if (this.run === 'paused') { this.run = 'playing'; this.at = performance.now(); call('/resume', ''); later(function () { fire(el, 'playing'); }); }
            }
            this.tick();
            return Promise.resolve();
        },
        pause: function () {
            if (this.paused) return;
            var el = this.el;
            this.time = this.now();
            this.paused = true;
            if (this.run === 'playing') { this.run = 'paused'; call('/pause', ''); }
            later(function () { fire(el, 'timeupdate'); fire(el, 'pause'); });
        },
        close: function () {
            if (this.closed) return;
            this.closed = true;
            clearInterval(this.timer);
            window.removeEventListener('scroll', this.moved, true);
            call('/reset', '');
            holes.unpunch();
            this.ms[inner].state = 'closed';
            this.ms[inner].el = null;
            fire(this.ms, 'sourceclose');
        }
    };

    function attach(el, ms) {
        if (el[media]) { el[media].close(); el[media] = null; }
        if (!ms) return;
        el[media] = new Player(el, ms);
        later(function () { fire(el, 'loadstart'); });
    }
    function hook(name, get, set) {
        var d = own(name) || {};
        Object.defineProperty(V, name, { configurable: true, enumerable: true,
            get: function () { return this[media] ? get(this[media], this) : d.get ? d.get.call(this) : undefined; },
            set: function (v) { if (this[media] && set) set(this[media], v, this); else if (d.set) d.set.call(this, v); } });
    }
    var src = own('src');
    Object.defineProperty(V, 'src', { configurable: true, enumerable: true,
        get: function () { return this[media] ? this[media].url || '' : src.get.call(this); },
        set: function (v) {
            var ms = sources[String(v)];
            attach(this, ms);
            if (ms) this[media].url = String(v); else src.set.call(this, v);
        } });
    Object.defineProperty(V, 'srcObject', { configurable: true, enumerable: true, get: function () { return this[media] ? this[media].ms : null; }, set: function (v) { attach(this, v instanceof MediaSource ? v : null); } });
    var setAttribute = Element.prototype.setAttribute, removeAttribute = Element.prototype.removeAttribute;
    V.setAttribute = function (n, v) { if (String(n).toLowerCase() === 'src' && sources[String(v)]) this.src = v; else setAttribute.call(this, n, v); };
    V.removeAttribute = function (n) { if (String(n).toLowerCase() === 'src' && this[media]) attach(this, null); removeAttribute.call(this, n); };
    hook('currentSrc', function (p) { return p.url || ''; });
    hook('currentTime', function (p) { return p.now(); }, function (p, v) { p.seek(v); });
    hook('duration', function (p) { return p.ready < 1 ? NaN : p.ms.duration; });
    hook('paused', function (p) { return p.paused; });
    hook('ended', function (p) { return p.ended; });
    hook('seeking', function (p) { return p.seeking; });
    hook('readyState', function (p) { return p.ready; });
    hook('networkState', function () { return 2; });
    hook('error', function (p) { return p.error || null; });
    hook('playbackRate', function (p) { return p.rate; }, function (p, v, el) { if (Number(v) !== p.rate) { p.rate = Number(v); fire(el, 'ratechange'); } });
    function size(k) { return function (p) { var n = 0; p.ms[inner].list[inner].forEach(function (b) { if (b[inner].init && b[inner].init.video) n = b[inner].init[k]; }); return n; }; }
    hook('videoWidth', size('w'));
    hook('videoHeight', size('h'));
    hook('buffered', function (p) { return new TimeRanges(p.buffered()); });
    hook('seekable', function (p) { var s = p.ms[inner], d = s.duration; return new TimeRanges(s.live ? [s.live] : d > 0 ? [[0, d === Infinity ? p.now() : d]] : []); });
    hook('played', function (p) { return new TimeRanges(p.now() > 0 ? [[0, p.now()]] : []); });
    ['play', 'pause'].forEach(function (n) { var o = V[n]; V[n] = function () { return this[media] ? this[media][n]() : o.apply(this, arguments); }; });
    var load = V.load;
    V.load = function () { if (this[media]) attach(this, this[media].ms); else load.call(this); };
    var canPlay = V.canPlayType;
    V.canPlayType = function (t) { return /codecs/.test(String(t)) ? (supported(t) ? 'probably' : '') : canPlay.call(this, t); };
    V.getVideoPlaybackQuality = function () { return { creationTime: performance.now(), totalVideoFrames: Math.round((this.currentTime || 0) * 25), droppedVideoFrames: 0, corruptedVideoFrames: 0 }; };
    window.addEventListener('pagehide', function () { call('/reset', ''); });

    window.MediaSource = MediaSource;
    window.SourceBuffer = SourceBuffer;
    window.SourceBufferList = SourceBufferList;

    /* ---- Encrypted Media Extensions ----------------------------------- */

    class MediaEncryptedEvent extends Event { constructor(t, i) { super(t, i); this.initDataType = i.initDataType; this.initData = i.initData; } }
    class MediaKeyMessageEvent extends Event { constructor(t, i) { super(t, i); this.messageType = i.messageType; this.message = i.message; } }
    var STATUS = ['usable', 'internal-error', 'expired', 'output-restricted', 'output-downscaled', 'status-pending', 'released'];
    var MESSAGE = ['license-request', 'license-renewal', 'license-release', 'individualization-request'];

    class MediaKeyStatusMap {
        constructor() { this[inner] = new Map(); }
        get size() { return this[inner].size; }
        has(k) { return this[inner].has(b64(k)); }
        get(k) { return this[inner].get(b64(k)); }
        forEach(f, self) { var m = this; this[inner].forEach(function (v, k) { f.call(self, v, unb64(k).buffer, m); }); }
        *entries() { for (var e of this[inner]) yield [unb64(e[0]).buffer, e[1]]; }
        *keys() { for (var k of this[inner].keys()) yield unb64(k).buffer; }
        values() { return this[inner].values(); }
        [Symbol.iterator]() { return this.entries(); }
    }

    var cdms = [], sessions = {}, early = {}, polling = false;
    function events() {
        if (polling) return;
        polling = true;
        call('/cdmpoll', cdms.join(' ')).then(function (l) {
            polling = false;
            l.forEach(function (e) { if (sessions[e.s]) deliver(sessions[e.s], e); else (early[e.s] = early[e.s] || []).push(e); });
            if (Object.keys(sessions).length) events();
        }, function () { polling = false; setTimeout(events, 1000); });
    }
    function deliver(ses, e) {
        var s = ses[inner];
        if (e.t === 'message') { log('cdm ' + MESSAGE[e.mt]); fire(ses, 'message', MediaKeyMessageEvent, { messageType: MESSAGE[e.mt] || 'license-request', message: unb64(e.d).buffer }); }
        else if (e.t === 'keys') {
            s.keys[inner].clear();
            e.k.forEach(function (k) { s.keys[inner].set(b64(unb64(k[0])), STATUS[k[1]] || 'internal-error'); });
            log('keys ' + Array.from(s.keys[inner].values()).join(','));
            fire(ses, 'keystatuseschange');
        } else if (e.t === 'expiration') s.expiration = e.at > 0 ? e.at * 1000 : NaN;
        else if (e.t === 'closed') { delete sessions[e.s]; s.keys[inner].clear(); s.over('closed-by-application'); }
    }

    class MediaKeySession extends EventTarget {
        constructor(cdm) {
            super();
            var s = this[inner] = { cdm: cdm, id: '', keys: new MediaKeyStatusMap(), expiration: NaN };
            s.closed = new Promise(function (ok) { s.over = ok; });
        }
        get sessionId() { return this[inner].id; }
        get expiration() { return this[inner].expiration; }
        get closed() { return this[inner].closed; }
        get keyStatuses() { return this[inner].keys; }
        generateRequest(type, data) {
            var ses = this, s = this[inner];
            if (s.used) return Promise.reject(err('InvalidStateError'));
            s.used = true;
            return call('/cdmcreate', s.cdm + ' ' + type + ' ' + b64(data)).then(function (r) {
                log('session ' + (r.err || 'ok'));
                if (r.err) throw err('InvalidStateError', r.err);
                s.id = r.id;
                sessions[r.id] = ses;
                later(function () { (early[r.id] || []).forEach(function (e) { deliver(ses, e); }); delete early[r.id]; events(); });
            });
        }
        load() { return Promise.resolve(false); }
        update(data) { return call('/cdmupdate', this[inner].id + ' ' + b64(data)).then(function (r) { log('update ' + (r.err || 'ok')); if (r.err) throw new TypeError(r.err); events(); }); }
        close() {
            var ses = this, s = this[inner];
            if (!s.id || !sessions[s.id]) { s.over('closed-by-application'); return Promise.resolve(); }
            return call('/cdmclose', s.id).then(function () { deliver(ses, { t: 'closed', s: s.id }); });
        }
        remove() { return this.close(); }
    }
    handlers(MediaKeySession, ['message', 'keystatuseschange']);

    class MediaKeys {
        constructor(cdm) { this[inner] = cdm; }
        createSession(type) { if (type && type !== 'temporary') throw err('NotSupportedError'); return new MediaKeySession(this[inner]); }
        setServerCertificate(c) { return call('/cdmcert', this[inner] + ' ' + b64(c)).then(function (r) { log('certificate ' + (r.err || 'ok')); if (r.err) throw new TypeError(r.err); return true; }); }
        getStatusForPolicy() { return Promise.resolve('status-pending'); }
    }

    /* what the CDM is used for here: it decrypts, the box's decoder does the
     * rest - the software crypto level, nothing above it */
    var LEVELS = ['', 'SW_SECURE_CRYPTO'];
    function pick(c) {
        var out = { label: c.label || '', initDataTypes: (c.initDataTypes || []).filter(function (t) { return t === 'cenc' || t === 'keyids'; }),
            audioCapabilities: [], videoCapabilities: [], distinctiveIdentifier: 'not-allowed', persistentState: 'not-allowed', sessionTypes: ['temporary'] };
        if ((c.initDataTypes || []).length && !out.initDataTypes.length) return null;
        if (c.distinctiveIdentifier === 'required') return null;
        if (!(c.audioCapabilities || []).length && !(c.videoCapabilities || []).length) return null;
        if (c.persistentState === 'required') out.persistentState = 'required';
        if ((c.sessionTypes || []).some(function (t) { return t !== 'temporary'; })) return null;
        for (var kind of ['audioCapabilities', 'videoCapabilities']) {
            var want = c[kind] || [];
            out[kind] = want.filter(function (x) { return supported(x.contentType) && LEVELS.indexOf(x.robustness || '') >= 0 && (!x.encryptionScheme || x.encryptionScheme === 'cenc' || x.encryptionScheme === 'cbcs'); })
                .map(function (x) { return { contentType: x.contentType, robustness: x.robustness || '', encryptionScheme: x.encryptionScheme || null }; });
            if (want.length && !out[kind].length) return null;
        }
        return out;
    }
    class MediaKeySystemAccess {
        constructor(ks, c) { this[inner] = { ks: ks, c: c }; }
        get keySystem() { return this[inner].ks; }
        getConfiguration() { return JSON.parse(JSON.stringify(this[inner].c)); }
        createMediaKeys() {
            return call('/cdmopen', this[inner].c.persistentState === 'required' ? '1' : '0').then(function (r) {
                if (r.err)
                    throw err('InvalidStateError', r.err);
                log('MediaKeys ' + r.id);
                cdms.push(r.id);
                return new MediaKeys(r.id);
            });
        }
    }
    var present;
    navigator.requestMediaKeySystemAccess = function (ks, configs) {
        log('access ' + ks + ' ' + JSON.stringify(configs));
        present = present || call('/cdmpresent').then(function (r) { return !r.err; });
        return present.then(function (is) {
            var found = null;
            if (is && ks === 'com.widevine.alpha')
                Array.from(configs || []).some(function (c) { found = pick(c); return found; });
            if (found)
                return new MediaKeySystemAccess(ks, found);
            log('no access');
            throw err('NotSupportedError', 'Unsupported keySystem or supportedConfigurations.');
        });
    };
    var keys = Symbol('keys');
    Object.defineProperty(M, 'mediaKeys', { configurable: true, get: function () { return this[keys] || null; } });
    M.setMediaKeys = function (k) { this[keys] = k; log('setMediaKeys ' + (k && k[inner])); return k ? call('/cdmuse', String(k[inner])).then(function () {}) : Promise.resolve(); };
    handlers(HTMLMediaElement, ['encrypted', 'waitingforkey']);
    Object.assign(window, { MediaKeys: MediaKeys, MediaKeySession: MediaKeySession, MediaKeySystemAccess: MediaKeySystemAccess, MediaKeyStatusMap: MediaKeyStatusMap, MediaKeyMessageEvent: MediaKeyMessageEvent, MediaEncryptedEvent: MediaEncryptedEvent });
})();
