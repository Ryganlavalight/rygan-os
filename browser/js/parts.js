
// What parts of a page can do: links, buttons and boxes when they're clicked, dialogs, and stand-ins for videos and pictures that scripts paint.
const { HTMLAnchorElement, HTMLDetailsElement, HTMLDialogElement, HTMLCanvasElement, HTMLIFrameElement } = html;

function activeAround(target) {  // the closest part that does something when it's clicked
    for (let node = target; nodeKind(node) === 1; node = parentOf(node)) {
        if (!(node instanceof HTMLElement))
            continue;
        const tag = node.localName, type = tag === 'button' || tag === 'input' ? node.type : '';
        if (((tag === 'a' || tag === 'area') && hasAttribute(node, 'href')) || tag === 'label' || (tag === 'summary' && parentOf(node) instanceof HTMLDetailsElement)
            || type === 'checkbox' || type === 'radio' || (/^(submit|image|reset)$/.test(type) && node.form) || (type && hasAttribute(node, 'popovertarget')))
            return node;
        if (tag === 'input' && type !== 'button')
            return null;
    }
    return null;
}

// Boxes get their check mark before scripts know about the click, and lose it again if one of them says no.
function beforeClick(target, event) {
    const node = activeAround(target);
    if (!node || native.isOff(node))
        return null;
    const type = node.localName === 'input' ? node.type : '', isBox = type === 'checkbox' || type === 'radio';
    const wasChecked = isBox && node.checked, wasMixed = isBox && node.indeterminate, before = type === 'radio' ? radiosOf(node).find(one => one.checked) : undefined;
    if (isBox) {
        native.checked(node, type === 'radio' || !wasChecked);
        node.indeterminate = false;
    }
    return isCanceled => {
        if (!isCanceled) {
            activate(node, event, type, isBox && wasChecked !== node.checked);
        } else if (isBox) {
            native.checked(node, wasChecked);
            if (before)
                native.checked(before, true);
            node.indeterminate = wasMixed;
        }
    };
}
function activate(node, event, type, hasChanged) {
    const tag = node.localName;
    if (tag === 'a' || tag === 'area') {
        if (/^\s*javascript:/i.test(getAttribute(node, 'href')))
            goTo(getAttribute(node, 'href'), 'assign');
        else
            native.follow(node);
    } else if (tag === 'label') {
        const { control } = node;
        if (!control || native.isOff(control) || control.contains(event.target))
            return;
        if (event.isTrusted)
            native.focus(control, false);
        const { clientX, clientY, detail } = event;
        dispatch(control, new PointerEvent('click', { bubbles: true, cancelable: true, composed: true, view: window, clientX, clientY, detail }), event.isTrusted);
    } else if (tag === 'summary') {
        parentOf(node).toggleAttribute('open');
        toldToggle(parentOf(node));
    } else if (hasAttribute(node, 'popovertarget')) {
        const popover = document.getElementById(getAttribute(node, 'popovertarget')), action = getAttribute(node, 'popovertargetaction');
        if (popover && !(action === 'show' && isOpen(popover)) && !(action === 'hide' && !isOpen(popover)))
            popover.togglePopover();
    } else if (hasChanged) {
        fire(node, 'input', { bubbles: true, composed: true });
        fire(node, 'change', { bubbles: true });
    } else if ((type === 'submit' || type === 'image') || (tag === 'button' && node.type === 'submit')) {
        submit(node.form, node, true);
    } else if (type === 'reset' || tag === 'button') {
        node.form.reset();
    }
}
const toldToggle = (node, isOpened = hasAttribute(node, 'open')) => later(() =>
    fire(node, 'toggle', { oldState: isOpened ? 'closed' : 'open', newState: isOpened ? 'open' : 'closed' }, window.ToggleEvent));

for (const kind of [HTMLElement, SVGElement])
    show(kind.prototype, {
        focus({ preventScroll = false } = {}) {
            if (native.focus(this, true) && !preventScroll)
                native.showPart(this, 3, 3);
        },
        blur() {
            if (native.focused() === this)
                native.focus(null, false);
        },
    });

