/******/ (function(modules) { // webpackBootstrap
/******/ 	// The module cache
/******/ 	var installedModules = {};
/******/
/******/ 	// The require function
/******/ 	function __webpack_require__(moduleId) {
/******/
/******/ 		// Check if module is in cache
/******/ 		if(installedModules[moduleId]) {
/******/ 			return installedModules[moduleId].exports;
/******/ 		}
/******/ 		// Create a new module (and put it into the cache)
/******/ 		var module = installedModules[moduleId] = {
/******/ 			i: moduleId,
/******/ 			l: false,
/******/ 			exports: {}
/******/ 		};
/******/
/******/ 		// Execute the module function
/******/ 		modules[moduleId].call(module.exports, module, module.exports, __webpack_require__);
/******/
/******/ 		// Flag the module as loaded
/******/ 		module.l = true;
/******/
/******/ 		// Return the exports of the module
/******/ 		return module.exports;
/******/ 	}
/******/
/******/
/******/ 	// expose the modules object (__webpack_modules__)
/******/ 	__webpack_require__.m = modules;
/******/
/******/ 	// expose the module cache
/******/ 	__webpack_require__.c = installedModules;
/******/
/******/ 	// define getter function for harmony exports
/******/ 	__webpack_require__.d = function(exports, name, getter) {
/******/ 		if(!__webpack_require__.o(exports, name)) {
/******/ 			Object.defineProperty(exports, name, { enumerable: true, get: getter });
/******/ 		}
/******/ 	};
/******/
/******/ 	// define __esModule on exports
/******/ 	__webpack_require__.r = function(exports) {
/******/ 		if(typeof Symbol !== 'undefined' && Symbol.toStringTag) {
/******/ 			Object.defineProperty(exports, Symbol.toStringTag, { value: 'Module' });
/******/ 		}
/******/ 		Object.defineProperty(exports, '__esModule', { value: true });
/******/ 	};
/******/
/******/ 	// create a fake namespace object
/******/ 	// mode & 1: value is a module id, require it
/******/ 	// mode & 2: merge all properties of value into the ns
/******/ 	// mode & 4: return value when already ns object
/******/ 	// mode & 8|1: behave like require
/******/ 	__webpack_require__.t = function(value, mode) {
/******/ 		if(mode & 1) value = __webpack_require__(value);
/******/ 		if(mode & 8) return value;
/******/ 		if((mode & 4) && typeof value === 'object' && value && value.__esModule) return value;
/******/ 		var ns = Object.create(null);
/******/ 		__webpack_require__.r(ns);
/******/ 		Object.defineProperty(ns, 'default', { enumerable: true, value: value });
/******/ 		if(mode & 2 && typeof value != 'string') for(var key in value) __webpack_require__.d(ns, key, function(key) { return value[key]; }.bind(null, key));
/******/ 		return ns;
/******/ 	};
/******/
/******/ 	// getDefaultExport function for compatibility with non-harmony modules
/******/ 	__webpack_require__.n = function(module) {
/******/ 		var getter = module && module.__esModule ?
/******/ 			function getDefault() { return module['default']; } :
/******/ 			function getModuleExports() { return module; };
/******/ 		__webpack_require__.d(getter, 'a', getter);
/******/ 		return getter;
/******/ 	};
/******/
/******/ 	// Object.prototype.hasOwnProperty.call
/******/ 	__webpack_require__.o = function(object, property) { return Object.prototype.hasOwnProperty.call(object, property); };
/******/
/******/ 	// __webpack_public_path__
/******/ 	__webpack_require__.p = "";
/******/
/******/
/******/ 	// Load entry module and return exports
/******/ 	return __webpack_require__(__webpack_require__.s = "./src/js/hbbtv-polyfill/index.js");
/******/ })
/************************************************************************/
/******/ ({

/***/ "./node_modules/dashjs/build/es5/index.js":
/*!*** dash.js left out (js/strip-dashjs.py) ***!*/
/***/ (function(module, exports) {

module.exports = {};

/***/ }),

/***/ "./src/js/hbbtv-polyfill/a-v-control-embedded-object.js":
/*!**************************************************************!*\
  !*** ./src/js/hbbtv-polyfill/a-v-control-embedded-object.js ***!
  \**************************************************************/
/*! exports provided: OipfAVControlMapper */
/***/ (function(module, __webpack_exports__, __webpack_require__) {

"use strict";
__webpack_require__.r(__webpack_exports__);
/* harmony export (binding) */ __webpack_require__.d(__webpack_exports__, "OipfAVControlMapper", function() { return OipfAVControlMapper; });
/* harmony import */ var dashjs__WEBPACK_IMPORTED_MODULE_0__ = __webpack_require__(/*! dashjs */ "./node_modules/dashjs/build/es5/index.js");
/* harmony import */ var dashjs__WEBPACK_IMPORTED_MODULE_0___default = /*#__PURE__*/__webpack_require__.n(dashjs__WEBPACK_IMPORTED_MODULE_0__);
/**
 * OIPF 
 * Release 1 Specification
 * Volume 5 - Declarative Application Environment 
 * 7.14.1 The CEA 2014 A/V Control embedded object
 */

// import dashjs file --> we want it sync so don't pull from cdn ->  downside is we need a copy in repo TODO: fetch latest in build process


const PLAY_STATES = {
    stopped: 0,
    playing: 1,
    paused: 2,
    connecting: 3,
    buffering: 4,
    finished: 5,
    error: 6,
};

function scanChildrenForPlayer(items) {
    Array.from(items).forEach(function (item) {
        if ('VIDEO' === item.tagName) {
            player = item;
        } else if (item.children) {
            scanChildrenForPlayer(item.children);
        }
    });
}

class OipfAVControlMapper {

    /**
     * object tag with media type
     * @param {*} node 
     */
    constructor(node, isDashVideo) {
        this.avControlObject = node;
        this.avControlObject.playState = 0; // stopped
        this.isDashVideo = isDashVideo;

        // no data attribute, or an empty one (data = "" of an application that
        // lets go of its player): nothing to play. The property would be the
        // address of the page then. Nor the address set below, which comes along
        // when an application copies its objects as text (innerHTML).
        this.sourceOfObject = () => {
            const data = this.avControlObject.getAttribute('data') ? this.avControlObject.data : '';
            return data.indexOf("http://google.com/400") === 0 ? '' : data;
        };
        const originalDataAttribute = this.sourceOfObject();
        // let video playback fail. Modern browsers don't support any handling of media events and methods on <object type="" data=""> tags
        // setting data to unknown url will cause a GET 40x.. found no better solution yet to disable playback
        if (originalDataAttribute) {
            this.avControlObject.data = "http://google.com/400";
        }
        this.videoElement = document.createElement('video'); // setup artificial video tag
        this.videoElement.setAttribute('id', 'hbbtv-polyfill-video-player');
        this.videoElement.setAttribute('autoplay', ''); // setting src will start the video and send an event
        this.videoElement.setAttribute('style', 'top:0px; left:0px; width:100%; height:100%;');

        // interval to simulate rewind functionality
        this.rewindInterval;

        this.dashPlayer;
        // user dash.js to init player
        // with native playback the receiver plays the MPD itself
        if (this.isDashVideo && !window.HBBTV_NATIVE_VIDEO && dashjs__WEBPACK_IMPORTED_MODULE_0__["MediaPlayer"]) {
            this.dashPlayer = Object(dashjs__WEBPACK_IMPORTED_MODULE_0__["MediaPlayer"])().create();
            this.dashPlayer.initialize(this.videoElement, originalDataAttribute, true);
        } else if (originalDataAttribute) {
            this.videoElement.src = originalDataAttribute; // copy object data url to html5 video tag src attribute ...
        }

        this.mapAvControlToHtml5Video();
        this.watchAvControlObjectMutations(this.avControlObject);
        this.registerEmbeddedVideoPlayerEvents(this.avControlObject, this.videoElement);
        this.avControlObject.appendChild(this.videoElement);
        this.avControlObject.playTime = this.videoElement.duration * 1000;
        // ANSI CTA-2014-B - 5.7.1.f - 5
        this.avControlObject.error = -1;
    }

    mapAvControlToHtml5Video() {
        clearInterval(this.rewindInterval);
        // ANSI CTA-2014-B
        // 5.7.1.f
        this.avControlObject.play = (speed) => { // number 
            if (speed === 0) {
                setTimeout(() => {
                    this.videoElement.pause();
                    this.avControlObject.speed = 0;
                }, 0);
            }
            else if (speed > 0) {
                // delay play as some code may made some initializations beforehand in same event loop
                setTimeout(() => {
                    this.avControlObject.speed = speed;
                    this.videoElement.playbackRate = speed;
                    this.videoElement.play().catch((e) => {
                        console.error(e.message);
                        this.avControlObject.error = 5;
                        //  this.videoElement.dispatchEvent(new Event('error'));
                    });
                }, 0);
            }
            else if (speed < 0) {
                this.avControlObject.speed = speed;
                this.videoElement.playbackRate = 1.0;
                this.videoElement.play().catch((e) => {
                    console.error(e.message);
                    this.avControlObject.error = 5;
                    //  this.videoElement.dispatchEvent(new Event('error'));
                });
                this.rewindInterval = setInterval(() => {
                    if (this.videoElement.currentTime < 0.1) {
                        this.videoElement.currentTime = 0;
                        this.videoElement.pause();
                        this.avControlObject.speed = 0;
                        clearInterval(this.rewindInterval);
                    } else {
                        this.videoElement.currentTime = this.videoElement.currentTime -= 0.1;
                    }
                }, 100);
            }
            return true;
        };
        this.avControlObject.stop = () => {
            this.videoElement.pause();
            this.videoElement.currentTime = 0;
            this.avControlObject.playState = 0;
            this.avControlObject.playPosition = 0;
            this.avControlObject.speed = 0;
            return true;
        };
        this.avControlObject.seek = (posInMs) => {
            // need seconds HTMLMediaElement.currentTime
            this.videoElement.currentTime = posInMs / 1000;
            this.avControlObject.playPosition = posInMs;
            return true;

        };
    }
    watchAvControlObjectMutations(avControlObject) {

        // if url of control object changed - change url of video object
        const handleDataChanged = (event) => { // MutationRecord
            if (event.attributeName === "data" && event.target === this.avControlObject) {
                if (!this.avControlObject.getAttribute('data')) {
                    this.videoElement.src = "";
                    this.avControlObject.playState = 0;
                } else if (this.sourceOfObject()) { // prevent infinite data change loop
                    this.videoElement.src = this.avControlObject.data;
                    // let video playback fail. Modern browsers don't support any handling of media events and methods on <object type="" data=""> tags
                    // setting data to unknown url will cause a GET 40x.. found no better soluttion yet to disable playback
                    this.avControlObject.data = "http://google.com/400";
                    this.videoElement.load();
                }
            }
        };
        const handleMutation = (mutationList, mutationObserver) => {
            mutationList.forEach((mutation) => {
                //console.log("Typechange", mutation);
                switch (mutation.type) {
                    case 'childList':
                        break;
                    case 'attributes':
                        handleDataChanged(mutation);
                        /* An attribute value changed on the element in
                           mutation.target; the attribute name is in,.,  
                           mutation.attributeName and its previous value is in
                           mutation.oldValue */
                        break;
                }
            });
        };

        const mutationObserver = new MutationObserver(handleMutation);
        mutationObserver.observe(avControlObject, {
            'subtree': true,
            'childList': true,
            'attributes': true,
            'characterData': true,
            'attributeFilte': ["type"]
        });

    }

    /**
     * Method mapping the internal embbeded player events to the defined object one.
     * @param {object} objectElement A reference on the object tag.
     * @param {=object} optionHtmlPlayer A reference on the embedded html player video tag.
     */
    registerEmbeddedVideoPlayerEvents(objectElement, optionHtmlPlayer) {
        var embbededDocument = objectElement.contentDocument;
        window.HBBTV_POLYFILL_DEBUG && console.log('hbbtv-polyfill: registerEmbeddedVideoPlayerEvents doc=', embbededDocument);
        // objectElement.onreadystatechange = function() {
        //   console.log("onreadystatechange state=", objectElement.readyState)
        // };

        if (optionHtmlPlayer) {
            this.registerVideoPlayerEvents(objectElement, optionHtmlPlayer); // same events for HTML5 video tag
            return;
        }
        setTimeout(function () {
            var embbededDocument = document.getElementById(objectElement.id);
            embbededDocument = embbededDocument && embbededDocument.contentDocument ? embbededDocument.contentDocument : null;
            window.HBBTV_POLYFILL_DEBUG && console.log('hbbtv-polyfill: doc=', embbededDocument);
            if (embbededDocument) {
                var items = embbededDocument.body.children, player;

                scanChildrenForPlayer(items);
                window.HBBTV_POLYFILL_DEBUG && console.log('hbbtv-polyfill: PLAYER:', player);
                if (player) {
                    //clearInterval(watchDogvideoElement);
                    this.registerVideoPlayerEvents(objectElement, player); // same events for HTML5 video tag
                    if (typeof player.getAttribute('autoplay') !== 'undefined') {
                        objectElement.playState = PLAY_STATES.playing;
                        if (objectElement.onPlayStateChange) {
                            objectElement.onPlayStateChange(objectElement.playState);
                        } else {
                            window.HBBTV_POLYFILL_DEBUG && console.log('hbbtv-polyfill: dispatchEvent PlayStateChange', objectElement.playState);
                            var playerEvent = new Event('PlayStateChange');
                            playerEvent.state = objectElement.playState;
                            objectElement.dispatchEvent(playerEvent);
                        }
                    }
                }
            }
        }, 200); // fixme: delay as inner document is not created so quickly by the browser or can take time to start ...
    }

    /**
     * Method mapping the HTML5 player events to the defined object one.
     * @param {object} objectElement A reference on the object tag.
     * @param {object} videoElement A reference on the HTML5 player video tag
     */
    registerVideoPlayerEvents(objectElement, videoElement) {
        videoElement && videoElement.addEventListener && videoElement.addEventListener('playing', function () {
            window.HBBTV_POLYFILL_DEBUG && console.log('hbbtv-polyfill: )))))) play');
            objectElement.playState = PLAY_STATES.playing;
            if (objectElement.onPlayStateChange) {
                objectElement.onPlayStateChange(objectElement.playState);
            } else {
                window.HBBTV_POLYFILL_DEBUG && console.log('hbbtv-polyfill: dispatchEvent PlayStateChange', objectElement.playState);
                var playerEvent = new Event('PlayStateChange');
                playerEvent.state = objectElement.playState;
                objectElement.dispatchEvent(playerEvent);
            }
        }, false);

        videoElement && videoElement.addEventListener && videoElement.addEventListener('pause', function () {
            window.HBBTV_POLYFILL_DEBUG && console.log('hbbtv-polyfill: pause');
            // ANSI CTA-2014-B
            // 5.7.1.f1 
            // bullet 2)
            objectElement.playState = PLAY_STATES.paused;
            if (objectElement.onPlayStateChange) {
                objectElement.onPlayStateChange(objectElement.playState);
            } else {
                window.HBBTV_POLYFILL_DEBUG && console.log('hbbtv-polyfill: dispatchEvent PlayStateChange', objectElement.playState);
                var playerEvent = new Event('PlayStateChange');
                playerEvent.state = objectElement.playState;
                objectElement.dispatchEvent(playerEvent);
            }
        }, false);

        videoElement && videoElement.addEventListener && videoElement.addEventListener('ended', function () {
            window.HBBTV_POLYFILL_DEBUG && console.log('hbbtv-polyfill: ended');
            objectElement.playState = 5;
            if (objectElement.onPlayStateChange) {
                objectElement.onPlayStateChange(objectElement.playState);
            } else {
                window.HBBTV_POLYFILL_DEBUG && console.log('hbbtv-polyfill: dispatchEvent PlayStateChange', objectElement.playState);
                var playerEvent = new Event('PlayStateChange');
                playerEvent.state = objectElement.playState;
                objectElement.dispatchEvent(playerEvent);
            }
        }, false);

        videoElement && videoElement.addEventListener && videoElement.addEventListener('error', function (e) {
            window.HBBTV_POLYFILL_DEBUG && console.log('hbbtv-polyfill: error', e.message, e);
            objectElement.playState = PLAY_STATES.error;
            // ANSI CTA-2014-B - 5.7.1.f1 - 5: set before the application is told
            objectElement.error = 0; // 0 - A/V format not supported
            if (objectElement.onPlayStateChange) {
                objectElement.onPlayStateChange(objectElement.playState);
            } else {
                window.HBBTV_POLYFILL_DEBUG && console.log('hbbtv-polyfill: dispatchEvent PlayStateChange', objectElement.playState);
                var playerEvent = new Event('PlayStateChange');
                playerEvent.state = objectElement.playState;
                objectElement.dispatchEvent(playerEvent);
            }
        }, false);

        videoElement && videoElement.addEventListener && videoElement.addEventListener('durationchange', () => {
            objectElement.duration = videoElement.duration;
        }, false);
        videoElement && videoElement.addEventListener && videoElement.addEventListener('timeupdate', function () {
            window.HBBTV_POLYFILL_DEBUG && console.log('hbbtv-polyfill: timeupdate');
            var pos = Math.floor(videoElement.currentTime * 1000);
            objectElement.playPostion = pos;
            //objectElement.currentTime = videoElement.currentTime;
            if (objectElement.PlayPositionChanged) {
                objectElement.PlayPositionChanged(pos);
            }
            objectElement.playPosition = pos;
            window.HBBTV_POLYFILL_DEBUG && console.log('hbbtv-polyfill: dispatchEvent PlayPositionChanged', pos);
            var playerEvent = new Event('PlayPositionChanged');
            playerEvent.position = pos;
            objectElement.dispatchEvent(playerEvent);
        }, false);

        videoElement && videoElement.addEventListener && videoElement.addEventListener('ratechange', function () {
            window.HBBTV_POLYFILL_DEBUG && console.log('ratechange');
            var playSpeed = videoElement.playbackRate;

            window.HBBTV_POLYFILL_DEBUG && console.log('hbbtv-polyfill: dispatchEvent PlaySpeedChanged', playSpeed);
            var playerEvent = new Event('PlaySpeedChanged');
            playerEvent.speed = playSpeed;
            objectElement.dispatchEvent(playerEvent);

        }, false);

        videoElement && videoElement.addEventListener && videoElement.addEventListener('seeked', function () {
            window.HBBTV_POLYFILL_DEBUG && console.log('hbbtv-polyfill: seeked');
            var pos = Math.floor(videoElement.currentTime * 1000);
            if (objectElement.onPlayPositionChanged) {
                objectElement.playPosition = pos;
                objectElement.PlayPositionChanged(pos);
            } else {
                window.HBBTV_POLYFILL_DEBUG && console.log('hbbtv-polyfill: dispatchEvent PlayPositionChanged', pos);
                var playerEvent = new Event('PlayPositionChanged');
                playerEvent.position = pos;
                objectElement.dispatchEvent(playerEvent);
            }
        }, false);

        videoElement && videoElement.addEventListener && videoElement.addEventListener('durationchange', function () {
            window.HBBTV_POLYFILL_DEBUG && console.log('hbbtv-polyfill: durationchanged');
            objectElement.playTime = videoElement.duration * 1000;
        }, false);
    }
}



/***/ }),

/***/ "./src/js/hbbtv-polyfill/hbb-video-handler.js":
/*!****************************************************!*\
  !*** ./src/js/hbbtv-polyfill/hbb-video-handler.js ***!
  \****************************************************/
/*! exports provided: VideoHandler */
/***/ (function(module, __webpack_exports__, __webpack_require__) {

"use strict";
__webpack_require__.r(__webpack_exports__);
/* harmony export (binding) */ __webpack_require__.d(__webpack_exports__, "VideoHandler", function() { return VideoHandler; });
/* harmony import */ var _video_broadcast_embedded_object__WEBPACK_IMPORTED_MODULE_0__ = __webpack_require__(/*! ./video-broadcast-embedded-object */ "./src/js/hbbtv-polyfill/video-broadcast-embedded-object.js");
/* harmony import */ var _a_v_control_embedded_object__WEBPACK_IMPORTED_MODULE_1__ = __webpack_require__(/*! ./a-v-control-embedded-object */ "./src/js/hbbtv-polyfill/a-v-control-embedded-object.js");



// The methods and properties an <object> has by its type. It gets them when the
// page has been parsed or when it is added to it; an application that uses its
// object before that (in a script of the page, or right after creating it) gets
// them with the first access.
const OBJECT_MEMBERS = [
    // application/oipfApplicationManager, oipfConfiguration, oipfCapabilities
    'getOwnerApplication', 'configuration', 'localSystem', 'getText', 'setText', 'xmlCapabilities', 'hasCapability',
    'extraSDVideoDecodes', 'extraHDVideoDecodes',
    // video/broadcast
    'bindToCurrentChannel', 'createChannelObject', 'setChannel', 'prevChannel', 'nextChannel', 'release',
    'currentChannel', 'getChannelConfig', 'programmes', 'getComponents', 'getCurrentActiveComponents',
    'selectComponent', 'unselectComponent', 'setFullScreen', 'addStreamEventListener', 'removeStreamEventListener',
    // A/V control
    'play', 'stop', 'seek', 'playState', 'playPosition', 'playTime', 'speed', 'error'
];
const equipped = new WeakMap(); // object -> the type it was equipped for

function mixin(source, target) {
    for (var prop in source) {
        if (source.hasOwnProperty(prop)) {
            target[prop] = source[prop];
        }
    }
}

function equipObject(node) {
    if (!(node instanceof HTMLObjectElement)) {
        return;
    }
    const mimeType = (node.getAttribute('type') || '').toLowerCase(); // ensure lower case string comparison
    if (!mimeType || equipped.get(node) === mimeType) {
        return;
    }
    equipped.set(node, mimeType);

    if (mimeType === 'application/oipfapplicationmanager') {
        mixin(window.oipfApplicationManager, node);
    } else if (mimeType === 'application/oipfconfiguration') {
        mixin(window.oipfConfiguration, node);
    } else if (mimeType === 'application/oipfcapabilities') {
        mixin(window.oipfCapabilities, node);
    } else if (mimeType.lastIndexOf('video/broadcast', 0) === 0) {
        window.HBBTV_POLYFILL_DEBUG && console.log('hbbtv-polyfill: BROADCAST VIDEO PLAYER ...');
        new _video_broadcast_embedded_object__WEBPACK_IMPORTED_MODULE_0__["OipfVideoBroadcastMapper"](node);
    } else if (mimeType.lastIndexOf('video/mpeg4', 0) === 0 ||
        mimeType.lastIndexOf('video/mp4', 0) === 0 ||  // h.264 video
        mimeType.lastIndexOf('audio/mp4', 0) === 0 ||  // aac audio
        mimeType.lastIndexOf('audio/mpeg', 0) === 0) { // mp3 audio
        window.HBBTV_POLYFILL_DEBUG && console.log('hbbtv-polyfill: BROADBAND VIDEO PLAYER ...');
        new _a_v_control_embedded_object__WEBPACK_IMPORTED_MODULE_1__["OipfAVControlMapper"](node);
    } else if (mimeType.lastIndexOf('application/dash+xml', 0) === 0) { // setup mpeg dash player
        window.HBBTV_POLYFILL_DEBUG && console.log('hbbtv-polyfill: DASH VIDEO PLAYER ...');
        new _a_v_control_embedded_object__WEBPACK_IMPORTED_MODULE_1__["OipfAVControlMapper"](node, true);
    }
}

OBJECT_MEMBERS.forEach((name) => {
    Object.defineProperty(HTMLObjectElement.prototype, name, {
        configurable: true,
        enumerable: false,
        get: function () {
            equipObject(this);
            const own = Object.getOwnPropertyDescriptor(this, name);
            if (own) {
                return own.get ? own.get.call(this) : own.value;
            }
            // every <object> has a play()
            return name === 'play' ? () => { } : undefined;
        },
        set: function (value) {
            Object.defineProperty(this, name, { value: value, writable: true, enumerable: true, configurable: true });
        }
    });
});

class VideoHandler {
    constructor() {
        this.mutationObserver = undefined;
    }

    initialize() {
        // go through all existing objects and check if we need to inject the video player emulation
        this.equipObjects(document);
        this.watchAndHandleVideoObjectMutations();
    }

    equipObjects(root) {
        if (root.querySelectorAll) { // no text or comment
            equipObject(root);
            root.querySelectorAll('object').forEach(equipObject);
        }
    }

    watchAndHandleVideoObjectMutations() {

        /**
         * Detect if a new video/broadcast element or other video has been added
         * @param {*} mutation 
         */
        const handleChildAddedRemoved = (mutation) => {
            if (mutation.addedNodes.length > 0) {
                mutation.addedNodes.forEach((node) => {
                    this.equipObjects(node);
                });
            } else if (mutation.removedNodes.length > 0) {
                // TODO: handle object removal
            }
        };

        const handleMutation = (mutationList) => {
            mutationList.forEach((mutation) => {
                switch (mutation.type) {
                    case 'childList':
                        handleChildAddedRemoved(mutation);
                        break;
                    case 'attributes':
                        /* An attribute value changed on the element in
                           mutation.target; the attribute name is in
                           mutation.attributeName and its previous value is in
                           mutation.oldValue */
                        equipObject(mutation.target);
                        break;
                }
            });
        };

        /*
           MutationObserver disabled to prevent all events, to be able to catch the video url.
        */
        this.mutationObserver = new MutationObserver(handleMutation);
        this.mutationObserver.observe(document.body, {
            'subtree': true,
            'childList': true,
            'attributes': true,
            'characterData': true,
            'attributeFilter': ["type"]
        });
    }
}


/***/ }),

/***/ "./src/js/hbbtv-polyfill/hbbtv.js":
/*!****************************************!*\
  !*** ./src/js/hbbtv-polyfill/hbbtv.js ***!
  \****************************************/
/*! exports provided: hbbtvFn */
/***/ (function(module, __webpack_exports__, __webpack_require__) {

"use strict";
__webpack_require__.r(__webpack_exports__);
/* harmony export (binding) */ __webpack_require__.d(__webpack_exports__, "hbbtvFn", function() { return hbbtvFn; });
/*******************************************************************************

    HybridTvViewer - a browser extension to open HbbTV,CE-HTML,BML,OHTV webpages
    instead of downloading them. A mere simulator is also provided.

    Copyright (C) 2015 Karl Rousseau

    MIT License:
    Permission is hereby granted, free of charge, to any person obtaining
    a copy of this software and associated documentation files (the "Software"),
    to deal in the Software without restriction, including without limitation
    the rights to use, copy, modify, merge, publish, distribute, sublicense,
    and/or sell copies of the Software, and to permit persons to whom the
    Software is furnished to do so, subject to the following conditions:

    The above copyright notice and this permission notice shall be
    included in all copies or substantial portions of the Software.

    THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND,
    EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES
    OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND
    NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT
    HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY,
    WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
    FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR
    OTHER DEALINGS IN THE SOFTWARE.

    See the MIT License for more details: http://opensource.org/licenses/MIT

    HomePage: https://github.com/karl-rousseau/HybridTvViewer
*/
/** global Application, oipfObjectFactory, oipfApplicationManager, oipfConfiguration, oipfCapabilities */

const hbbtvFn = function () {
    window.oipf = window.oipf || {};

    // 7.1 Object factory API ------------------------------------------------------

    window.oipfObjectFactory = window.oipfObjectFactory || {};

    window.oipfObjectFactory.isObjectSupported = function (mimeType) {
        window.HBBTV_POLYFILL_DEBUG && console.log('hbbtv-polyfill: isObjectSupported(' + mimeType + ') ...');
        return mimeType === 'video/broadcast' ||
            mimeType === 'video/mpeg' ||
            mimeType === 'application/oipfApplicationManager' ||
            mimeType === 'application/oipfCapabilities' ||
            mimeType === 'application/oipfConfiguration' ||
            mimeType === 'application/oipfDrmAgent' ||
            mimeType === 'application/oipfParentalControlManager' ||
            mimeType === 'application/oipfSearchManager';
    };
    window.oipfObjectFactory.createVideoBroadcastObject = function () {
        window.HBBTV_POLYFILL_DEBUG && console.log('hbbtv-polyfill: createVideoBroadcastObject() ...');
        return class VideoBroadcastObject {
            bindToCurrentChannel() { }
            setChannel() { }
            onblur(evt) { }
            onfocus(evt) { }
            addEventListener(eventName, callback, useCapture) { window.HBBTV_POLYFILL_DEBUG && console.log('hbbtv-polyfill: createVideoBroadcastObject / addEventListener'); }
            removeEventListener(eventName, callback, useCapture) { window.HBBTV_POLYFILL_DEBUG && console.log('hbbtv-polyfill: createVideoBroadcastObject / addEventListener'); }
            onPlayStateChange(evt) { }
            onPlaySpeedChanged(evt) { }
            onPlaySpeedsArrayChanged(evt) { }
            onPlayPositionChanged(evt) { }
            onFullScreenChange(evt) { }
            onParentalRatingChange(evt) { }
            onParentalRatingError(evt) { }
            onDRMRightsError(evt) { }
        };
    };
    window.oipfObjectFactory.createVideoMpegObject = function () {
        window.HBBTV_POLYFILL_DEBUG && console.log('hbbtv-polyfill: createVideoMpegObject() ...');
        return class VideoMpegObject {
            onblur(evt) { }
            onfocus(evt) { }
            addEventListener(eventName, callback, useCapture) { window.HBBTV_POLYFILL_DEBUG && console.log('hbbtv-polyfill: createVideoBroadcastObject / addEventListener'); }
            removeEventListener(eventName, callback, useCapture) { window.HBBTV_POLYFILL_DEBUG && console.log('hbbtv-polyfill: createVideoBroadcastObject / addEventListener'); }
            onPlayStateChange(evt) { }
            onPlaySpeedChanged(evt) { }
            onPlaySpeedsArrayChanged(evt) { }
            onPlayPositionChanged(evt) { }
            onFullScreenChange(evt) { }
            onParentalRatingChange(evt) { }
            onParentalRatingError(evt) { }
            onDRMRightsError(evt) { }
        };
        //return new VideoMpegObject();
    };
    window.oipfObjectFactory.onLowMemory = function () {
        // FIXME: see when we can generate this event (maybe inside the Web Inspector panel)
    };

    // 7.2.1  The application/oipfApplicationManager embedded object ---------------

    window.oipfApplicationManager = window.oipfApplicationManager || {};
    Object.defineProperties(window.Document.prototype, {
        '_application': {
            value: undefined,
            writable: true,
            enumerable: false
        }
    });

    window.oipfApplicationManager.onLowMemory = function () {
        // FIXME: see when we can generate this event
    };

    window.oipfApplicationManager.getOwnerApplication = function (document) {
        return window.Document._application || (window.Document._application = new window.Application(document));
    };



    // OIPF 7.2.2  The Application class ------------------------------------------------

    window.Application = {};

    function Application(doc) {
        this._document = doc;
    }
    Application.prototype.visible = undefined;
    Application.prototype.privateData = {};
    Application.prototype.privateData.keyset = {};
    var keyset = Application.prototype.privateData.keyset;
    keyset.RED = 0x1;
    keyset.GREEN = 0x2;
    keyset.YELLOW = 0x4;
    keyset.BLUE = 0x8;
    keyset.NAVIGATION = 0x10;
    keyset.VCR = 0x20;
    keyset.SCROLL = 0x40;
    keyset.INFO = 0x80;
    keyset.NUMERIC = 0x100;
    keyset.ALPHA = 0x200;
    keyset.OTHER = 0x400;
    keyset.value = null;
    keyset.setValue = function (value) {
        keyset.value = value;
        // add HBBTV_POLYFILL_NS namespace and count setValue calls
        window.HBBTV_POLYFILL_NS.keysetSetValueCount++;
    };
    Object.defineProperties(Application.prototype.privateData, {
        '_document': {
            value: null,
            writable: true,
            enumerable: false
        }
    });
    Object.defineProperties(Application.prototype.privateData, {
        'currentChannel': {
            enumerable: true,
            get: function currentChannel() {
                return window.HBBTV_POLYFILL_NS.currentChannel;
                // var currentCcid = window.oipf.getCurrentTVChannel().ccid; // FIXME: ccid is platform-dependent
                // return window.oipf.channelList.getChannel(currentCcid) || {};
            }
        }
    });
    Application.prototype.privateData.getFreeMem = function () {
        return ((window.performance && window.performance.memory.usedJSHeapSize) || 0);
    };

    Application.prototype.show = function () {
        if (this._document) {
            this._document.body.style.visibility = 'visible';
            return (this._visible = true);
        }
        return false;
    };

    Application.prototype.hide = function () {
        if (this._document) {
            this._document.body.style.visibility = 'hidden';
            this._visible = false;
            return true;
        }
        return false;
    };

    Application.prototype.createApplication = function (uri, createChild) {
        window.HBBTV_POLYFILL_DEBUG && console.log('hbbtv-polyfill: createApplication: ' + uri);

        // the browser opens it, also dvb://current.ait/<organisation>.<application>
        // (an application of the channel, src/hbbtv.c)
        try {
            window.webkit.messageHandlers.hbbtvApp.postMessage('open ' + new URL(uri, document.baseURI).href);
        } catch (e) {
            console.error('createApplication ' + uri + ': ' + e.message);
            return null;
        }
        return this;
    };

    Application.prototype.destroyApplication = function () {
        delete this._applicationUrl;
        // the browser quits, unless another application is on its way
        // (createApplication() before this)
        window.webkit.messageHandlers.hbbtvApp.postMessage('exit');
    };

    window.Application = Application;

    // 7.3.1  The application/oipfConfiguration embedded object --------------------
    window.oipfConfiguration = window.oipfConfiguration || {};

    oipfConfiguration.configuration = {};
    oipfConfiguration.configuration.preferredAudioLanguage = window.HBBTV_POLYFILL_NS.preferredLanguage || 'ENG';
    oipfConfiguration.configuration.preferredSubtitleLanguage = window.HBBTV_POLYFILL_NS.preferredLanguage || 'ENG,FRA';
    oipfConfiguration.configuration.preferredUILanguage = window.HBBTV_POLYFILL_NS.preferredLanguage || 'ENG,FRA';
    oipfConfiguration.configuration.countryId = window.HBBTV_POLYFILL_NS.preferredLanguage || 'ENG';
    //oipfConfiguration.configuration.regionId = 0;
    //oipfConfiguration.localSystem = {};
    oipfConfiguration.getText = function (key) {

    };
    oipfConfiguration.setText = function (key, value) {
    };

    // 7.15.3 The application/oipfCapabilities embedded object ---------------------
    window.oipfCapabilities = window.oipfCapabilities || {};
    var storedCapabilities = null;
    var currentCapabilities = storedCapabilities ||
        '<profilelist xmlns="urn:hbbtv:config:oitf:oitfCapabilities:2017-1" xmlns:xsi="http://www.w3.org/2001/XMLSchema-instance" xsi:schemaLocation="urn:hbbtv:config:oitf:oitfCapabilities:2017-1 hbbtv-capabilities-2020-1.xsd">' +
        '<ui_profile name="OITF_HD_UIPROF+DVB_S+TRICKMODE+META_SI+META_EIT+RTSP+AVCAD+DRM">' +
        '<ext>' +
        '<parentalcontrol schemes="dvb-si">true</parentalcontrol>' +
        '<clientMetadata type="dvb-si">true</clientMetadata>' +
        '<temporalClipping/>' +
        '<html5_media>true</html5_media>' +
        '<ta version="1.1.1" broadcastTimelineMonitoring="true" GOPIndependentSwitchToBroadcast="true">' +
        '<profile>urn:hbbtv:ta:profile:2019:1</profile>' +
        '<profile>urn:hbbtv:ta:profile:2019:2</profile>' +
        '</ta>' +
        '</ext>' +
        '<drm DRMSystemID="urn:dvb:casystemid:19219">TS MP4</drm>' +
        '<drm DRMSystemID="urn:dvb:casystemid:1664" protectionGateways="ci+">TS</drm>' +
        '</ui_profile>' +
        '<audio_profile name=\"MPEG1_L3\" type=\"audio/mpeg\"/>' +
        '<audio_profile name=\"HEAAC\" type=\"audio/mp4\"/>' +
        '<audio_profile name=\"MP4_HEAAC\" type=\"audio/mp4\" transport=\"dash\" sync_tl=\"dash_pr\"/>' +
        '<video_profile name=\"MP4_AVC_HD_25_HEAAC\" type=\"video/mp4\" transport=\"dash\" sync_tl=\"dash_pr\"/>' +
        '<video_profile name=\"MP4_AVC_SD_25_HEAAC_EBUTTD\" type=\"video/mp4\" transport=\"dash\" sync_tl=\"dash_pr\"/>' +
        '<video_profile name=\"MP4_AVC_HD_25_HEAAC_EBUTTD\" type=\"video/mp4\" transport=\"dash\" sync_tl=\"dash_pr\"/>' +
        '<video_profile name=\"TS_AVC_SD_25_HEAAC\" type=\"video/mpeg\" sync_tl=\"temi\"/>' +
        '<video_profile name=\"TS_AVC_HD_25_HEAAC\" type=\"video/mpeg\" sync_tl=\"temi\"/>' +
        '<video_profile name=\"MP4_AVC_SD_25_HEAAC\" type=\"video/mp4\"/>' +
        '<video_profile name=\"MP4_AVC_HD_25_HEAAC\" type=\"video/mp4\"/>' +
        '</profilelist>';
    var videoProfiles = currentCapabilities.split('video_profile');
    window.oipfCapabilities.xmlCapabilities = (new window.DOMParser()).parseFromString(currentCapabilities, 'text/xml');
    window.oipfCapabilities.extraSDVideoDecodes = videoProfiles.length > 1 ? videoProfiles.slice(1).join().split('_SD_').slice(1).length : 0;
    window.oipfCapabilities.extraHDVideoDecodes = videoProfiles.length > 1 ? videoProfiles.slice(1).join().split('_HD_').slice(1).length : 0;
    window.oipfCapabilities.hasCapability = function (capability) {
        return !!~new window.XMLSerializer().serializeToString(window.oipfCapabilities.xmlCapabilities).indexOf(capability.toString() || '??');
    };

    // 7.4.3 The application/oipfDownloadManager embedded object (+DL) -------------


    // 7.6.1 The application/oipfDrmAgent embedded object (+DRM and CI+) -----------


    // 7.9.1 The application/oipfParentalControlManager embedded object ------------


    // 7.10.1 The application/oipfRecordingScheduler embedded object (+PVR) --------


    // 7.12.1 The application/oipfSearchManager embedded object --------------------


    // 7.13.1 The video/broadcast embedded object ----------------------------------


    // 7.13.9 Extensions to video/broadcast for channel list -----------------------


    // 7.13.6 Extensions to video/broadcast for DRM rights errors ------------------


    // 7.13.21 Extensions to video/broadcast for synchronization -------------------


    // 7.16.2.4 DVB-SI extensions to Programme -------------------------------------


    // 7.16.5 Extensions for playback of selected media components -----------------
};


/***/ }),

/***/ "./src/js/hbbtv-polyfill/index.js":
/*!****************************************!*\
  !*** ./src/js/hbbtv-polyfill/index.js ***!
  \****************************************/
/*! no exports provided */
/***/ (function(module, __webpack_exports__, __webpack_require__) {

"use strict";
__webpack_require__.r(__webpack_exports__);
/* harmony import */ var _keyevent_init_js__WEBPACK_IMPORTED_MODULE_0__ = __webpack_require__(/*! ./keyevent-init.js */ "./src/js/hbbtv-polyfill/keyevent-init.js");
/* harmony import */ var _hbbtv_js__WEBPACK_IMPORTED_MODULE_1__ = __webpack_require__(/*! ./hbbtv.js */ "./src/js/hbbtv-polyfill/hbbtv.js");
/* harmony import */ var _hbb_video_handler_js__WEBPACK_IMPORTED_MODULE_2__ = __webpack_require__(/*! ./hbb-video-handler.js */ "./src/js/hbbtv-polyfill/hbb-video-handler.js");




function apiInit() {
    // global helper namespace to simplify testing
    window.HBBTV_POLYFILL_NS = window.HBBTV_POLYFILL_NS || {
    };
    window.HBBTV_POLYFILL_NS = {
        ...window.HBBTV_POLYFILL_NS, ...{
            keysetSetValueCount: 0,
            streamEventListeners: [],
        }
    };
    window.HBBTV_POLYFILL_NS.currentChannel = window.HBBTV_POLYFILL_NS.currentChannel || {
        'TYPE_TV': 12,
        'channelType': 12,
        'sid': 1,
        'onid': 1,
        'tsid': 1,
        'name': 'test',
        'ccid': 'ccid:dvbt.0',
        'dsd': ''
    };
    window.HBBTV_POLYFILL_NS.preferredLanguage = window.HBBTV_POLYFILL_NS.preferredLanguage || 'DEU';

    Object(_hbbtv_js__WEBPACK_IMPORTED_MODULE_1__["hbbtvFn"])();
}

function init() {
    window.HBBTV_POLYFILL_DEBUG && console.log("hbbtv-polyfill: load");

    // intercept XMLHttpRequest
    let cefOldXHROpen = window.XMLHttpRequest.prototype.open;
    window.XMLHttpRequest.prototype.open = function(method, url, async, user, password) {
        // do something with the method, url and etc.
        window.HBBTV_POLYFILL_DEBUG && console.log("XMLHttpRequest.method: " + method);
        window.HBBTV_POLYFILL_DEBUG && console.log("XMLHttpRequest.async: "  + async);
        window.HBBTV_POLYFILL_DEBUG && console.log("XMLHttpRequest.url: "    + url);

        url = window.cefXmlHttpRequestQuirk(url);

        window.HBBTV_POLYFILL_DEBUG && console.log("XMLHttpRequest.newurl: " + url);
        this.addEventListener('load', function() {
            // do something with the response text
            window.HBBTV_POLYFILL_DEBUG && console.log('XMLHttpRequest: url ' + url + ', load: ' + this.responseText);
        });

        // left out means asynchronous, but undefined would be synchronous
        return cefOldXHROpen.call(this, method, url, arguments.length < 3 ? true : async, user, password);
    }

    // set body position
    document.body.style.position = "absolute";
    document.body.style.width = "1280px";
    document.body.style.height = "720px";

    Object(_keyevent_init_js__WEBPACK_IMPORTED_MODULE_0__["keyEventInit"])();

    new _hbb_video_handler_js__WEBPACK_IMPORTED_MODULE_2__["VideoHandler"]().initialize();

    window.HBBTV_POLYFILL_DEBUG && console.log("hbbtv-polyfill: loaded");
}
// the key codes (KeyEvent.VK_*, VK_*) at once: applications read them while
// their scripts load and take codes of their own without them
Object(_keyevent_init_js__WEBPACK_IMPORTED_MODULE_0__["keyEventInit"])();
// likewise the OIPF objects: they are used by scripts of the page, too
apiInit();

if (!document.body) {
    document.addEventListener("DOMContentLoaded", init);
} else {
    init();
}


/***/ }),

/***/ "./src/js/hbbtv-polyfill/keyevent-init.js":
/*!************************************************!*\
  !*** ./src/js/hbbtv-polyfill/keyevent-init.js ***!
  \************************************************/
/*! exports provided: keyEventInit */
/***/ (function(module, __webpack_exports__, __webpack_require__) {

"use strict";
__webpack_require__.r(__webpack_exports__);
/* harmony export (binding) */ __webpack_require__.d(__webpack_exports__, "keyEventInit", function() { return keyEventInit; });
const keyEventInit = function () {
    // defining default global KeyEvent as defined in CEA-HTML 2014 specs
    window.KeyEvent = window.KeyEvent || {};
    window.KeyEvent.VK_ENTER = typeof window.KeyEvent.VK_ENTER !== "undefined" ? window.KeyEvent.VK_ENTER : 13;
    window.KeyEvent.VK_PAUSE = typeof window.KeyEvent.VK_PAUSE !== "undefined" ? window.KeyEvent.VK_PAUSE : 19;
    window.KeyEvent.VK_PAGE_UP = typeof window.KeyEvent.VK_PAGE_UP !== "undefined" ? window.KeyEvent.VK_PAGE_UP : 33;
    window.KeyEvent.VK_PAGE_DOWN = typeof window.KeyEvent.VK_PAGE_DOWN !== "undefined" ? window.KeyEvent.VK_PAGE_DOWN : 34;
    window.KeyEvent.VK_LEFT = typeof window.KeyEvent.VK_LEFT !== "undefined" ? window.KeyEvent.VK_LEFT : 37;
    window.KeyEvent.VK_UP = typeof window.KeyEvent.VK_UP !== "undefined" ? window.KeyEvent.VK_UP : 38;
    window.KeyEvent.VK_RIGHT = typeof window.KeyEvent.VK_RIGHT !== "undefined" ? window.KeyEvent.VK_RIGHT : 39;
    window.KeyEvent.VK_DOWN = typeof window.KeyEvent.VK_DOWN !== "undefined" ? window.KeyEvent.VK_DOWN : 40;
    window.KeyEvent.VK_0 = typeof window.KeyEvent.VK_0 !== "undefined" ? window.KeyEvent.VK_0 : 48;
    window.KeyEvent.VK_1 = typeof window.KeyEvent.VK_1 !== "undefined" ? window.KeyEvent.VK_1 : 49;
    window.KeyEvent.VK_2 = typeof window.KeyEvent.VK_2 !== "undefined" ? window.KeyEvent.VK_2 : 50;
    window.KeyEvent.VK_3 = typeof window.KeyEvent.VK_3 !== "undefined" ? window.KeyEvent.VK_3 : 51;
    window.KeyEvent.VK_4 = typeof window.KeyEvent.VK_4 !== "undefined" ? window.KeyEvent.VK_4 : 52;
    window.KeyEvent.VK_5 = typeof window.KeyEvent.VK_5 !== "undefined" ? window.KeyEvent.VK_5 : 53;
    window.KeyEvent.VK_6 = typeof window.KeyEvent.VK_6 !== "undefined" ? window.KeyEvent.VK_6 : 54;
    window.KeyEvent.VK_7 = typeof window.KeyEvent.VK_7 !== "undefined" ? window.KeyEvent.VK_7 : 55;
    window.KeyEvent.VK_8 = typeof window.KeyEvent.VK_8 !== "undefined" ? window.KeyEvent.VK_8 : 56;
    window.KeyEvent.VK_9 = typeof window.KeyEvent.VK_9 !== "undefined" ? window.KeyEvent.VK_9 : 57;
    window.KeyEvent.VK_RED = typeof window.KeyEvent.VK_RED !== "undefined" ? window.KeyEvent.VK_RED : 403;
    window.KeyEvent.VK_GREEN = typeof window.KeyEvent.VK_GREEN !== "undefined" ? window.KeyEvent.VK_GREEN : 404;
    window.KeyEvent.VK_YELLOW = typeof window.KeyEvent.VK_YELLOW !== "undefined" ? window.KeyEvent.VK_YELLOW : 405;
    window.KeyEvent.VK_BLUE = typeof window.KeyEvent.VK_BLUE !== "undefined" ? window.KeyEvent.VK_BLUE : 406;
    window.KeyEvent.VK_REWIND = typeof window.KeyEvent.VK_REWIND !== "undefined" ? window.KeyEvent.VK_REWIND : 412;
    window.KeyEvent.VK_STOP = typeof window.KeyEvent.VK_STOP !== "undefined" ? window.KeyEvent.VK_STOP : 413;
    window.KeyEvent.VK_PLAY = typeof window.KeyEvent.VK_PLAY !== "undefined" ? window.KeyEvent.VK_PLAY : 415;
    window.KeyEvent.VK_FAST_FWD = typeof window.KeyEvent.VK_FAST_FWD !== "undefined" ? window.KeyEvent.VK_FAST_FWD : 417;
    window.KeyEvent.VK_BACK = typeof window.KeyEvent.VK_BACK !== "undefined" ? window.KeyEvent.VK_BACK : 461;

    // patches for some CE-HTML apps ...
    window.VK_ENTER = typeof window.VK_ENTER !== "undefined" ? window.VK_ENTER : 13;
    window.VK_PAUSE = typeof window.VK_PAUSE !== "undefined" ? window.VK_PAUSE : 19;
    window.VK_PAGE_UP = typeof window.VK_PAGE_UP !== "undefined" ? window.VK_PAGE_UP : 33;
    window.VK_PAGE_DOWN = typeof window.VK_PAGE_DOWN !== "undefined" ? window.VK_PAGE_DOWN : 34;
    window.VK_LEFT = typeof window.VK_LEFT !== "undefined" ? window.VK_LEFT : 37;
    window.VK_UP = typeof window.VK_UP !== "undefined" ? window.VK_UP : 38;
    window.VK_RIGHT = typeof window.VK_RIGHT !== "undefined" ? window.VK_RIGHT : 39;
    window.VK_DOWN = typeof window.VK_DOWN !== "undefined" ? window.VK_DOWN : 40;
    window.VK_0 = typeof window.VK_0 !== "undefined" ? window.VK_0 : 48;
    window.VK_1 = typeof window.VK_1 !== "undefined" ? window.VK_1 : 49;
    window.VK_2 = typeof window.VK_2 !== "undefined" ? window.VK_2 : 50;
    window.VK_3 = typeof window.VK_3 !== "undefined" ? window.VK_3 : 51;
    window.VK_4 = typeof window.VK_4 !== "undefined" ? window.VK_4 : 52;
    window.VK_5 = typeof window.VK_5 !== "undefined" ? window.VK_5 : 53;
    window.VK_6 = typeof window.VK_6 !== "undefined" ? window.VK_6 : 54;
    window.VK_7 = typeof window.VK_7 !== "undefined" ? window.VK_7 : 55;
    window.VK_8 = typeof window.VK_8 !== "undefined" ? window.VK_8 : 56;
    window.VK_9 = typeof window.VK_9 !== "undefined" ? window.VK_9 : 57;
    window.VK_RED = typeof window.VK_RED !== "undefined" ? window.VK_RED : 403;
    window.VK_GREEN = typeof window.VK_GREEN !== "undefined" ? window.VK_GREEN : 404;
    window.VK_YELLOW = typeof window.VK_YELLOW !== "undefined" ? window.VK_YELLOW : 405;
    window.VK_BLUE = typeof window.VK_BLUE !== "undefined" ? window.VK_BLUE : 406;
    window.VK_REWIND = typeof window.VK_REWIND !== "undefined" ? window.VK_REWIND : 412;
    window.VK_STOP = typeof window.VK_STOP !== "undefined" ? window.VK_STOP : 413;
    window.VK_PLAY = typeof window.VK_PLAY !== "undefined" ? window.VK_PLAY : 415;
    window.VK_FAST_FWD = typeof window.VK_FAST_FWD !== "undefined" ? window.VK_FAST_FWD : 417;
    window.VK_BACK = typeof window.VK_BACK !== "undefined" ? window.VK_BACK : 461;
};


/***/ }),

/***/ "./src/js/hbbtv-polyfill/video-broadcast-embedded-object.js":
/*!******************************************************************!*\
  !*** ./src/js/hbbtv-polyfill/video-broadcast-embedded-object.js ***!
  \******************************************************************/
/*! exports provided: OipfVideoBroadcastMapper */
/***/ (function(module, __webpack_exports__, __webpack_require__) {

"use strict";
__webpack_require__.r(__webpack_exports__);
/* harmony export (binding) */ __webpack_require__.d(__webpack_exports__, "OipfVideoBroadcastMapper", function() { return OipfVideoBroadcastMapper; });
/**
 * OIPF 
 * Release 1 Specification
 * Volume 5 - Declarative Application Environment 
 * 7.13.1 The video/broadcast embedded object
 */

class OipfVideoBroadcastMapper {
    constructor(node) { // the vide/broadcast object tag
        window.HBBTV_POLYFILL_DEBUG && console.log('hbbtv-polyfill: Create video to oipf object mapper.');

        this.oipfPluginObject = node;
        this.videoTag = undefined;
        this.injectBroadcastVideoMethods(this.oipfPluginObject);
    }
    injectBroadcastVideoMethods(oipfPluginObject) {
        var isVideoPlayerAlreadyAdded = oipfPluginObject.children.length > 0;
        if (!isVideoPlayerAlreadyAdded) {
            this.videoTag = document.createElement('video');
            this.videoTag.setAttribute('id', 'hbbtv-polyfill-video-player');
            this.videoTag.setAttribute('autoplay', ''); // note: call to bindToCurrentChannel() or play() is doing it
            this.videoTag.setAttribute('loop', '');
            this.videoTag.setAttribute('style', 'top:0px; left:0px; width:100%; height:100%;');
            this.videoTag.src = "";
            oipfPluginObject.appendChild(this.videoTag);
            oipfPluginObject.playState = 2;
            window.HBBTV_POLYFILL_DEBUG &&  console.info('hbbtv-polyfill: BROADCAST VIDEO PLAYER ... ADDED');
        }

        // inject OIPF methods ...

        //injectBroadcastVideoMethods(oipfPluginObject);
        var currentChannel = window.HBBTV_POLYFILL_NS.currentChannel;
        oipfPluginObject.currentChannel = currentChannel;
        oipfPluginObject.createChannelObject = function () {
            window.HBBTV_POLYFILL_DEBUG && console.log('hbbtv-polyfill: BroadcastVideo createChannelObject() ...');
        };
        oipfPluginObject.bindToCurrentChannel = function () {
            window.HBBTV_POLYFILL_DEBUG && console.log('hbbtv-polyfill: BroadcastVideo bindToCurrentChannel() ...');
            var player = document.getElementById('hbbtv-polyfill-video-player');
            if (player) {
                player.onerror = function (e) {
                    window.HBBTV_POLYFILL_DEBUG && console.log("hbbtv-polyfill:", e);
                };
                window.HBBTV_POLYFILL_DEBUG && console.log("hbbtv-polyfill: now play");
                player.play().catch((e) => {
                    window.HBBTV_POLYFILL_DEBUG && console.log("hbbtv-polyfill:", e, e.message, player.src);
                });
                // TODO: If there is no channel currently being presented, the OITF SHALL dispatch an event to the onPlayStateChange listener(s) whereby the state parameter is given value 0 (“ unrealized ")
            }
            oipfPluginObject.playState = 2;
            return currentChannel;
        };

        // OIPF 7.13.1.3: the broadcast is no longer presented, the object stays
        // bound to the channel. The picture goes when the application plays
        // something of its own.
        oipfPluginObject.stop = function () {
            window.HBBTV_POLYFILL_DEBUG && console.log('hbbtv-polyfill: BroadcastVideo stop() ...');
            oipfPluginObject.playState = 3;
        };

        oipfPluginObject.setChannel = function () {
            window.HBBTV_POLYFILL_DEBUG && console.log('hbbtv-polyfill: BroadcastVideo setChannel() ...');
        };
        oipfPluginObject.prevChannel = function () {
            window.HBBTV_POLYFILL_DEBUG && console.log('hbbtv-polyfill: BroadcastVideo prevChannel() ...');
            return currentChannel;
        };
        oipfPluginObject.nextChannel = function () {
            window.HBBTV_POLYFILL_DEBUG && console.log('hbbtv-polyfill: BroadcastVideo nextChannel() ...');
            return currentChannel;
        };
        oipfPluginObject.release = function () {
            window.HBBTV_POLYFILL_DEBUG && console.log('hbbtv-polyfill: BroadcastVideo release() ...2');
            var player = document.getElementById('hbbtv-polyfill-video-player');
            if (player) {
                player.pause();
                player.parentNode.removeChild(player);
            }
        };
        function ChannelConfig() {
        }
        ChannelConfig.prototype.channelList = {};
        ChannelConfig.prototype.channelList._list = [];
        ChannelConfig.prototype.channelList._list.push(currentChannel);
        Object.defineProperties(ChannelConfig.prototype.channelList, {
            'length': {
                enumerable: true,
                get: function length() {
                    return window.oipf.ChannelConfig.channelList._list.length;
                }
            }
        });
        ChannelConfig.prototype.channelList.item = function (index) {
            return window.oipf.ChannelConfig.channelList._list[index];
        };
        ChannelConfig.prototype.channelList.getChannel = function (ccid) {
            var channels = window.oipf.ChannelConfig.channelList._list;
            for (var channelIdx in channels) {
                if (channels.hasOwnProperty(channelIdx)) {
                    var channel = channels[channelIdx];
                    if (ccid === channel.ccid) {
                        return channel;
                    }
                }
            }
            return null;
        };
        ChannelConfig.prototype.channelList.getChannelByTriplet = function (onid, tsid, sid, nid) {
            var channels = window.oipf.ChannelConfig.channelList._list;
            for (var channelIdx in channels) {
                if (channels.hasOwnProperty(channelIdx)) {

                    var channel = channels[channelIdx];
                    if (onid === channel.onid &&
                        tsid === channel.tsid &&
                        sid === channel.sid) {
                        return channel;
                    }
                }
            }
            return null;
        };
        window.oipf.ChannelConfig = new ChannelConfig();
        oipfPluginObject.getChannelConfig = {}; // OIPF 7.13.9 getChannelConfig
        Object.defineProperties(oipfPluginObject, {
            'getChannelConfig': {
                value: function () {
                    return window.oipf.ChannelConfig;
                },
                enumerable: true,
                writable: false
            }
        });
        // the events of the EIT are not known here: none, and the applications
        // take the programme from their own service
        oipfPluginObject.programmes = [];
        Object.defineProperty(oipfPluginObject, 'COMPONENT_TYPE_VIDEO', { value: 0, enumerable: true });
        Object.defineProperty(oipfPluginObject, 'COMPONENT_TYPE_AUDIO', { value: 1, enumerable: true });
        Object.defineProperty(oipfPluginObject, 'COMPONENT_TYPE_SUBTITLE', { value: 2, enumerable: true });
        class AVComponent {
            constructor() {
                this.COMPONENT_TYPE_VIDEO = 0;
                this.COMPONENT_TYPE_AUDIO = 1;
                this.COMPONENT_TYPE_SUBTITLE = 2;
                this.componentTag = 0;
                this.pid = undefined;
                this.type = undefined;
                this.encoding = 'DVB-SUBT';
                this.encrypted = false;
            }
        }
        class AVVideoComponent extends AVComponent {
            constructor() {
                super();
                this.type = this.COMPONENT_TYPE_VIDEO;
                this.aspectRatio = 1.78;
            }
        }
        class AVAudioComponent extends AVComponent {
            constructor() {
                super();
                this.type = this.COMPONENT_TYPE_AUDIO;
                this.language = 'eng';
                this.audioDescription = false;
                this.audioChannels = 2;
            }
        }
        class AVSubtitleComponent extends AVComponent {
            constructor() {
                super();
                this.type = this.COMPONENT_TYPE_SUBTITLE;
                this.language = 'deu';
                this.hearingImpaired = false;
            }
        }
        class AVComponentCollection extends Array {
            constructor(num) {
                super(num);
            }
            item(idx) {
                return idx < this.length ? this[idx] : [];
            }
        }
        oipfPluginObject.getComponents = (function (type) {
            return [
                type === this.COMPONENT_TYPE_VIDEO ? new AVVideoComponent() :
                    type === this.COMPONENT_TYPE_AUDIO ? new AVAudioComponent() :
                        type === this.COMPONENT_TYPE_SUBTITLE ? new AVSubtitleComponent() : null
            ];
        }).bind(oipfPluginObject);
        // TODO: read those values from a message to the extension (+ using a dedicated worker to retrieve those values from the TS file inside broadcast_url form field)
        oipfPluginObject.getCurrentActiveComponents = (function () { return [new AVVideoComponent(), new AVAudioComponent(), new AVSubtitleComponent()]; }).bind(oipfPluginObject);
        oipfPluginObject.selectComponent = (function (cpt) { return true; }).bind(oipfPluginObject);
        oipfPluginObject.unselectComponent = (function (cpt) { return true; }).bind(oipfPluginObject);
        oipfPluginObject.setFullScreen = (function (state) {
            this.onFullScreenChange(state);
            var player = this.children.length > 0 ? this.children[0] : undefined;
            if (player && state) {
                player.style.width = '100%'; player.style.height = '100%';
            }
        }).bind(oipfPluginObject);
        oipfPluginObject.onFullScreenChange = function () {
        };
        oipfPluginObject.onChannelChangeError = function (channel, error) {
        };
        oipfPluginObject.onChannelChangeSucceeded = function (channel) {
        };
        // use custom namespace to track and trigger registered streamevents
        oipfPluginObject.addStreamEventListener = function (url, eventName, listener) {
            window.HBBTV_POLYFILL_DEBUG && console.log('hbbtv-polyfill: register listener -', eventName);
            window.HBBTV_POLYFILL_NS.streamEventListeners.push({ url, eventName, listener });
        };
        oipfPluginObject.removeStreamEventListener = function (url, eventName, listener) {
            var idx = window.HBBTV_POLYFILL_NS.streamEventListeners.findIndex((e) => {
                return e.listener === listener && e.eventName === eventName && e.url === url;
            });
            window.HBBTV_POLYFILL_NS.streamEventListeners.splice(idx, 1);
        };

    }

}

/***/ })

/******/ });
