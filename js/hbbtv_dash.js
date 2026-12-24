/*
 * dash.js on the player of the receiver.
 *
 * Applications that bring dash.js of their own cannot play with it here: it
 * needs Media Source Extensions, and WebKit is built without a media
 * backend. The receiver plays DASH itself, so window.dashjs is a stand-in
 * with the interface of dash.js (MediaPlayer().create(), the part of it
 * applications use) that gives the manifest to the page's <video>, which
 * hbbtv_nativevideo.js plays on the receiver. A dash.js the page loads finds
 * the stand-in and leaves it in place.
 *
 * Not there: what only dash.js knows (segments, representations, tracks,
 * thumbnails) - empty answers - and protected streams.
 */
(function () {
    if (window.__hbbtvDash || !window.HBBTV_NATIVE_VIDEO || typeof window.MediaSource === 'function')
        return;
    window.__hbbtvDash = true;

    function log(msg) {
        window.HBBTV_POLYFILL_DEBUG && console.log('hbbtv-dash: ' + msg);
    }

    var EVENTS = {
        AST_IN_FUTURE: 'astInFuture', BUFFER_EMPTY: 'bufferStalled', BUFFER_LOADED: 'bufferLoaded',
        BUFFER_LEVEL_STATE_CHANGED: 'bufferStateChanged', DYNAMIC_TO_STATIC: 'dynamicToStatic', ERROR: 'error',
        FRAGMENT_LOADING_COMPLETED: 'fragmentLoadingCompleted', FRAGMENT_LOADING_PROGRESS: 'fragmentLoadingProgress',
        FRAGMENT_LOADING_STARTED: 'fragmentLoadingStarted', FRAGMENT_LOADING_ABANDONED: 'fragmentLoadingAbandoned',
        LOG: 'log', MANIFEST_LOADED: 'manifestLoaded', METRICS_CHANGED: 'metricsChanged', METRIC_CHANGED: 'metricChanged',
        METRIC_ADDED: 'metricAdded', METRIC_UPDATED: 'metricUpdated', PERIOD_SWITCH_COMPLETED: 'periodSwitchCompleted',
        PERIOD_SWITCH_STARTED: 'periodSwitchStarted', QUALITY_CHANGE_REQUESTED: 'qualityChangeRequested',
        QUALITY_CHANGE_RENDERED: 'qualityChangeRendered', TRACK_CHANGE_RENDERED: 'trackChangeRendered',
        SOURCE_INITIALIZED: 'sourceInitialized', STREAM_INITIALIZING: 'streamInitializing', STREAM_UPDATED: 'streamUpdated',
        STREAM_INITIALIZED: 'streamInitialized', STREAM_TEARDOWN_COMPLETE: 'streamTeardownComplete',
        TEXT_TRACKS_ADDED: 'allTextTracksAdded', TEXT_TRACK_ADDED: 'textTrackAdded', TTML_PARSED: 'ttmlParsed',
        TTML_TO_PARSE: 'ttmlToParse', CAPTION_RENDERED: 'captionRendered', CAPTION_CONTAINER_RESIZE: 'captionContainerResize',
        CAN_PLAY: 'canPlay', PLAYBACK_ENDED: 'playbackEnded', PLAYBACK_ERROR: 'playbackError',
        PLAYBACK_NOT_ALLOWED: 'playbackNotAllowed', PLAYBACK_METADATA_LOADED: 'playbackMetaDataLoaded',
        PLAYBACK_PAUSED: 'playbackPaused', PLAYBACK_PLAYING: 'playbackPlaying', PLAYBACK_PROGRESS: 'playbackProgress',
        PLAYBACK_RATE_CHANGED: 'playbackRateChanged', PLAYBACK_SEEKED: 'playbackSeeked', PLAYBACK_SEEKING: 'playbackSeeking',
        PLAYBACK_SEEK_ASKED: 'playbackSeekAsked', PLAYBACK_STALLED: 'playbackStalled', PLAYBACK_STARTED: 'playbackStarted',
        PLAYBACK_TIME_UPDATED: 'playbackTimeUpdated', PLAYBACK_WAITING: 'playbackWaiting',
        MANIFEST_VALIDITY_CHANGED: 'manifestValidityChanged', EVENT_MODE_ON_START: 'eventModeOnStart',
        EVENT_MODE_ON_RECEIVE: 'eventModeOnReceive'
    };

    // events of the <video> and what dash.js calls them; canPlay comes
    // before the start already (see open())
    var FROM_VIDEO = {
        ended: EVENTS.PLAYBACK_ENDED, loadedmetadata: EVENTS.PLAYBACK_METADATA_LOADED, pause: EVENTS.PLAYBACK_PAUSED,
        play: EVENTS.PLAYBACK_STARTED, playing: EVENTS.PLAYBACK_PLAYING, ratechange: EVENTS.PLAYBACK_RATE_CHANGED,
        seeked: EVENTS.PLAYBACK_SEEKED, seeking: EVENTS.PLAYBACK_SEEKING, timeupdate: EVENTS.PLAYBACK_TIME_UPDATED,
        waiting: EVENTS.PLAYBACK_WAITING, error: EVENTS.PLAYBACK_ERROR
    };

    // the methods without a meaning here
    var NOTHING = ('extend preload attachVttRenderingDiv attachTTMLRenderingDiv attachProtectionController setProtectionData ' +
        'displayCaptionsOnTop enableText enableForcedTextStreaming setTextTrack setTextDefaultLanguage setTextDefaultEnabled ' +
        'setQualityFor setRepresentationForTypeById setRepresentationForTypeByIndex setInitialMediaSettingsFor setCurrentTrack ' +
        'setTrackSwitchModeFor setSelectionModeForInitialTrack updatePortalSize addABRCustomRule removeABRCustomRule ' +
        'removeAllABRCustomRule addUTCTimingSource removeUTCTimingSource clearDefaultUTCTimingSources ' +
        'restoreDefaultUTCTimingSources setXHRWithCredentialsForType registerLicenseRequestFilter registerLicenseResponseFilter ' +
        'unregisterLicenseRequestFilter unregisterLicenseResponseFilter registerCustomCapabilitiesFilter ' +
        'unregisterCustomCapabilitiesFilter addRequestInterceptor removeRequestInterceptor addResponseInterceptor ' +
        'removeResponseInterceptor provideThumbnail retrieveManifest refreshManifest triggerSteeringRequest setConfig').split(' ');
    var LISTS = ('getBitrateInfoListFor getTopBitrateInfoFor getRepresentationsByType getStreamsFromManifest getTracksFor ' +
        'getTracksForTypeFromManifest').split(' ');
    var NULLS = ('getActiveStream getCurrentTrackFor getInitialMediaSettingsFor getCurrentRepresentationForType ' +
        'getProtectionController getOfflineController getDashAdapter getDashMetrics getTTMLRenderingDiv getManifest').split(' ');

    function create() {
        var video = null, source = '', startTime = NaN, autoPlay = true;
        var opened = false, settings = {}, listeners = {}, timer = 0;

        function emit(type, event) {
            event = event || {};
            event.type = type;
            (listeners[type] || []).slice().forEach(function (l) {
                if (l.once)
                    player.off(type, l.fn, l.scope);
                try { l.fn.call(l.scope || player, event); } catch (e) { console.error(e); }
            });
        }

        function relay(e) {
            if (!opened)
                return;
            if (e.type === 'timeupdate') {
                emit(EVENTS.PLAYBACK_TIME_UPDATED, { time: player.time(), timeToEnd: player.duration() - player.time() });
            } else if (e.type === 'error') {
                var error = { code: 0, message: (video.error && video.error.message) || 'playback failed' };
                emit(EVENTS.PLAYBACK_ERROR, { error: error });
                emit(EVENTS.ERROR, { error: error });
            } else {
                emit(FROM_VIDEO[e.type], {});
            }
        }

        function release() {
            clearTimeout(timer);
            if (video && opened) {
                opened = false;
                video.removeAttribute('src');
                video.src = '';
            }
        }

        // with a view and a source: the manifest goes to the element. It
        // must not start by itself, the start position comes first.
        function open() {
            if (!video || !source)
                return;
            log('open ' + source + ' at ' + startTime + (autoPlay ? ', autoplay' : ''));
            var auto = video.autoplay;
            video.autoplay = false;
            video.src = source;
            video.autoplay = auto;
            if (startTime > 0)
                video.currentTime = startTime;
            opened = true;
            // later, as the real one: the page adds its listeners after this
            clearTimeout(timer);
            timer = setTimeout(function () {
                if (!opened)
                    return;
                emit(EVENTS.STREAM_INITIALIZED, { streamInfo: null, error: null });
                emit(EVENTS.CAN_PLAY);
                if (opened && autoPlay && video.paused)
                    video.play();
            }, 0);
        }

        function takeStart(t) {
            // "posix:<seconds>" is a time of day in a live stream
            t = typeof t === 'number' ? t : parseFloat(t);
            startTime = t > 0 && isFinite(t) ? t : NaN;
        }

        var player = {
            initialize: function (view, url, auto, start) {
                autoPlay = auto === undefined || auto === null ? true : !!auto;
                if (view)
                    player.attachView(view);
                if (url)
                    player.attachSource(url, start);
            },
            attachView: function (view) {
                if (view === video)
                    return;
                release();
                if (video)
                    Object.keys(FROM_VIDEO).forEach(function (t) { video.removeEventListener(t, relay); });
                video = view || null;
                if (video)
                    Object.keys(FROM_VIDEO).forEach(function (t) { video.addEventListener(t, relay); });
                open();
            },
            attachSource: function (url, start) {
                release();
                if (url && typeof url !== 'string') {
                    // a parsed manifest: its address is what the receiver needs
                    url = url.url || url.originalUrl || '';
                }
                source = url ? new URL(url, document.baseURI).href : '';
                takeStart(start);
                open();
            },
            isReady: function () { return !!source && !!video; },
            reset: function () { player.attachSource(null); player.attachView(null); },
            destroy: function () { player.reset(); listeners = {}; },

            on: function (type, fn, scope, options) {
                if (type && typeof fn === 'function')
                    (listeners[type] = listeners[type] || []).push({ fn: fn, scope: scope, once: !!(options && options.once) });
            },
            once: function (type, fn, scope) { player.on(type, fn, scope, { once: true }); },
            off: function (type, fn, scope) {
                listeners[type] = (listeners[type] || []).filter(function (l) { return l.fn !== fn || (scope && l.scope !== scope); });
            },
            trigger: emit,

            play: function () { if (video) video.play(); },
            pause: function () { if (video) video.pause(); },
            isPaused: function () { return !video || video.paused; },
            isSeeking: function () { return !!video && video.seeking; },
            isDynamic: function () { return !!video && video.duration === Infinity; },
            seek: function (t) { if (video && isFinite(t)) video.currentTime = t; },
            seekToOriginalLive: function () {},
            seekToPresentationTime: function (t) { player.seek(t); },
            time: function () { return video ? video.currentTime : 0; },
            duration: function () { return video ? video.duration : NaN; },
            timeAsUTC: function () { return player.time(); },
            durationAsUTC: function () { return player.duration(); },
            timeInDvrWindow: function () { return player.time(); },
            getDvrWindow: function () { return { start: 0, end: player.duration(), size: player.duration() }; },
            // a film has no window: applications tell a live stream by it
            getDVRWindowSize: function () { return player.isDynamic() ? 0 : Infinity; },
            getDVRSeekOffset: function (t) { return t; },
            getCurrentLiveLatency: function () { return NaN; },
            getTargetLiveDelay: function () { return NaN; },
            getBufferLength: function () { return 0; },
            getAverageThroughput: function () { return 0; },
            getAverageLatency: function () { return 0; },
            getQualityFor: function () { return 0; },
            getCurrentTextTrackIndex: function () { return -1; },
            isTextEnabled: function () { return false; },

            setPlaybackRate: function (r) { if (video) video.playbackRate = r; },
            getPlaybackRate: function () { return video ? video.playbackRate : 1; },
            setMute: function (m) { if (video) video.muted = m; },
            isMuted: function () { return !!video && video.muted; },
            setVolume: function (v) { if (video) video.volume = v; },
            getVolume: function () { return video ? video.volume : 1; },
            setAutoPlay: function (a) { autoPlay = !!a; },
            getAutoPlay: function () { return autoPlay; },

            getVideoElement: function () { return video; },
            getSource: function () { return source; },
            getSettings: function () { return settings; },
            updateSettings: function (s) { for (var k in s) settings[k] = s[k]; },
            resetSettings: function () { settings = {}; },
            getVersion: function () { return VERSION; },
            getDebug: function () { return { getLogger: function () { return console; }, setLogToBrowserConsole: function () {} }; },
            formatUTC: function (t) { return new Date(t * 1000).toLocaleTimeString(); },
            convertToTimeCode: function (t) {
                t = Math.max(0, Math.floor(t) || 0);
                function two(n) { return (n < 10 ? '0' : '') + n; }
                var h = Math.floor(t / 3600);
                return (h ? two(h) + ':' : '') + two(Math.floor(t / 60) % 60) + ':' + two(t % 60);
            }
        };
        NOTHING.forEach(function (n) { player[n] = function () {}; });
        LISTS.forEach(function (n) { player[n] = function () { return []; }; });
        NULLS.forEach(function (n) { player[n] = function () { return null; }; });
        return player;
    }

    var VERSION = '4.7.4';
    function MediaPlayer() {
        return { create: create };
    }
    MediaPlayer.events = EVENTS;
    MediaPlayer.errors = {};

    // The library itself does "dashjs = window.dashjs || {}" and puts its
    // parts in there: those here stay (a setter that does nothing; a plain
    // read-only property would end its script in strict mode), others are
    // added.
    function keep(object, name, value) {
        Object.defineProperty(object, name, {
            configurable: false,
            enumerable: true,
            get: function () { return value; },
            set: function () { log(name + ' of the page left out'); }
        });
    }
    var dashjs = {};
    keep(dashjs, 'MediaPlayer', MediaPlayer);
    keep(dashjs, 'Version', VERSION);
    keep(dashjs, 'supportsMediaSource', function () { return true; });
    dashjs.Debug = { LOG_LEVEL_NONE: 0, LOG_LEVEL_FATAL: 1, LOG_LEVEL_ERROR: 2, LOG_LEVEL_WARNING: 3, LOG_LEVEL_INFO: 4, LOG_LEVEL_DEBUG: 5 };
    // <video data-dashjs-player> of a page
    dashjs.MediaPlayerFactory = {
        create: function (video, url) {
            var p = create();
            var src = video && video.querySelector('source[type="application/dash+xml"]');
            p.initialize(video, url || (src ? src.src : video && video.getAttribute('src')), !!(video && video.autoplay));
            return p;
        },
        createAll: function () { return []; }
    };
    keep(window, 'dashjs', dashjs);
})();