// Windows inside of the page, like a question. Whatever is above the rest of the page has a state for that, so that style sheets know it.
const isOpen = node => native.isAbove(node);
show(HTMLDialogElement.prototype, {
    get returnValue() { return store(this).returnValue ?? ''; },
    set returnValue(value) { store(this).returnValue = `${value}`; },
    show() { setAttribute(this, 'open', ''); },
    showModal() {
        if (hasAttribute(this, 'open') && !isOpen(this))
            fail('InvalidStateError', "Failed to execute 'showModal' on 'HTMLDialogElement': The element already has an 'open' attribute, and therefore cannot be opened modally.");
        if (!this.isConnected)
            fail('InvalidStateError', "Failed to execute 'showModal' on 'HTMLDialogElement': The element is not in a Document.");
        setAttribute(this, 'open', '');
        native.isAbove(this, true);
        store(this).before = native.focused();
        const first = this.querySelector('[autofocus]') ?? Array.prototype.find.call(this.querySelectorAll('a[href], button, input, select, textarea, [tabindex]'), one => !native.isOff(one) && one.tabIndex >= 0);
        (first ?? this).focus({ preventScroll: true });
    },
    close(value) {
        if (!hasAttribute(this, 'open'))
            return;
        removeAttribute(this, 'open');
        native.isAbove(this, false);
        if (value !== undefined)
            this.returnValue = value;
        store(this).before?.focus({ preventScroll: true });
        store(this).before = null;
        later(() => fire(this, 'close'));
    },
    requestClose(value) {
        if (fire(this, 'cancel', { cancelable: true }))
            this.close(value);
    },
});
const popovers = [];             // the open ones that go when someone clicks somewhere else
show(HTMLElement.prototype, {
    showPopover() {
        if (!hasAttribute(this, 'popover'))
            fail('NotSupportedError', "Failed to execute 'showPopover' on 'HTMLElement': Not supported on elements that do not have a valid value for the 'popover' attribute.");
        if (isOpen(this) || !fire(this, 'beforetoggle', { cancelable: true, oldState: 'closed', newState: 'open' }, window.ToggleEvent))
            return;
        if (getAttribute(this, 'popover') !== 'manual') {
            for (const other of popovers.slice().reverse())
                if (!other.contains(this))
                    other.hidePopover();
            popovers.push(this);
        }
        native.isAbove(this, true);
        this.querySelector('[autofocus]')?.focus();
        toldToggle(this, true);
    },
    hidePopover() {
        if (!isOpen(this))
            return;
        fire(this, 'beforetoggle', { oldState: 'open', newState: 'closed' }, window.ToggleEvent);
        if (popovers.includes(this))
            popovers.splice(popovers.indexOf(this), 1);
        native.isAbove(this, false);
        toldToggle(this, false);
    },
    togglePopover(force) {
        const { force: wants = force } = typeof force === 'object' && force !== null ? force : {};
        if (isOpen(this) && wants !== true)
            this.hidePopover();
        else if (!isOpen(this) && wants !== false)
            this.showPopover();
        return isOpen(this);
    },
});
function closePopovers(target) { // someone clicked there, or pressed Esc if that's null
    const button = target && activeAround(target), own = button && hasAttribute(button, 'popovertarget') ? document.getElementById(getAttribute(button, 'popovertarget')) : null;
    for (const popover of popovers.slice().reverse())
        if (!target || !(popover.contains(target) || popover === own))
            popover.hidePopover();
}
function closeDialog() {         // the newest one, with Esc. Returns whether there was one
    if (popovers.length) {
        popovers[popovers.length - 1].hidePopover();
        return true;
    }
    const open = Array.prototype.filter.call(document.querySelectorAll('dialog[open]'), isOpen).pop();
    open?.requestClose();
    return !!open;
}

