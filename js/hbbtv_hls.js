/*
 * hls.js on the player of the receiver.
 *
 * As hbbtv_dash.js, for applications that bring hls.js (DMAX, TELE 5,
 * Eurosport, ...): it needs Media Source Extensions, which WebKit does not
 * have here, and most applications ask Hls.isSupported() and then do nothing
 * at all. The receiver plays HLS itself, so window.Hls is a stand-in with
 * the interface of hls.js that gives the playlist to the page's <video>,
 * which hbbtv_nativevideo.js plays on the receiver. An hls.js the page loads
 * finds the stand-in and leaves it in place.
 *
 * An instance has the members of the real one only: applications add their
 * own where there is none (play(), currentTime(), ...).
 *
 * The playlist is read here too, for its levels and the duration: with
 * hls.js a page has them, and the events of the <video>, before it plays.
 *
 * Not there: what only hls.js knows (segments, the choice of a level, tracks)
 * and protected streams.
 */
(function () {
    if (window.__hbbtvHls || !window.HBBTV_NATIVE_VIDEO || typeof window.MediaSource === 'function')
        return;
    window.__hbbtvHls = true;

    function log(msg) {
        window.HBBTV_POLYFILL_DEBUG && console.log('hbbtv-hls: ' + msg);
    }

    // MEDIA_ATTACHED: 'hlsMediaAttached', ...
    var EVENTS = {};
    ('MEDIA_ATTACHING MEDIA_ATTACHED MEDIA_DETACHING MEDIA_DETACHED BUFFER_RESET BUFFER_CODECS BUFFER_CREATED ' +
     'BUFFER_APPENDING BUFFER_APPENDED BUFFER_EOS BUFFER_FLUSHING BUFFER_FLUSHED MANIFEST_LOADING MANIFEST_LOADED ' +
     'MANIFEST_PARSED LEVEL_SWITCHING LEVEL_SWITCHED LEVEL_LOADING LEVEL_LOADED LEVEL_UPDATED LEVEL_PTS_UPDATED ' +
     'LEVELS_UPDATED AUDIO_TRACKS_UPDATED AUDIO_TRACK_SWITCHING AUDIO_TRACK_SWITCHED AUDIO_TRACK_LOADING ' +
     'AUDIO_TRACK_LOADED SUBTITLE_TRACKS_UPDATED SUBTITLE_TRACKS_CLEARED SUBTITLE_TRACK_SWITCH SUBTITLE_TRACK_LOADING ' +
     'SUBTITLE_TRACK_LOADED SUBTITLE_FRAG_PROCESSED CUES_PARSED NON_NATIVE_TEXT_TRACKS_FOUND INIT_PTS_FOUND ' +
     'FRAG_LOADING FRAG_LOAD_PROGRESS FRAG_LOAD_EMERGENCY_ABORTED FRAG_LOADED FRAG_DECRYPTED FRAG_PARSING_INIT_SEGMENT ' +
     'FRAG_PARSING_USERDATA FRAG_PARSING_METADATA FRAG_PARSED FRAG_BUFFERED FRAG_CHANGED FPS_DROP ' +
     'FPS_DROP_LEVEL_CAPPING ERROR DESTROYING KEY_LOADING KEY_LOADED LIVE_BACK_BUFFER_REACHED BACK_BUFFER_REACHED')
        .split(' ').forEach(function (n) {
            EVENTS[n] = 'hls' + n.toLowerCase().replace(/(?:^|_)(.)/g, function (m, c) { return c.toUpperCase(); });
        });
    var ERROR_TYPES = {
        NETWORK_ERROR: 'networkError', MEDIA_ERROR: 'mediaError', KEY_SYSTEM_ERROR: 'keySystemError',
        MUX_ERROR: 'muxError', OTHER_ERROR: 'otherError'
    };
    var ERROR_DETAILS = {
        MANIFEST_LOAD_ERROR: 'manifestLoadError', MANIFEST_LOAD_TIMEOUT: 'manifestLoadTimeOut',
        MANIFEST_PARSING_ERROR: 'manifestParsingError', LEVEL_LOAD_ERROR: 'levelLoadError',
        LEVEL_LOAD_TIMEOUT: 'levelLoadTimeOut', FRAG_LOAD_ERROR: 'fragLoadError', FRAG_LOAD_TIMEOUT: 'fragLoadTimeOut',
        FRAG_PARSING_ERROR: 'fragParsingError', BUFFER_STALLED_ERROR: 'bufferStalledError',
        BUFFER_APPEND_ERROR: 'bufferAppendError', INTERNAL_EXCEPTION: 'internalException', UNKNOWN: 'unknown'
    };

    function Hls(config) {
        this.config = {};
        for (var k in Hls.DefaultConfig)
            this.config[k] = Hls.DefaultConfig[k];
        for (k in config || {})
            this.config[k] = config[k];
        this.userConfig = config || {};
        this.url = null;
        this.media = null;
        this.levels = [];
        this.audioTracks = [];
        this.audioTrack = -1;
        this.subtitleTracks = [];
        this.subtitleTrack = -1;
        this.subtitleDisplay = false;
        this.currentLevel = this.nextLevel = this.loadLevel = this.nextLoadLevel = -1;
        this.startLevel = this.firstLevel = 0;
        this.autoLevelCapping = -1;
        this.autoLevelEnabled = true;
        this.lowLatencyMode = false;
        this.bandwidthEstimate = NaN;
        this.latency = this.targetLatency = this.maxLatency = this.drift = 0;
        this.liveSyncPosition = null;
        this.audioTrackController = { audioTracks: this.audioTracks, audioTrack: -1 };
        var self = this;
        // private: not in for..in of the application
        Object.defineProperty(this, '__hls', {
            value: { listeners: {}, opened: false, timer: 0, relay: function (e) { relay(self, e); } }
        });
    }

    function later(hls, f) {
        // as the real one: the page adds its listeners after the call
        setTimeout(function () {
            if (!hls.__hls.destroyed)
                f();
        }, 0);
    }
    function relay(hls, e) {
        var p = hls.__hls, video = hls.media;
        if (!p.opened)
            return;
        if (e.type === 'loadedmetadata') {
            var live = video.duration === Infinity;
            loaded(hls, { live: live, totalduration: live ? 0 : video.duration, fragments: [], url: hls.url });
        } else if (e.type === 'error') {
            // nothing to recover: the receiver has tried
            hls.trigger(EVENTS.ERROR, {
                type: ERROR_TYPES.NETWORK_ERROR, details: ERROR_DETAILS.MANIFEST_LOAD_ERROR, fatal: true, url: hls.url,
                error: new Error((video.error && video.error.message) || 'playback failed')
            });
        }
    }
    function release(hls) {
        var p = hls.__hls;
        if (hls.media && p.opened) {
            p.opened = false;
            hls.media.removeAttribute('src');
            hls.media.src = '';
        }
    }
    function getText(url) {
        return fetch(url).then(function (r) {
            if (!r.ok)
                throw new Error('HTTP ' + r.status);
            return r.text();
        });
    }
    function attribute(line, name) {
        var m = new RegExp('[:,]' + name + '=("[^"]*"|[^,]*)').exec(line);
        return m ? m[1].replace(/"/g, '') : '';
    }
    function level(url, line) {
        var size = /^(\d+)x(\d+)$/.exec(attribute(line, 'RESOLUTION')) || [0, 0, 0];
        return { url: [url], uri: url, attrs: {}, bitrate: +attribute(line, 'BANDWIDTH') || 0, width: +size[1], height: +size[2],
                 name: attribute(line, 'NAME') || (+size[2] ? size[2] + 'p' : ''), codecSet: attribute(line, 'CODECS'),
                 details: null };
    }
    // the levels of a master playlist; none in a playlist of segments
    function levelsOf(text, base) {
        var lines = text.split(/\r?\n/), list = [];
        lines.forEach(function (l, i) {
            if (!/^#EXT-X-STREAM-INF:/.test(l))
                return;
            while (lines[++i] !== undefined && (!lines[i] || lines[i][0] === '#'));
            if (lines[i])
                list.push(level(new URL(lines[i].trim(), base).href, l));
        });
        return list.sort(function (a, b) { return a.bitrate - b.bitrate; });
    }
    function detailsOf(text, url) {
        var total = 0, m, re = /^#EXTINF:([\d.]+)/gm;
        while ((m = re.exec(text)))
            total += parseFloat(m[1]);
        return { live: !/^#EXT-X-ENDLIST/m.test(text), totalduration: total, fragments: [], url: url };
    }
    function loaded(hls, details) {
        var p = hls.__hls;
        if (p.loaded)
            return;
        p.loaded = true;
        hls.levels.forEach(function (l) { l.details = details; });
        hls.trigger(EVENTS.LEVEL_LOADED, { level: 0, id: 0, details: details, stats: {} });
        hls.trigger(EVENTS.LEVEL_UPDATED, { level: 0, details: details });
    }
    // a playlist that cannot be read here (CORS, ...) may play all the same
    function readPlaylist(hls, url) {
        var stale = function () { return hls.__hls.destroyed || hls.url !== url; };
        function parsed() {
            var data = { levels: hls.levels, audioTracks: [], subtitleTracks: [], subtitles: [], captions: [], url: url,
                         firstLevel: 0, stats: {}, audio: true, video: true, altAudio: false, networkDetails: null };
            hls.trigger(EVENTS.MANIFEST_LOADED, data);
            hls.trigger(EVENTS.MANIFEST_PARSED, data);
        }
        function known(details) {
            if (stale())
                return;
            if (details)
                loaded(hls, details);
            hls.__hls.duration = details ? (details.live ? Infinity : details.totalduration) : NaN;
            tellMedia(hls);
        }
        getText(url).then(function (text) {
            if (stale())
                return null;
            var list = levelsOf(text, url);
            if (list.length)
                hls.levels = list;
            parsed();
            return list.length ? getText(list[0].uri).then(function (t) { return detailsOf(t, list[0].uri); }) : detailsOf(text, url);
        }, function (e) {
            log('playlist not read: ' + e.message);
            if (!stale())
                parsed();
        }).then(known, function () { known(); });
    }
    function tellMedia(hls) {
        if (hls.media && hls.__hls.opened && hls.__hls.duration !== undefined)
            window.__hbbtvMediaInfo(hls.media, hls.__hls.duration);
    }
    // with a media element and a source: the playlist goes to the element.
    // It must not start by itself, the start position comes first.
    function open(hls) {
        var p = hls.__hls, video = hls.media, url = hls.url, start = hls.config.startPosition;
        if (!video || !url)
            return;
        log('open ' + url + ' at ' + start);
        var auto = video.autoplay;
        video.autoplay = false;
        video.src = url;
        video.autoplay = auto;
        if (start > 0)
            video.currentTime = start;
        p.opened = true;
        later(hls, function () {
            if (!p.opened || hls.url !== url)
                return;
            tellMedia(hls);
            if (video.autoplay && video.paused)
                video.play();
        });
    }

    var P = Hls.prototype;
    P.attachMedia = function (video) {
        // the version 1.6 also takes { media: ... }
        video = video && video.media ? video.media : video;
        if (!video)
            return;
        var hls = this;
        if (video !== hls.media) {
            hls.detachMedia();
            hls.media = video;
            ['loadedmetadata', 'error'].forEach(function (t) { video.addEventListener(t, hls.__hls.relay); });
            open(hls);
        }
        hls.trigger(EVENTS.MEDIA_ATTACHING, { media: video });
        later(hls, function () {
            if (hls.media === video)
                hls.trigger(EVENTS.MEDIA_ATTACHED, { media: video });
        });
    };
    P.detachMedia = function () {
        var hls = this, video = hls.media;
        if (!video)
            return;
        hls.trigger(EVENTS.MEDIA_DETACHING, {});
        release(hls);
        ['loadedmetadata', 'error'].forEach(function (t) { video.removeEventListener(t, hls.__hls.relay); });
        hls.media = null;
        hls.trigger(EVENTS.MEDIA_DETACHED, {});
    };
    P.loadSource = function (url) {
        var hls = this;
        release(hls);
        hls.url = url = new URL(url, document.baseURI).href;
        hls.levels = [level(url, '')];
        hls.__hls.loaded = false;
        hls.__hls.duration = undefined;
        hls.trigger(EVENTS.MANIFEST_LOADING, { url: url });
        open(hls);
        readPlaylist(hls, url);
    };
    P.destroy = function () {
        this.trigger(EVENTS.DESTROYING, undefined);
        this.detachMedia();
        this.__hls.destroyed = true;
        this.__hls.listeners = {};
        this.url = null;
    };
    ['startLoad', 'stopLoad', 'swapAudioCodec', 'recoverMediaError', 'pauseBuffering', 'resumeBuffering',
     'removeLevel'].forEach(function (n) { P[n] = function () {}; });

    P.on = P.addListener = function (type, fn, scope) {
        var l = this.__hls.listeners;
        (l[type] = l[type] || []).push({ fn: fn, scope: scope });
        return this;
    };
    P.once = function (type, fn, scope) {
        this.on(type, fn, scope);
        this.__hls.listeners[type].slice(-1)[0].once = true;
        return this;
    };
    P.off = P.removeListener = function (type, fn, scope) {
        var l = this.__hls.listeners;
        l[type] = (l[type] || []).filter(function (e) { return fn && (e.fn !== fn || (scope && e.scope !== scope)); });
        return this;
    };
    P.removeAllListeners = function (type) {
        if (type)
            delete this.__hls.listeners[type];
        else
            this.__hls.listeners = {};
        return this;
    };
    P.listeners = function (type) { return (this.__hls.listeners[type] || []).map(function (e) { return e.fn; }); };
    P.listenerCount = function (type) { return this.listeners(type).length; };
    P.emit = function (type) {
        var hls = this, args = Array.prototype.slice.call(arguments, 1), list = (hls.__hls.listeners[type] || []).slice();
        list.forEach(function (e) {
            if (e.once)
                hls.__hls.listeners[type] = (hls.__hls.listeners[type] || []).filter(function (o) { return o !== e; });
            try { e.fn.apply(e.scope || hls, args); } catch (x) { console.error(x); }
        });
        return list.length > 0;
    };
    P.trigger = function (type, data) { return this.emit(type, type, data); };

    Hls.version = '1.5.20';
    Hls.isSupported = Hls.isMSESupported = function () { return true; };
    Hls.getMediaSource = function () { return undefined; };
    Hls.Events = EVENTS;
    Hls.ErrorTypes = ERROR_TYPES;
    Hls.ErrorDetails = ERROR_DETAILS;
    Hls.DefaultConfig = { autoStartLoad: true, startPosition: -1, debug: false };

    // a setter that does nothing: a plain read-only property would end the
    // library's script in strict mode
    Object.defineProperty(window, 'Hls', {
        configurable: false,
        enumerable: true,
        get: function () { return Hls; },
        set: function () { log('Hls of the page left out'); }
    });
})();
