/* The web mode's side in the page (src/web.c): the pointer's picture, the
 * on-screen keyboard, the address to go to, the hints, scrolling.
 *
 * Runs in every frame, in a script world of its own: the pages see the
 * elements drawn here (closed shadow roots), not this code. Text fields of
 * any frame open the keyboard, which the top frame draws; what it types is
 * told to the browser and comes as real keys into the field with the focus.
 */
(function () {
    'use strict';

    var top = window === window.top;

    function tell(message) {
        webkit.messageHandlers.wpeWeb.postMessage(message);
    }

    // over everything else of the page: in what is shown full screen or as
    // a modal dialog, which nothing outside of them covers
    function root() {
        var modal = document.querySelectorAll('dialog:modal');
        return document.fullscreenElement || modal[modal.length - 1] || document.documentElement;
    }

    function make(tag, css, parent, text) {
        var e = document.createElementNS('http://www.w3.org/1999/xhtml', tag);
        e.style.cssText = css;
        if (text)
            e.textContent = text;
        parent.appendChild(e);
        return e;
    }

    // a box of our own: no style sheet of the page reaches into it
    function box(css) {
        var host = make('div', 'all:initial !important;position:fixed !important;z-index:2147483647 !important;' + css, root());
        host.shadow = host.attachShadow({ mode: 'closed' });
        return host;
    }

    /* ---- the pointer: each frame draws it while it is there ---------- */

    var pointer, pointerTimer;

    function hidePointer() {
        if (pointer)
            pointer.remove();
        pointer = null;
    }

    window.addEventListener('mousemove', function (e) {
        if (!pointer || pointer.parentNode !== root()) {
            hidePointer();
            pointer = box('pointer-events:none !important');
            make('div', 'width:18px;height:18px;margin:-9px 0 0 -9px;border-radius:50%;box-sizing:border-box;' +
                'background:rgba(255,255,255,.9);border:3px solid #e33', pointer.shadow);
        }
        pointer.style.left = e.clientX + 'px';
        pointer.style.top = e.clientY + 'px';
        clearTimeout(pointerTimer);
        pointerTimer = setTimeout(hidePointer, 5000);
    }, true);
    window.addEventListener('mouseout', function (e) {
        if (!e.relatedTarget)
            hidePointer();
    }, true);

    /* ---- text fields ---------------------------------------------------- */

    function isText(t) {
        if (!t || t.nodeType !== 1)
            return false;
        if (t.isContentEditable)
            return true;
        return (t.localName === 'textarea' ||
            (t.localName === 'input' && /^(text|password|email|tel|number|search|url)$/.test(t.type))) && !t.readOnly && !t.disabled;
    }

    // within the (open) shadow trees of the page's components too
    function inner(e) {
        return (e.composedPath && e.composedPath()[0]) || e.target;
    }

    // what OK does there: "text" opens the keyboard, "toggle" is the space
    // key (check boxes, lists), "" Enter
    function kind(t) {
        if (isText(t))
            return 'text';
        if (t && (t.localName === 'select' || t.localName === 'summary' || (t.localName === 'input' && /^(checkbox|radio)$/.test(t.type))))
            return 'toggle';
        return '';
    }
    var focused = '';
    function setFocused(k) {
        if (k !== focused)
            tell('focus ' + k);
        focused = k;
    }
    window.addEventListener('focus', function (e) {
        var t = inner(e);
        setFocused(kind(t === window || t === document ? document.activeElement : t));
    }, true);
    window.addEventListener('blur', function () {
        setFocused('');
    }, true);
    /* ---- lists: this port of WebKit has no menu to show those of a <select> ---- */

    function openList(select) {
        var items = [], options = [], selected = 0;
        function add(list, parent) {
            Array.from(list).forEach(function (o) {
                if (o.localName === 'optgroup') {
                    items.push({ t: o.label, h: true });
                    options.push(null);
                    add(o.children, o);
                } else if (o.localName === 'option' && !o.hidden) {
                    if (o.selected)
                        selected = items.length;
                    items.push({ t: (parent ? '\u2003' : '') + o.label, off: o.disabled || !!(parent && parent.disabled) });
                    options.push(o);
                }
            });
        }
        add(select.children);
        // the answer comes once an entry is chosen in the top frame: its
        // number, -1 for none
        webkit.messageHandlers.wpeWebList.postMessage(JSON.stringify([items, selected])).then(function (n) {
            var o = options[n];
            if (!o || o.selected)
                return;
            o.selected = true;
            select.dispatchEvent(new Event('input', { bubbles: true, composed: true }));
            select.dispatchEvent(new Event('change', { bubbles: true }));
        }, function () {});
    }
    function isList(t) {
        return t.localName === 'select' && !t.multiple && t.size < 2 && !t.disabled;
    }
    window.addEventListener('keydown', function (e) {
        var t = inner(e);
        if (e.isTrusted && e.key === ' ' && isList(t)) {
            e.preventDefault();
            openList(t);
        }
    }, true);
    window.addEventListener('mousedown', function (e) {
        var t = inner(e);
        if (e.isTrusted && e.button === 0 && isList(t)) {
            e.preventDefault();
            t.focus();
            openList(t);
        }
    }, true);

    window.addEventListener('pagehide', function () {
        setFocused('');
    });
    window.addEventListener('click', function (e) {
        if (!e.isTrusted || (pad && e.target === pad))
            return;
        var t = inner(e), label = t.closest && t.closest('label');
        if (label && label.control)
            t = label.control;
        // that of a list has opened it
        if (isList(t))
            return;
        // the field has the focus by then
        var message = isText(t) ? 'open' : 'shut';
        setTimeout(tell, 0, message);
    }, true);

    if (!top)
        return;

    /* ---- the on-screen keyboard ------------------------------------------ */

    var BACK = '\u232b', SHIFT = '\u21e7', ENTER = '\u21b5', DONE = '\u2713';
    var ROWS = ['1234567890' + BACK, 'qwertzuiop\u00fc', 'asdfghjkl\u00f6\u00e4', SHIFT + 'yxcvbnm,.-',
        '@_+!?#$%&*=', '/:;()"\'~<>\u00df', ' ' + ENTER + DONE];
    var pad = null, address = null, upper = false, column = 0, row = 1, keys = [];

    function type(c) {
        if (c === SHIFT) {
            upper = !upper;
            draw();
        } else if (c === DONE) {
            if (address)
                go();
            else
                shut();
        } else if (c === ENTER) {
            if (address) {
                go();
            } else {
                shut();
                tell('enter');
            }
        } else if (c === BACK) {
            tell('erase');
        } else {
            tell('type ' + (upper && c !== '\u00df' ? c.toUpperCase() : c));
        }
    }

    function mark(on) {
        keys[row][column].style.outline = on ? '3px solid #e33' : 'none';
    }

    function draw() {
        var old = pad && pad.board;
        var board = make('div', 'background:#111;border:2px solid #666;padding:6px;box-sizing:border-box', pad.shadow);
        if (old)
            old.remove();
        pad.board = board;
        keys = ROWS.map(function (r) {
            var line = make('div', 'display:flex', board);
            return Array.from(r).map(function (c) {
                var k = make('div', 'flex:1;margin:2px;height:36px;text-align:center;cursor:pointer;color:#fff;font:22px/36px sans-serif;background:' +
                    (c === SHIFT && upper ? '#a33' : '#333'), line, c === ' ' ? '\u2423' : upper && c !== '\u00df' ? c.toUpperCase() : c);
                k.c = c;
                // the field keeps the focus
                k.addEventListener('mousedown', function (e) {
                    e.preventDefault();
                    if (e.isTrusted)
                        type(c);
                });
                return k;
            });
        });
        mark(true);
    }

    function show(low) {
        hidePointer();
        pad = box('left:50% !important;width:700px !important;margin-left:-350px !important;' +
            (low ? 'top:10px !important' : 'bottom:10px !important'));
        // nothing of it for the page
        ['mousedown', 'mouseup', 'click', 'pointerdown', 'pointerup'].forEach(function (n) {
            pad.addEventListener(n, function (e) {
                e.stopPropagation();
            });
        });
    }

    function open() {
        if (pad)
            return;
        // not over the field (a frame's: not over the frame's upper half)
        var r = (document.activeElement || document.documentElement).getBoundingClientRect();
        show(r.top > innerHeight / 2);
        draw();
        tell('pad 1');
    }

    function shut() {
        if (!pad)
            return false;
        pad.remove();
        pad = address = menu = null;
        tell('pad 0');
        return true;
    }
    window.addEventListener('pagehide', shut);

    function press(k) {
        if (!pad) {
            tell('pad 0');
            return;
        }
        if (menu) {
            menuKey(k);
            return;
        }
        if (k === 'ok') {
            type(keys[row][column].c);
            return;
        }
        var n = keys[row].length;
        mark(false);
        if (k === 'left') {
            column = (column + n - 1) % n;
        } else if (k === 'right') {
            column = (column + 1) % n;
        } else {
            row = (row + (k === 'up' ? keys.length - 1 : 1)) % keys.length;
            // the key below or above, the rows have different numbers of them
            column = Math.min(keys[row].length - 1, Math.floor((column + 0.5) * keys[row].length / n));
        }
        mark(true);
    }

    /* ---- the address -------------------------------------------------------- */

    function askAddress() {
        shut();
        show(true);
        address = make('input', 'display:block;width:100%;box-sizing:border-box;margin:0;padding:8px;' +
            'border:2px solid #e33;background:#fff;color:#000;font:22px sans-serif;outline:none', pad.shadow);
        address.type = 'text';
        address.placeholder = wpeGerman ? 'Adresse, z. B. wikipedia.org' : 'address, e.g. wikipedia.org';
        address.value = /^https?:/.test(location.href) ? location.href : '';
        draw();
        address.focus();
        address.select();
        tell('pad 1');
    }

    function go() {
        var to = address.value;
        shut();
        tell('go ' + to);
    }

    // what is typed there is not for the page, and Enter is ours
    ['keydown', 'keypress', 'keyup', 'beforeinput', 'input'].forEach(function (n) {
        window.addEventListener(n, function (e) {
            if (!address || e.target !== pad)
                return;
            e.stopImmediatePropagation();
            if (n === 'keydown' && e.key === 'Enter') {
                e.preventDefault();
                go();
            }
        }, true);
    });

    /* ---- the entries of a list ------------------------------------------------- */

    var menu = null, chosen = 0;

    // t: the text, h: a heading, off: disabled
    function openMenu(items, selected) {
        // no "pad 0", which would end the list that is just opening
        if (pad)
            pad.remove();
        address = null;
        show(false);
        pad.style.setProperty('top', '60px', 'important');
        pad.style.setProperty('bottom', 'auto', 'important');
        pad.board = make('div', 'max-height:600px;overflow:hidden;background:#111;border:2px solid #666;padding:6px;box-sizing:border-box', pad.shadow);
        menu = items.map(function (item, i) {
            var line = make('div', 'padding:4px 12px;font:22px/32px sans-serif;min-height:32px;overflow:hidden;white-space:nowrap;text-overflow:ellipsis;color:' +
                (item.h || item.off ? '#999' : '#fff') + (item.h ? ';font-weight:bold' : ''), pad.board, item.t);
            line.free = !item.off && !item.h;
            line.addEventListener('mousedown', function (e) {
                e.preventDefault();
                if (e.isTrusted && line.free)
                    pick(i);
            });
            return line;
        });
        chosen = -1;
        choose(menu[selected] && menu[selected].free ? selected : menu.findIndex(function (l) { return l.free; }));
        tell('pad 1');
    }

    function choose(i) {
        if (menu[chosen])
            menu[chosen].style.background = 'none';
        chosen = i;
        if (menu[i]) {
            menu[i].style.background = '#a33';
            menu[i].scrollIntoView({ block: 'nearest' });
        }
    }

    function pick(i) {
        tell('pick ' + i);
        shut();
    }

    function menuKey(k) {
        var step = k === 'up' ? -1 : k === 'down' ? 1 : 0;
        if (k === 'ok') {
            if (menu[chosen])
                pick(chosen);
            return;
        }
        for (var i = chosen + step; step && menu[i]; i += step)
            if (menu[i].free) {
                choose(i);
                return;
            }
    }

    /* ---- hints, back, scrolling ------------------------------------------------ */

    var HINTS = {
        pointer: ['Pfeiltasten: Zeiger', 'Arrows: pointer'],
        focus: ['Pfeiltasten: Auswahl', 'Arrows: selection'],
        quit: ['MENU beendet, GELB: Adresse', 'MENU quits, YELLOW: address']
    };
    var hintBox;

    function hint(which) {
        if (hintBox)
            hintBox.remove();
        var h = hintBox = box('right:30px !important;top:30px !important;pointer-events:none !important');
        make('div', 'padding:8px 16px;background:#111;color:#fff;border:2px solid #e33;font:24px sans-serif', h.shadow,
            HINTS[which][wpeGerman ? 0 : 1]);
        setTimeout(function () {
            h.remove();
        }, 2500);
        if (which === 'focus')
            hidePointer();
    }

    function back() {
        if (shut())
            return true;
        if (document.fullscreenElement) {
            document.exitFullscreen();
            return true;
        }
        return false;
    }

    // what lies under the pointer, or around the focus, or in the middle of
    // the page, as far as it still goes that way; else the page
    function scroll(direction, x, y, pointed) {
        var by = Math.round(direction * innerHeight * 0.62);
        var e = !pointed && document.activeElement !== document.body && document.activeElement;
        e = e || document.elementFromPoint(x * innerWidth, y * innerHeight);
        for (; e && e !== document.documentElement; e = e.parentElement || (e.getRootNode().host)) {
            var room = direction < 0 ? e.scrollTop : e.scrollHeight - e.clientHeight - e.scrollTop;
            if (room > 1 && /auto|scroll/.test(getComputedStyle(e).overflowY)) {
                var was = e.scrollTop;
                e.scrollBy({ top: by, behavior: 'instant' });
                if (e.scrollTop !== was)
                    return;
            }
        }
        window.scrollBy({ top: by, behavior: 'instant' });
    }

    window.wpeWeb = { open: open, shut: shut, key: press, address: askAddress, menu: openMenu, hint: hint, back: back, scroll: scroll };
})();