// Animations. shortcut: they're over at once, show what's in between when RYGAN can paint that fast enough.
class Animation extends EventTarget {
    constructor(effect = null) {
        super();
        const data = assign(store(this), { effect, state: 'idle', id: '' });
        data.finished = Promise.withResolvers();
        data.finished.promise.catch(nothing);
    }
    get effect() { return store(this).effect; }
    set effect(effect) { store(this).effect = effect; }
    get id() { return store(this).id; }
    set id(id) { store(this).id = `${id}`; }
    get playState() { return store(this).state; }
    get replaceState() { return 'active'; }
    get pending() { return false; }
    get startTime() { return 0; }
    set startTime(time) {}
    get currentTime() { return store(this).state === 'idle' ? null : timeOf(this); }
    set currentTime(time) {}
    get playbackRate() { return 1; }
    set playbackRate(rate) {}
    get timeline() { return timeline; }
    get ready() { return Promise.resolve(this); }
    get finished() { return store(this).finished.promise; }
    play() {
        const data = store(this);
        if (data.state === 'running')
            return;
        data.state = 'running';
        later(() => {
            if (data.state === 'running')
                this.finish();
        });
    }
    finish() {
        const data = store(this);
        if (data.state === 'finished')
            return;
        data.state = 'finished';
        data.finished.resolve(this);
        later(() => fire(this, 'finish', { currentTime: timeOf(this) }));
    }
    cancel() {
        const data = store(this);
        if (data.state === 'running')
            data.finished.reject(new DOMException('The user aborted a request.', 'AbortError'));
        data.state = 'idle';
        data.finished = Promise.withResolvers();
        data.finished.promise.catch(nothing);
        later(() => fire(this, 'cancel'));
    }
    pause() { store(this).state = 'paused'; }
    reverse() { this.play(); }
    updatePlaybackRate() {}
    persist() {}
    commitStyles() {}
}
const timeOf = animation => { const { duration = 0, delay = 0 } = store(animation).effect?.getTiming() ?? {}; return (+duration || 0) + delay; };
giveHandlers(Animation.prototype, ['cancel']);
defineProperty(Animation.prototype, 'onfinish', { get() { return handlerOf(this, 'finish'); }, set(callback) { setHandler(this, 'finish', callback); }, enumerable: true, configurable: true });
class AnimationEffect {
    getTiming() { return { ...store(this).timing }; }
    getComputedTiming() { return { ...store(this).timing, progress: 1, currentIteration: 0 }; }
    updateTiming(timing) { assign(store(this).timing, timing); }
}
class KeyframeEffect extends AnimationEffect {
    constructor(target, frames, options) {
        super();
        const timing = typeof options === 'object' && options !== null ? options : { duration: options };
        assign(store(this), { target, frames, timing: { delay: 0, endDelay: 0, fill: 'auto', iterationStart: 0, iterations: 1, duration: 'auto', direction: 'normal', easing: 'linear', ...timing } });
    }
    get target() { return store(this).target; }
    getKeyframes() { return Array.isArray(store(this).frames) ? store(this).frames : []; }
    setKeyframes(frames) { store(this).frames = frames; }
}
class AnimationTimeline { get currentTime() { return native.clock(); } }
class DocumentTimeline extends AnimationTimeline {}
const timeline = create(DocumentTimeline.prototype);
share({ Animation, AnimationEffect, KeyframeEffect, AnimationTimeline, DocumentTimeline });
show(Element.prototype, {
    animate(frames, options) {
        const animation = new Animation(new KeyframeEffect(this, frames, options)), { fill, id } = typeof options === 'object' && options !== null ? options : {};
        if (id)
            animation.id = id;
        if ((fill === 'forwards' || fill === 'both') && frames && this.style)  // it stays like that at the end
            for (const [name, value] of Object.entries(Array.isArray(frames) ? frames[frames.length - 1] ?? {} : frames))
                if (!/^(offset|easing|composite)$/.test(name) && name in this.style)
                    this.style[name] = Array.isArray(value) ? value[value.length - 1] : value;
        animation.play();
        return animation;
    },
    getAnimations() { return []; },
});
show(Document.prototype, { get timeline() { return timeline; } });

