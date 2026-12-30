/*
 * <video> playback on the hardware decoders of the receiver.
 *
 * WPE WebKit is built without a media backend (no GStreamer): there is no
 * HTMLMediaElement of its own, <video> is an unknown element. This script
 * gives video and audio elements the HTMLMediaElement interface and plays
 * their sources (mp4, HLS, DASH; http and https) on the receiver's player:
 * the API /api/v1/hbbtv of the receiver, reached through the browser
 * (message handler "hbbtvPlayer"; it adds the access token, the page never
 * sees it). The picture appears on the video plane below the transparent
 * page; the element and what lies behind it are made see-through.
 *
 * Should WebKit have a media backend after all, its elements keep working
 * for what is not a plain http(s) URL (blob: sources of MediaSource players).
 */
(function () {
    if (window.__hbbtvNativeVideo)
        return;
    window.__hbbtvNativeVideo = true;
    window.HBBTV_NATIVE_VIDEO = true;

    function log(msg) {
        window.HBBTV_POLYFILL_DEBUG && console.log('hbbtv-native: ' + msg);
    }

    /* ---- the receiver's player ------------------------------------- */

    var handler = window.webkit && webkit.messageHandlers && webkit.messageHandlers.hbbtvPlayer;

    // resolves with the body of a 2xx answer, rejects otherwise
    function api(method, path, body) {
        if (!handler)
            return Promise.reject(new Error('no player'));
        return handler.postMessage({ method: method, path: path, body: body ? JSON.stringify(body) : '' });
    }

    var player = {
        active: false,
        state: '',
        lastPosition: -1,
        timer: 0,
        generation: 0
    };

    function playerPlay(url, startMs) {
        playerStop();
        var generation = ++player.generation;
        log('play ' + url + ' at ' + startMs);
        api('POST', '/play', { url: url, start: startMs }).then(function () {
            if (generation !== player.generation)
                return;
            player.active = true;
            player.state = 'starting';
            player.lastPosition = -1;
            player.timer = setInterval(poll, 500);
            updateWindow();
        }, function (e) {
            if (generation === player.generation)
                onState('error', 'player not available: ' + e.message);
        });
    }

    function poll() {
        var generation = player.generation;
        api('GET', '').then(function (text) {
            if (!player.active || generation !== player.generation)
                return;
            var status;
            try { status = JSON.parse(text); } catch (e) { return; }
            if (!status || typeof status.state !== 'string')
                return;
            var state = status.state;
            var position = status.position | 0;
            var duration = status.duration | 0;
            if (state === 'ended' || state === 'error' || state === 'idle') {
                finish(state === 'idle' ? 'ended' : state, status.error || '');
                return;
            }
            if (state !== player.state) {
                player.state = state;
                if (state === 'playing' || state === 'paused')
                    onState(state, '');
            }
            if (state !== 'starting' && position !== player.lastPosition) {
                player.lastPosition = position;
                onPosition(position, duration);
            }
        }, function () {});
    }

    function finish(state, info) {
        clearInterval(player.timer);
        player.timer = 0;
        player.active = false;
        player.state = '';
        player.generation++;
        // also after the end: the receiver gets live TV back with the stop
        api('POST', '/stop').catch(function () {});
        log(state + ' ' + (info || ''));
        onState(state, info || '');
    }

    function playerStop() {
        if (player.active)
            finish('stopped', '');
        else
            player.generation++;
    }

    function playerCall(path, body) {
        if (player.active)
            api('POST', path, body).catch(function () {});
    }

    /* ---- the media element interface ------------------------------- */

    var nativeMedia = typeof HTMLMediaElement === 'function';
    var M, V;
    if (nativeMedia) {
        M = HTMLMediaElement.prototype;
        V = HTMLVideoElement.prototype;
    } else {
        // the interface objects pages look for (instanceof, constants)
        var illegal = function () { throw new TypeError('Illegal constructor'); };
        var MediaElement = function HTMLMediaElement() { illegal(); };
        MediaElement.prototype = Object.create(HTMLElement.prototype, { constructor: { value: MediaElement, writable: true, configurable: true } });
        var VideoElement = function HTMLVideoElement() { illegal(); };
        VideoElement.prototype = Object.create(MediaElement.prototype, { constructor: { value: VideoElement, writable: true, configurable: true } });
        var AudioElement = function HTMLAudioElement() { illegal(); };
        AudioElement.prototype = Object.create(MediaElement.prototype, { constructor: { value: AudioElement, writable: true, configurable: true } });
        var constants = {
            NETWORK_EMPTY: 0, NETWORK_IDLE: 1, NETWORK_LOADING: 2, NETWORK_NO_SOURCE: 3,
            HAVE_NOTHING: 0, HAVE_METADATA: 1, HAVE_CURRENT_DATA: 2, HAVE_FUTURE_DATA: 3, HAVE_ENOUGH_DATA: 4
        };
        Object.keys(constants).forEach(function (k) {
            MediaElement[k] = constants[k];
            Object.defineProperty(MediaElement.prototype, k, { value: constants[k] });
        });
        window.HTMLMediaElement = MediaElement;
        window.HTMLVideoElement = VideoElement;
        window.HTMLAudioElement = AudioElement;
        if (typeof window.MediaError !== 'function') {
            window.MediaError = function MediaError() { illegal(); };
            ['MEDIA_ERR_ABORTED', 'MEDIA_ERR_NETWORK', 'MEDIA_ERR_DECODE', 'MEDIA_ERR_SRC_NOT_SUPPORTED'].forEach(function (k, i) {
                window.MediaError[k] = i + 1;
            });
        }
        M = MediaElement.prototype;
        V = M; // video and audio share one implementation

        // what HTMLMediaElement has besides the playback: attributes reflected
        function reflectBool(name) {
            Object.defineProperty(M, name, {
                configurable: true,
                get: function () { return this.hasAttribute(name); },
                set: function (v) { if (v) this.setAttribute(name, ''); else this.removeAttribute(name); }
            });
        }
        ['autoplay', 'loop', 'controls', 'playsInline'].forEach(function (n) { reflectBool(n === 'playsInline' ? 'playsinline' : n); });
        function reflectString(name, attr) {
            Object.defineProperty(M, name, {
                configurable: true,
                get: function () { return this.getAttribute(attr || name) || ''; },
                set: function (v) { this.setAttribute(attr || name, String(v)); }
            });
        }
        reflectString('poster');
        reflectString('preload');
        reflectString('crossOrigin', 'crossorigin');
        Object.defineProperty(M, 'width', { configurable: true, get: function () { return parseInt(this.getAttribute('width'), 10) || 0; }, set: function (v) { this.setAttribute('width', String(v)); } });
        Object.defineProperty(M, 'height', { configurable: true, get: function () { return parseInt(this.getAttribute('height'), 10) || 0; }, set: function (v) { this.setAttribute('height', String(v)); } });
        Object.defineProperty(M, 'defaultMuted', { configurable: true, get: function () { return this.hasAttribute('muted'); }, set: function (v) { if (v) this.setAttribute('muted', ''); else this.removeAttribute('muted'); } });

        function trackList() {
            var list = document.createDocumentFragment(); // an EventTarget
            list.length = 0;
            list.getTrackById = function () { return null; };
            return list;
        }
        ['textTracks', 'audioTracks', 'videoTracks'].forEach(function (name) {
            Object.defineProperty(M, name, {
                configurable: true,
                get: function () { return this['__' + name] || (this['__' + name] = trackList()); }
            });
        });
        M.addTextTrack = function (kind, label, language) {
            return { kind: kind, label: label || '', language: language || '', mode: 'hidden', cues: [], activeCues: [],
                     addCue: function () {}, removeCue: function () {}, addEventListener: function () {}, removeEventListener: function () {} };
        };
        Object.defineProperty(M, 'mediaKeys', { configurable: true, get: function () { return null; } });
        M.setMediaKeys = function () { return Promise.reject(new DOMException('No key systems', 'NotSupportedError')); };
        M.fastSeek = function (t) { this.currentTime = t; };
        M.getStartDate = function () { return new Date(NaN); };

        // on<event> handlers of the media events, unless HTMLElement has them
        ['abort', 'canplay', 'canplaythrough', 'durationchange', 'emptied', 'ended', 'error', 'loadeddata',
         'loadedmetadata', 'loadstart', 'pause', 'play', 'playing', 'progress', 'ratechange', 'seeked', 'seeking',
         'stalled', 'suspend', 'timeupdate', 'volumechange', 'waiting'].forEach(function (type) {
            var prop = 'on' + type;
            if (prop in HTMLElement.prototype)
                return;
            Object.defineProperty(M, prop, {
                configurable: true,
                get: function () { return this['__' + prop] || null; },
                set: function (fn) {
                    if (this['__' + prop])
                        this.removeEventListener(type, this['__' + prop]);
                    this['__' + prop] = typeof fn === 'function' ? fn : null;
                    if (this['__' + prop])
                        this.addEventListener(type, this['__' + prop]);
                }
            });
        });
    }

    var orig = {};
    if (nativeMedia) {
        orig.play = M.play;
        orig.pause = M.pause;
        orig.load = M.load;
        orig.canPlayType = M.canPlayType;
        ['src', 'currentSrc', 'currentTime', 'duration', 'paused', 'ended', 'readyState', 'networkState', 'playbackRate',
         'defaultPlaybackRate', 'error', 'videoWidth', 'videoHeight', 'buffered', 'seekable', 'played', 'seeking',
         'volume', 'muted'].forEach(function (p) {
            orig[p] = Object.getOwnPropertyDescriptor(M, p) || Object.getOwnPropertyDescriptor(V, p);
        });
    }

    function state(el) {
        if (!el.__native)
            el.__native = { src: '', paused: true, ended: false, time: 0, duration: NaN, ready: 0, rate: 1, error: null,
                            started: false, seeking: false, volume: 1, muted: null };
        return el.__native;
    }

    function absolute(url) {
        try { return new URL(url, document.baseURI).href; } catch (e) { return url; }
    }

    function nativeUrl(url) {
        return !!url && /^https?:/i.test(url);
    }

    function sourceOf(el) {
        var s = state(el).src || el.getAttribute('src');
        if (!s) {
            var source = el.querySelector('source');
            if (source)
                s = source.getAttribute('src');
        }
        return s ? absolute(s) : '';
    }

    // played by the receiver: everything without a media backend of WebKit's
    function managed(el) {
        return !nativeMedia || nativeUrl(sourceOf(el));
    }

    function fire(el, type) {
        el.dispatchEvent(new Event(type));
    }

    function reset(el) {
        var s = state(el);
        s.paused = true; s.ended = false; s.time = 0; s.duration = NaN;
        s.ready = 0; s.known = false; s.error = null; s.started = false; s.seeking = false;
    }

    // hbbtv_hls.js has read the playlist: what a browser knows of a source
    // before it plays. Applications wait for it with their play().
    window.__hbbtvMediaInfo = function (el, duration) {
        var s = state(el);
        if (s.ready || !sourceOf(el))
            return;
        s.ready = 4;
        s.known = true;
        if (duration > 0) {
            s.duration = duration;
            fire(el, 'durationchange');
        }
        ['loadedmetadata', 'loadeddata', 'canplay', 'canplaythrough'].forEach(function (t) { fire(el, t); });
    };

    var active = null;

    /* ---- videos in frames ------------------------------------------- */

    // An application may have its player in a frame (SPORT1): this script runs
    // there as well. The page around it (of the same origin, or it cannot be
    // reached) then makes the hole for the frame, leaves the live picture's
    // window alone and stops the player when it drops the frame.
    var frameActive = null; // the frame of this page a video plays in

    function outerPage() {
        try {
            return window.frameElement && window.parent.__hbbtvFrameVideo || null;
        } catch (e) {
            return null;
        }
    }
    function outerStart() {
        var outer = outerPage();
        if (outer)
            outer.start(window.frameElement);
    }
    function outerStop() {
        var outer = outerPage();
        if (outer)
            outer.stop();
    }
    // a box of this page in the whole page, and the size of that
    function wholePage(r) {
        var x = r.left, y = r.top, w = window;
        try {
            for (; w.frameElement; w = w.parent) {
                var f = w.frameElement.getBoundingClientRect();
                x += f.left + w.frameElement.clientLeft;
                y += f.top + w.frameElement.clientTop;
            }
        } catch (e) {}
        return { left: x, top: y, right: x + r.width, bottom: y + r.height, pageWidth: w.innerWidth, pageHeight: w.innerHeight };
    }
    window.__hbbtvFrameVideo = {
        start: function (frame) {
            if (active)
                stopElement(active);
            unpunch();
            frameActive = frame;
            punch(frame);
            outerStart();
        },
        moved: function () {
            if (frameActive)
                repunch(frameActive);
        },
        stop: function () {
            if (!frameActive)
                return;
            frameActive = null;
            unpunch();
            outerStop();
        }
    };
    // the picture lies below the whole page: while it plays, nothing may
    // paint over its place from below - the element and everything holding
    // it, and whatever lies behind it, which a browser drawing the video
    // itself would cover anyway. What lies in front of it stays.
    var punched = [];
    var punchedDepth = 0;
    var punchCount = 0;
    var punchedFull = false;
    function depth(el) {
        var n = 0;
        for (var node = el; node; node = node.parentElement)
            n++;
        return n;
    }
    function setStyle(node, prop, value) {
        if (!node.style)
            return;
        node.__punch = node.__punch || {};
        if (node.__punch[prop])
            return;
        node.__punch[prop] = true;
        punched.push([node, prop, node.style.getPropertyValue(prop), node.style.getPropertyPriority(prop)]);
        node.style.setProperty(prop, value, 'important');
    }
    function fullscreen(el) {
        var r = el.getBoundingClientRect();
        return r.width >= window.innerWidth * 0.9 && r.height >= window.innerHeight * 0.9;
    }
    // the web mode: width and height attributes size a <video>, below any
    // style sheet of the page
    if (window.HBBTV_WEB_PAGE) {
        var sizes = new CSSStyleSheet(), sized = {};
        document.adoptedStyleSheets = Array.from(document.adoptedStyleSheets).concat(sizes);
        var sizeVideos = function () {
            document.querySelectorAll('video[width],video[height]').forEach(function (v) {
                var w = v.getAttribute('width'), h = v.getAttribute('height'), key = w + ' ' + h;
                if (sized[key])
                    return;
                sized[key] = true;
                var length = function (n) {
                    return /^\s*\d+(\.\d+)?\s*%/.test(n) ? parseFloat(n) + '%' : parseFloat(n) >= 0 ? parseFloat(n) + 'px' : 'auto';
                };
                var match = ['width', 'height'].map(function (a) {
                    return v.hasAttribute(a) ? '[' + a + '="' + CSS.escape(v.getAttribute(a)) + '"]' : ':not([' + a + '])';
                }).join('');
                sizes.insertRule(':where(video' + match + '){width:' + length(w) + ';height:' + length(h) +
                    (w > 0 && h > 0 ? ';aspect-ratio:' + w + '/' + h : '') + '}');
            });
        };
        new MutationObserver(sizeVideos).observe(document, { childList: true, subtree: true });
    }

    // the web mode: applications are laid out above the picture, ordinary
    // pages are not, with a video in the middle of a text on white. Their
    // backgrounds stay, but for the hole: the colour of the node in four
    // strips around r.
    var webPage = !!window.HBBTV_WEB_PAGE;
    function around(node, r) {
        var color = getComputedStyle(node).backgroundColor;
        var clear = /^(transparent|rgba\(.*, 0\))$/;
        if (node === document.documentElement && clear.test(color)) {
            // the page's: the body's colour, white without one
            color = document.body ? getComputedStyle(document.body).backgroundColor : '';
            if (!color || clear.test(color))
                color = '#fff';
        }
        if (clear.test(color))
            return 'transparent';
        var n = node.getBoundingClientRect(), far = 9999;
        var x = r.left - n.left, y = r.top - n.top;
        return [
            [-far, -far, 3 * far, far + y],
            [-far, y, far + x, r.height],
            [x + r.width, y, 2 * far, r.height],
            [-far, y + r.height, 3 * far, 99 * far]
        ].map(function (b) {
            return 'linear-gradient(' + color + ',' + color + ') ' + b[0] + 'px ' + b[1] + 'px / ' +
                Math.max(0, b[2]) + 'px ' + Math.max(0, b[3]) + 'px no-repeat border-box';
        }).join(',');
    }
    function punch(el) {
        punchedDepth = depth(el);
        punchedFull = fullscreen(el);
        var r = el.getBoundingClientRect();
        var holders = [];
        for (var node = el; node; node = node.parentElement)
            // all colours before the first change: the page's may be the body's
            holders.push([node, webPage && !punchedFull && node !== el ? around(node, r) : 'transparent']);
        holders.forEach(function (h) {
            setStyle(h[0], 'background', h[1]);
        });
        if (r.width <= 0 || r.height <= 0)
            return;
        // elementsFromPoint skips elements without pointer events
        var pe = [el.style.getPropertyValue('pointer-events'), el.style.getPropertyPriority('pointer-events')];
        el.style.setProperty('pointer-events', 'auto', 'important');
        [0.1, 0.5, 0.9].forEach(function (fx) {
            [0.1, 0.5, 0.9].forEach(function (fy) {
                var stack = document.elementsFromPoint(r.left + r.width * fx, r.top + r.height * fy);
                var i = stack.indexOf(el);
                if (i < 0)
                    return;
                var front = stack.slice(0, i);
                stack.slice(i + 1).forEach(function (e) {
                    if (e.contains(el))
                        return;
                    // covered by a full screen video: hidden, unless it holds
                    // something shown in front of the video (then only
                    // see-through); next to a video in a window - its button,
                    // the tiles around it - only see-through
                    if (!punchedFull || front.some(function (f) { return e.contains(f); }))
                        setStyle(e, 'background', 'transparent');
                    else
                        setStyle(e, 'visibility', 'hidden');
                });
            });
        });
        if (pe[0])
            el.style.setProperty('pointer-events', pe[0], pe[1]);
        else
            el.style.removeProperty('pointer-events');
    }
    // the polyfill sets src before it puts the element into the page, and
    // applications rebuild theirs: punch again when the element moved and
    // every few seconds
    function repunch(el) {
        if (fullscreen(el) !== punchedFull) {
            unpunch();
            punch(el);
        } else if (depth(el) !== punchedDepth || ++punchCount % 4 === 0) {
            // from scratch: what was hidden behind the video may hold
            // something in front of it by now (the controls of the
            // application), which stays invisible and is not found as long
            // as its parent is hidden. Nothing is painted in between.
            unpunch();
            punch(el);
        }
    }
    // the same at once when the application changes the page
    var repunchId = 0;
    function repunchSoon() {
        if (!(active || frameActive) || (!punchedFull && !webPage) || repunchId)
            return;
        repunchId = requestAnimationFrame(function () {
            repunchId = 0;
            if ((active || frameActive) && punchedDepth) {
                unpunch();
                punch(active || frameActive);
            }
        });
    }
    new MutationObserver(repunchSoon).observe(document, { childList: true, subtree: true });
    window.addEventListener('keydown', function () { setTimeout(repunchSoon, 50); }, true);
    if (webPage)
        window.addEventListener('scroll', repunchSoon, true);
    // the web mode's Media Source Extensions (web_mse.js) make the same holes
    if (window.__webMedia) {
        window.__webMedia.punch = punch;
        window.__webMedia.unpunch = unpunch;
    }
    function unpunch() {
        punchedDepth = 0;
        punched.splice(0).forEach(function (p) {
            if (p[2])
                p[0].style.setProperty(p[1], p[2], p[3]);
            else
                p[0].style.removeProperty(p[1]);
            delete p[0].__punch;
        });
    }

    function stopElement(el) {
        if (active === el) {
            unpunch();
            log('stop ' + new Error().stack.split('\n').slice(2, 5).join(' | '));
            active = null;
            playerStop();
            outerStop();
        }
        state(el).started = false;
    }

    function startElement(el) {
        var s = state(el);
        var url = sourceOf(el);
        // no source at all is no error for a media element: applications take
        // it away to let go of a video and load() then (ZDF, from the trailer
        // of a series to an episode)
        if (!url) {
            log('no source');
            return;
        }
        if (!nativeUrl(url)) {
            log('no playable source: ' + url);
            s.error = { code: 4, message: 'unsupported source', MEDIA_ERR_SRC_NOT_SUPPORTED: 4 };
            fire(el, 'error');
            return;
        }
        if (active && active !== el)
            stopElement(active);
        if (frameActive)
            window.__hbbtvFrameVideo.stop();
        active = el;
        outerStart();
        unpunch();
        punch(el);
        s.paused = false;
        s.ended = false;
        s.started = true;
        fire(el, 'play');
        playerPlay(url, Math.round(s.time * 1000));
        lastWindow = '';
        updateWindow();
    }

    function setSource(el, value) {
        var url = value ? absolute(String(value)) : '';
        log('src = ' + url);
        stopElement(el);
        reset(el);
        state(el).src = url;
        fire(el, 'emptied');
        if (url)
            fire(el, 'loadstart');
        if (url && el.autoplay)
            startElement(el);
    }

    Object.defineProperty(V, 'src', {
        configurable: true,
        get: function () {
            if (!managed(this))
                return orig.src.get.call(this);
            var attr = this.getAttribute('src');
            return state(this).src || (attr ? absolute(attr) : '');
        },
        set: function (value) {
            var url = value ? absolute(String(value)) : '';
            if (!nativeMedia || nativeUrl(url)) {
                setSource(this, value);
            } else {
                if (value)
                    log('webkit src = ' + String(value).substring(0, 80));
                if (state(this).src)
                    stopElement(this);
                state(this).src = '';
                orig.src.set.call(this, value);
            }
        }
    });
    Object.defineProperty(V, 'currentSrc', {
        configurable: true,
        get: function () { return managed(this) ? sourceOf(this) : orig.currentSrc.get.call(this); }
    });

    V.play = function () {
        if (!managed(this)) {
            log('webkit play() ' + (this.currentSrc || this.getAttribute('src') || '(no src)'));
            return orig.play.call(this);
        }
        log('play()');
        var s = state(this);
        if (active === this && s.started) {
            if (s.paused) {
                s.paused = false;
                playerCall('/resume');
                fire(this, 'play');
            }
        } else {
            startElement(this);
        }
        return Promise.resolve();
    };

    V.pause = function () {
        if (!managed(this))
            return orig.pause.call(this);
        log('pause()');
        var s = state(this);
        if (!s.paused) {
            s.paused = true;
            if (active === this)
                playerCall('/pause');
            fire(this, 'pause');
        }
    };

    V.load = function () {
        if (!managed(this))
            return orig.load.call(this);
        log('load()');
        stopElement(this);
        reset(this);
        fire(this, 'emptied');
        if (this.autoplay)
            startElement(this);
    };

    // what the receiver's player takes
    V.canPlayType = function (type) {
        var t = String(type || '').toLowerCase().split(';')[0].trim();
        if (/^(video|audio)\/(mp4|mpeg|mp2t|x-m4v|webm|ogg|aac|mp3)$/.test(t) ||
            t === 'application/dash+xml' || t === 'application/vnd.apple.mpegurl' || t === 'application/x-mpegurl' ||
            t === 'audio/mpegurl' || t === 'video/broadcast')
            return 'maybe';
        return nativeMedia && orig.canPlayType ? orig.canPlayType.call(this, type) : '';
    };

    Object.defineProperty(V, 'currentTime', {
        configurable: true,
        get: function () {
            return managed(this) ? state(this).time : orig.currentTime.get.call(this);
        },
        set: function (value) {
            if (!managed(this))
                return orig.currentTime.set.call(this, value);
            var s = state(this);
            log('currentTime = ' + value);
            s.time = Number(value) || 0;
            if (active === this && s.started) {
                s.seeking = true;
                fire(this, 'seeking');
                playerCall('/seek', { position: Math.round(s.time * 1000) });
            }
        }
    });

    function readOnly(name, value) {
        Object.defineProperty(V, name, {
            configurable: true,
            get: function () {
                return managed(this) ? value(state(this)) : orig[name].get.call(this);
            }
        });
    }
    readOnly('duration', function (s) { return s.duration; });
    readOnly('paused', function (s) { return s.paused; });
    readOnly('ended', function (s) { return s.ended; });
    readOnly('seeking', function (s) { return s.seeking; });
    readOnly('readyState', function (s) { return s.ready; });
    readOnly('networkState', function (s) { return s.started ? 2 : 1; });
    readOnly('error', function (s) { return s.error; });
    // players look at these before they trust a stream; the decoder output is
    // not known here, report an HD picture once playing
    readOnly('videoWidth', function (s) { return s.ready ? 1280 : 0; });
    readOnly('videoHeight', function (s) { return s.ready ? 720 : 0; });
    function ranges(s) {
        var end = isFinite(s.duration) ? s.duration : s.time;
        var n = s.ready ? 1 : 0;
        return {
            length: n,
            start: function (i) { if (i >= n) throw new DOMException('IndexSizeError'); return 0; },
            end: function (i) { if (i >= n) throw new DOMException('IndexSizeError'); return end; }
        };
    }
    readOnly('buffered', ranges);
    readOnly('seekable', ranges);
    readOnly('played', ranges);

    function readWrite(name, get, set) {
        Object.defineProperty(V, name, {
            configurable: true,
            get: function () {
                return managed(this) ? get(state(this), this) : orig[name].get.call(this);
            },
            set: function (value) {
                if (!managed(this))
                    return orig[name].set.call(this, value);
                set(state(this), value, this);
            }
        });
    }
    readWrite('playbackRate', function (s) { return s.rate; }, function (s, v, el) { s.rate = Number(v); fire(el, 'ratechange'); });
    readWrite('defaultPlaybackRate', function () { return 1; }, function () {});
    // the volume is the receiver's (its remote keys): only reported back
    readWrite('volume', function (s) { return s.volume; }, function (s, v, el) { s.volume = Math.min(1, Math.max(0, Number(v) || 0)); fire(el, 'volumechange'); });
    readWrite('muted', function (s, el) { return s.muted === null ? el.hasAttribute('muted') : s.muted; }, function (s, v, el) { s.muted = !!v; fire(el, 'volumechange'); });

    // the hardware picture follows the element on the page
    var lastWindow = '';
    function updateWindow() {
        var el = active;
        // not before the player has the stream: it would not get the window
        if (!el || !player.active)
            return;
        var r = wholePage(el.getBoundingClientRect());
        var vw = r.pageWidth, vh = r.pageHeight;
        var x = Math.max(0, Math.round(r.left)), y = Math.max(0, Math.round(r.top));
        var w = Math.round(Math.min(r.right, vw)) - x, h = Math.round(Math.min(r.bottom, vh)) - y;
        var key = [x, y, w, h, vw, vh].join(',');
        if (key === lastWindow)
            return;
        lastWindow = key;
        log('window ' + key);
        playerCall('/window', { x: x, y: y, width: w, height: h, page_width: vw, page_height: vh });
    }
    window.addEventListener('resize', updateWindow);

    function onState(name, info) {
        var el = active;
        if (!el)
            return;
        var s = state(el);
        log('state ' + name + ' ' + info);
        if (name === 'playing') {
            if (s.ready < 4) {
                s.ready = 4;
                ['loadedmetadata', 'loadeddata', 'canplay', 'canplaythrough'].forEach(function (t) { fire(el, t); });
            }
            s.paused = false;
            repunch(el);
            updateWindow();
            fire(el, 'playing');
        } else if (name === 'paused') {
            if (!s.paused) {
                s.paused = true;
                fire(el, 'pause');
            }
        } else if (name === 'ended') {
            active = null;
            unpunch();
            outerStop();
            s.started = false;
            s.paused = true;
            s.ended = true;
            fire(el, 'pause');
            fire(el, 'ended');
            if (el.loop) {
                s.time = 0;
                startElement(el);
            }
        } else if (name === 'error') {
            active = null;
            unpunch();
            outerStop();
            s.started = false;
            s.paused = true;
            s.error = { code: 4, message: info, MEDIA_ERR_SRC_NOT_SUPPORTED: 4 };
            fire(el, 'error');
        } else if (name === 'stopped') {
            // stopped from here (another element, a new source): nothing to report
        }
    }

    function onPosition(positionMs, durationMs) {
        var el = active;
        if (!el)
            return;
        var s = state(el);
        s.time = positionMs / 1000;
        var duration = durationMs > 0 ? durationMs / 1000 : Infinity;
        // the player's is that of the playlist, but for the rounding
        if (duration !== s.duration && !(s.known && Math.abs(duration - s.duration) < 2)) {
            s.duration = duration;
            fire(el, 'durationchange');
        }
        if (s.seeking) {
            s.seeking = false;
            fire(el, 'seeked');
        }
        fire(el, 'timeupdate');
        repunch(el);
        var outer = outerPage();
        if (outer)
            outer.moved();
        updateWindow();
    }

    /* ---- elements: <video> and <audio> get the interface ----------- */

    function isMedia(node) {
        return node && node.nodeType === 1 && (node.localName === 'video' || node.localName === 'audio');
    }

    function upgrade(el) {
        if (nativeMedia || el.__nativeUpgraded)
            return;
        el.__nativeUpgraded = true;
        Object.setPrototypeOf(el, el.localName === 'audio' ? HTMLAudioElement.prototype : HTMLVideoElement.prototype);
        // a source in the markup, autoplay: as a media element would load it
        if (el.autoplay && sourceOf(el))
            setTimeout(function () { if (!state(el).started && el.isConnected) startElement(el); }, 0);
    }

    function upgradeTree(node) {
        if (nativeMedia || !node || node.nodeType !== 1)
            return;
        if (isMedia(node))
            upgrade(node);
        if (node.querySelectorAll)
            Array.prototype.forEach.call(node.querySelectorAll('video,audio'), upgrade);
    }

    if (!nativeMedia) {
        // what WebKit makes of <video>; before createElementNS() below, which
        // createElement() of an XHTML document calls (hbbtv_xhtml.js)
        var plain = Object.getPrototypeOf(document.createElement('video'));
        var createElement = Document.prototype.createElement;
        Document.prototype.createElement = function (name) {
            var el = createElement.apply(this, arguments);
            if (isMedia(el))
                upgrade(el);
            return el;
        };
        var createElementNS = Document.prototype.createElementNS;
        Document.prototype.createElementNS = function (ns, name) {
            var el = createElementNS.apply(this, arguments);
            if (isMedia(el))
                upgrade(el);
            return el;
        };
        // An element from HTML text (innerHTML, jQuery) is met here only when
        // it is put into the page, but applications give it a source and play it
        // before that: the first use of the interface upgrades it.
        [HTMLMediaElement.prototype, HTMLVideoElement.prototype].forEach(function (proto) {
            Object.getOwnPropertyNames(proto).forEach(function (name) {
                if (name in plain)
                    return;
                Object.defineProperty(plain, name, {
                    configurable: true,
                    get: function () {
                        if (!isMedia(this) || this.__nativeUpgraded)
                            return undefined;
                        upgrade(this);
                        return this[name];
                    },
                    set: function (value) {
                        if (isMedia(this) && !this.__nativeUpgraded) {
                            upgrade(this);
                            this[name] = value;
                        } else {
                            Object.defineProperty(this, name, { value: value, writable: true, enumerable: true, configurable: true });
                        }
                    }
                });
            });
        });
    }

    new MutationObserver(function (mutations) {
        mutations.forEach(function (m) {
            if (m.type === 'attributes') {
                // setAttribute('src', ...) on an element of ours: a new source
                var el = m.target;
                if (isMedia(el) && el.__nativeUpgraded && managed(el)) {
                    var src = el.getAttribute('src');
                    if (src && absolute(src) !== state(el).src)
                        setSource(el, src);
                }
                return;
            }
            m.addedNodes.forEach(upgradeTree);
            // a removed element stops its playback
            if (active)
                m.removedNodes.forEach(function (node) {
                    if (active && (node === active || (node.contains && node.contains(active))))
                        stopElement(active);
                });
            // a removed frame takes its script along
            if (frameActive)
                m.removedNodes.forEach(function (node) {
                    if (frameActive && (node === frameActive || (node.contains && node.contains(frameActive)))) {
                        window.__hbbtvFrameVideo.stop();
                        api('POST', '/stop').catch(function () {});
                    }
                });
        });
    }).observe(document, { childList: true, subtree: true, attributes: true, attributeFilter: ['src'] });

    // the hardware picture lies below the page: keep media elements see-through
    function ready() {
        upgradeTree(document.documentElement);
        var style = document.createElement('style');
        // A browser that knows the type shows an object as a box; here it is an
        // inline element with fallback content, which width and height do not
        // apply to (ProSieben: 100% of the TV window, 20 pixels high). Below
        // any rule of the page.
        style.textContent = 'video { display: inline-block; background: transparent !important; }' +
            ':where(object[type^="video/" i]) { display: inline-block; }';
        (document.head || document.documentElement).appendChild(style);
    }
    if (document.readyState === 'loading')
        document.addEventListener('DOMContentLoaded', ready);
    else
        ready();

    /* ---- the TV window (video/broadcast) ---------------------------- */

    // A video/broadcast object shows the live picture in its box (the TV
    // window of a start page). The receiver scales the picture into it
    // (/window without a video of the application), and the page gets a
    // hole there: the backgrounds behind the object are masked out in its
    // box only (the rest of the page keeps them); those of html and body,
    // which paint the whole canvas, move to a layer of their own for that.
    // While an application video plays, that one has the picture.
    var tv = { el: null, key: null, masked: [], layer: null, roots: [] };
    var TV_STYLE = ['-webkit-mask-image', '-webkit-mask-size', '-webkit-mask-position',
                    '-webkit-mask-repeat', '-webkit-mask-composite'];

    var TV_MIN = 16;

    function tvObject() {
        var list = document.getElementsByTagName('object');
        for (var i = 0; i < list.length; i++) {
            var o = list[i];
            if (String(o.getAttribute('type') || o.type || '').toLowerCase() !== 'video/broadcast')
                continue;
            var r = o.getBoundingClientRect();
            // a dot (1x1) is no window: applications that only need the object
            // (123.tv, sonnenklar.TV) leave the live picture as it is with it
            if (r.width >= TV_MIN && r.height >= TV_MIN && getComputedStyle(o).visibility !== 'hidden')
                return o;
        }
        return null;
    }
    function painted(e) {
        var c = getComputedStyle(e);
        return c.backgroundImage !== 'none' || !/^(transparent|rgba\(.*,\s*0\))$/.test(c.backgroundColor);
    }
    function saveStyle(e, props) {
        return props.map(function (p) { return [p, e.style.getPropertyValue(p), e.style.getPropertyPriority(p)]; });
    }
    function restoreStyle(e, saved) {
        saved.forEach(function (s) {
            if (s[1])
                e.style.setProperty(s[0], s[1], s[2]);
            else
                e.style.removeProperty(s[0]);
        });
    }
    // everything of e outside the box r (page coordinates) stays. In per cent
    // of e: lengths would be scaled along on a page with zoom or a transform
    // (sonnenklar.TV: body at 66.5%)
    function maskOut(e, r) {
        var b = e.getBoundingClientRect();
        var place = function (offset, room) {
            return Math.abs(room) < 0.5 ? offset + 'px' : offset / room * 100 + '%';
        };
        if (!b.width || !b.height)
            return;
        tv.masked.push([e, saveStyle(e, TV_STYLE)]);
        e.style.setProperty('-webkit-mask-image', 'linear-gradient(#000,#000), linear-gradient(#000,#000)', 'important');
        e.style.setProperty('-webkit-mask-size', '100% 100%, ' + r.width / b.width * 100 + '% ' + r.height / b.height * 100 + '%', 'important');
        e.style.setProperty('-webkit-mask-position', '0 0, ' + place(r.left - b.left, b.width - r.width) + ' ' + place(r.top - b.top, b.height - r.height), 'important');
        e.style.setProperty('-webkit-mask-repeat', 'no-repeat', 'important');
        e.style.setProperty('-webkit-mask-composite', 'xor', 'important');
    }
    function tvUnmask() {
        tv.masked.forEach(function (m) { restoreStyle(m[0], m[1]); });
        tv.masked = [];
        tv.roots.forEach(function (m) { restoreStyle(m[0], m[1]); });
        tv.roots = [];
        if (tv.layer && tv.layer.parentNode)
            tv.layer.parentNode.removeChild(tv.layer);
        tv.layer = null;
    }
    function tvMask(el, r) {
        var root = document.documentElement, body = document.body;
        var behind = [];
        for (var e = el.parentElement; e; e = e.parentElement)
            behind.push(e);
        // what lies behind the object without holding it (a black box
        // under the object, ...)
        [0.1, 0.5, 0.9].forEach(function (fx) {
            [0.1, 0.5, 0.9].forEach(function (fy) {
                var stack = document.elementsFromPoint(r.left + r.width * fx, r.top + r.height * fy);
                var i = stack.indexOf(el);
                if (i >= 0)
                    stack.slice(i + 1).forEach(function (s) { if (behind.indexOf(s) < 0) behind.push(s); });
            });
        });
        // the canvas: the background of html, or of body when html has none
        var canvas = [root, body].filter(function (e) { return e && painted(e); });
        if (canvas.length && body) {
            var c = getComputedStyle(canvas[0]);
            tv.layer = document.createElement('div');
            tv.layer.setAttribute('style', 'position:fixed;left:0;top:0;width:100%;height:100%;pointer-events:none;' +
                'z-index:-2147483647;background-color:' + c.backgroundColor + ';background-image:' + c.backgroundImage +
                ';background-size:' + c.backgroundSize + ';background-position:' + c.backgroundPosition +
                ';background-repeat:' + c.backgroundRepeat);
            body.insertBefore(tv.layer, body.firstChild);
            canvas.forEach(function (e) {
                tv.roots.push([e, saveStyle(e, ['background'])]);
                e.style.setProperty('background', 'transparent', 'important');
            });
            maskOut(tv.layer, r);
        }
        behind.forEach(function (e) {
            if (e !== root && e !== body && painted(e))
                maskOut(e, r);
        });
    }
    function tvWindow(x, y, w, h) {
        var vw = window.innerWidth, vh = window.innerHeight;
        var key = [x, y, w, h, vw, vh].join(',');
        if (key === tv.key)
            return;
        tv.key = key;
        log('tv window ' + key);
        api('POST', '/window', { x: x, y: y, width: w, height: h, page_width: vw, page_height: vh }).catch(function () {});
    }
    function tvFull() {
        tvWindow(0, 0, window.innerWidth, window.innerHeight);
    }
    function tvUpdate() {
        // an application video has the picture (and its own window)
        if (active || player.active || frameActive) {
            if (tv.el)
                tvUnmask();
            tv.el = null;
            tv.key = null;
            return;
        }
        var el = tvObject();
        var r = el && el.getBoundingClientRect();
        var full = r && r.width >= window.innerWidth * 0.9 && r.height >= window.innerHeight * 0.9;
        if (!el || full) {
            if (tv.el)
                tvUnmask();
            tv.el = null;
            tvFull();
            return;
        }
        var x = Math.max(0, Math.round(r.left)), y = Math.max(0, Math.round(r.top));
        var w = Math.round(Math.min(r.right, window.innerWidth)) - x, h = Math.round(Math.min(r.bottom, window.innerHeight)) - y;
        var box = [x, y, w, h].join(',');
        if (el !== tv.el || box !== tv.box) {
            tvUnmask();
            tvMask(el, { left: x, top: y, width: w, height: h });
            tv.el = el;
            tv.box = box;
        }
        tvWindow(x, y, w, h);
    }
    // object boxes have no events of their own: look twice a second. The page
    // itself has the live picture, not its frames.
    if (window === window.top)
        setInterval(tvUpdate, 500);

    // leaving the page ends its playback (the browser stops it too) and
    // gives the picture its full screen back
    window.addEventListener('pagehide', function () {
        if (active)
            stopElement(active);
        if (tv.el)
            tvFull();
    });
})();