// Videos and sound. Pages can ask for them, but RYGAN can't play any.
class MediaError {}
class TimeRanges { get length() { return 0; } start() { fail('IndexSizeError', 'There are no ranges.'); } end() { this.start(); } }
class TextTrackList extends EventTarget { get length() { return 0; } }
share({ MediaError, TimeRanges, TextTrackList });
native.reflect(HTMLMediaElement.prototype, 'string', 'preload crossOrigin=crossorigin');
native.reflect(HTMLMediaElement.prototype, 'switch', 'autoplay loop controls defaultMuted=muted');
native.reflect(html.HTMLVideoElement.prototype, 'string', 'poster');
native.reflect(html.HTMLVideoElement.prototype, 'number', 'width height');
native.reflect(html.HTMLVideoElement.prototype, 'switch', 'playsInline=playsinline');
for (const [name, usual] of [['currentTime', 0], ['volume', 1], ['muted', false], ['playbackRate', 1], ['defaultPlaybackRate', 1], ['srcObject', null]])
    defineProperty(HTMLMediaElement.prototype, name, { get() { return store(this)[name] ?? usual; }, set(value) { store(this)[name] = value; }, enumerable: true, configurable: true });
show(HTMLMediaElement.prototype, {
    get src() { return linkOf(this, 'src'); }, set src(value) { setAttribute(this, 'src', value); },
    get currentSrc() { return this.src; }, get error() { return null; }, get networkState() { return 3; }, get readyState() { return 0; }, get duration() { return NaN; },
    get paused() { return true; }, get ended() { return false; }, get seeking() { return false; }, get buffered() { return create(TimeRanges.prototype); },
    get played() { return create(TimeRanges.prototype); }, get seekable() { return create(TimeRanges.prototype); }, get textTracks() { return create(TextTrackList.prototype); },
    canPlayType() { return ''; }, load() {}, pause() {}, addTextTrack() { return {}; },
    play() { return Promise.reject(new DOMException('The element has no supported sources.', 'NotSupportedError')); },
});
show(html.HTMLVideoElement.prototype, { get videoWidth() { return 0; }, get videoHeight() { return 0; }, requestVideoFrameCallback() { return 0; }, cancelVideoFrameCallback() {},
    getVideoPlaybackQuality() { return { totalVideoFrames: 0, droppedVideoFrames: 0 }; } });

// A canvas for scripts to paint on. shortcut: nothing of that shows up, paint it for real when a page that matters needs it.
class CanvasRenderingContext2D {
    constructor() { illegal(); }
    get canvas() { return store(this).canvas; }
    measureText(text) {
        const width = native.measure(this.font, `${text}`), size = parseFloat(/([\d.]+)px/.exec(this.font)?.[1] ?? 10);
        return assign(create(TextMetrics.prototype), { width, actualBoundingBoxLeft: 0, actualBoundingBoxRight: width, actualBoundingBoxAscent: size * 0.72, actualBoundingBoxDescent: size * 0.21,
            fontBoundingBoxAscent: size * 0.9, fontBoundingBoxDescent: size * 0.21, emHeightAscent: size * 0.8, emHeightDescent: size * 0.2, alphabeticBaseline: 0, hangingBaseline: size * 0.7, ideographicBaseline: -size * 0.2 });
    }
    getImageData(x, y, width, height) { return new ImageData(width, height); }
    createImageData(width, height) { return typeof width === 'object' ? new ImageData(width.width, width.height) : new ImageData(width, height); }
    createLinearGradient() { return create(CanvasGradient.prototype); }
    createRadialGradient() { return create(CanvasGradient.prototype); }
    createConicGradient() { return create(CanvasGradient.prototype); }
    createPattern() { return create(CanvasPattern.prototype); }
    getTransform() { return new DOMMatrix(); }
    getLineDash() { return store(this).dash ?? []; }
    setLineDash(dash) { store(this).dash = [...dash]; }
    getContextAttributes() { return { alpha: true, colorSpace: 'srgb', desynchronized: false, willReadFrequently: false }; }
    isPointInPath() { return false; }
    isPointInStroke() { return false; }
    isContextLost() { return false; }
}
for (const name of ('arc arcTo beginPath bezierCurveTo clearRect clip closePath drawFocusIfNeeded drawImage ellipse fill fillRect fillText lineTo moveTo putImageData quadraticCurveTo rect reset resetTransform '
                    + 'restore rotate roundRect save scale setTransform stroke strokeRect strokeText transform translate').split(' '))
    defineProperty(CanvasRenderingContext2D.prototype, name, { value: { [name]() {} }[name], writable: true, enumerable: true, configurable: true });
class CanvasGradient { addColorStop() {} }
class CanvasPattern { setTransform() {} }
class TextMetrics {}
class Path2D {}
for (const name of ['addPath', 'arc', 'arcTo', 'bezierCurveTo', 'closePath', 'ellipse', 'lineTo', 'moveTo', 'quadraticCurveTo', 'rect', 'roundRect'])
    defineProperty(Path2D.prototype, name, { value: { [name]() {} }[name], writable: true, enumerable: true, configurable: true });
class ImageData {
    constructor(data, width, height) {
        const isData = typeof data === 'object';
        if (!isData)
            [width, height] = [data, width];
        height ??= data.length / 4 / width;
        assign(this, { data: isData ? data : new Uint8ClampedArray(width * height * 4), width, height, colorSpace: 'srgb' });
    }
}
share({ CanvasRenderingContext2D, CanvasGradient, CanvasPattern, TextMetrics, Path2D, ImageData });
show(HTMLCanvasElement.prototype, {
    get width() { return numberOf(this, 'width', 300); }, set width(value) { setAttribute(this, 'width', value >>> 0); },
    get height() { return numberOf(this, 'height', 150); }, set height(value) { setAttribute(this, 'height', value >>> 0); },
    getContext(kind) {
        if (kind !== '2d')
            return null;
        const known = store(this);
        if (!known.context) {
            known.context = assign(create(CanvasRenderingContext2D.prototype), { fillStyle: '#000000', strokeStyle: '#000000', lineWidth: 1, lineCap: 'butt', lineJoin: 'miter', miterLimit: 10, lineDashOffset: 0,
                font: '10px sans-serif', textAlign: 'start', textBaseline: 'alphabetic', direction: 'ltr', globalAlpha: 1, globalCompositeOperation: 'source-over', imageSmoothingEnabled: true,
                imageSmoothingQuality: 'low', shadowColor: 'rgba(0, 0, 0, 0)', shadowBlur: 0, shadowOffsetX: 0, shadowOffsetY: 0, filter: 'none', letterSpacing: '0px', wordSpacing: '0px' });
            store(known.context).canvas = this;
        }
        return known.context;
    },
    toDataURL() { return 'data:,'; },
    toBlob(callback) { later(() => call(callback, undefined, [null])); },
    captureStream() { fail('NotSupportedError', 'RYGAN has no videos.'); },
});

// Pictures.
show(html.HTMLImageElement.prototype, {
    get complete() { return native.picture(this)[0]; },
    get naturalWidth() { return native.picture(this)[1]; },
    get naturalHeight() { return native.picture(this)[2]; },
    get width() { return isShown(this) ? Math.round(placeOf(this).width) : numberOf(this, 'width', native.picture(this)[1]); }, set width(value) { setAttribute(this, 'width', value | 0); },
    get height() { return isShown(this) ? Math.round(placeOf(this).height) : numberOf(this, 'height', native.picture(this)[2]); }, set height(value) { setAttribute(this, 'height', value | 0); },
    get x() { return placeOf(this).x + window.scrollX; },
    get y() { return placeOf(this).y + window.scrollY; },
    get currentSrc() { return native.picture(this)[3]; },
    get crossOrigin() { return getAttribute(this, 'crossorigin'); },
    set crossOrigin(value) { if (value === null) removeAttribute(this, 'crossorigin'); else setAttribute(this, 'crossorigin', value); },
    decode() {
        return new Promise((resolve, reject) => {
            const [isHere, width] = native.picture(this), broken = () => reject(new DOMException('The source image cannot be decoded.', 'EncodingError'));
            if (isHere) {
                if (width) resolve(); else broken();
                return;
            }
            this.addEventListener('load', () => resolve(), { once: true });
            this.addEventListener('error', broken, { once: true });
        });
    },
});
