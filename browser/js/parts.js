
// What parts of a page can do: links, buttons and boxes when they're clicked, dialogs, and stand-ins for videos and pictures that scripts paint.
const { HTMLAnchorElement, HTMLDetailsElement, HTMLDialogElement, HTMLCanvasElement, HTMLIFrameElement } = html;

function activeAround(path) {    // the closest part that does something when it's clicked
    for (const node of path) {
        if (!(node instanceof HTMLElement))
            continue;
        const tag = node.localName, type = tag === 'button' || tag === 'input' ? node.type : '';
        if (((tag === 'a' || tag === 'area') && hasAttribute(node, 'href')) || tag === 'label' || (tag === 'summary' && parentOf(node) instanceof HTMLDetailsElement)
            || type === 'checkbox' || type === 'radio' || type === 'file' || (/^(submit|image|reset)$/.test(type) && node.form && !native.isOff(node)) || (type && (hasAttribute(node, 'popovertarget') || hasAttribute(node, 'commandfor'))))
            return node;
        if (tag === 'input' && type !== 'button')
            return null;
    }
    return null;
}

// Boxes get their check mark before scripts know about the click, and lose it again if one of them says no.
function beforeClick(path, event) {
    const node = event instanceof MouseEvent ? activeAround(event.bubbles ? path : path.slice(0, 1)) : null;
    if (!node || (event.isTrusted && native.isOff(node)))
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
        native.focus(control, false);
        const { clientX, clientY, screenX, screenY, detail, pointerId, pointerType } = event;
        dispatch(control, new PointerEvent('click', { bubbles: true, cancelable: true, composed: true, view: window, clientX, clientY, screenX, screenY, detail, pointerId, pointerType }), event.isTrusted);
    } else if (tag === 'summary') {
        parentOf(node).toggleAttribute('open');
    } else if ((hasAttribute(node, 'popovertarget') || hasAttribute(node, 'commandfor')) && !(node.form && /^(submit|reset)$/.test(node.type))) {
        useButton(node);
    } else if (hasChanged) {
        if (node.isConnected) {
            native.setUsed(node, true);
            fire(node, 'input', { bubbles: true, composed: true });
            fire(node, 'change', { bubbles: true });
        }
    } else if (native.isOff(node)) {
        return;                  // a listener has just turned it off
    } else if (type === 'file') {
        chooseFile(node);
    } else if ((type === 'submit' || type === 'image') || (tag === 'button' && node.type === 'submit')) {
        submit(node.form, node, true);
    } else if ((type === 'reset' || node.type === 'reset') && node.form) {
        HTMLFormElement.prototype.reset.call(node.form);
    }
}
function toldToggle(node, isOpened = hasAttribute(node, 'open')) {  // if it changes again before anyone knows, there's only one event
    const data = store(node), init = { oldState: data.toggle?.oldState ?? (isOpened ? 'closed' : 'open'), newState: isOpened ? 'open' : 'closed' };
    data.toggle = init;
    later(() => {
        if (data.toggle !== init)
            return;
        data.toggle = null;
        fire(node, 'toggle', init, window.ToggleEvent);
    });
}
const tellToggle = (node, isOpened) => fire(node, 'beforetoggle', { cancelable: isOpened, oldState: isOpened ? 'closed' : 'open', newState: isOpened ? 'open' : 'closed' }, window.ToggleEvent);

for (const kind of [HTMLElement, SVGElement, MathMLElement])
    show(kind.prototype, {
        focus({ preventScroll = false } = {}) {
            if (native.focus(this, true) && !preventScroll)
                native.showPart(this, 3, 3);
        },
        blur() {
            if (native.seenFrom(native.focused(), this) === this)
                native.focus(null, false);
        },
    });

// Windows inside of the page, like a question. Whatever is above the rest of the page has a state for that, so that style sheets know it.
const isOpen = node => native.isAbove(node);
function focusFirst(around, isDialog) {
    const first = !isDialog && hasAttribute(around, 'autofocus') ? around : native.firstField(around, isDialog);
    if (first || isDialog)
        native.focus(first ?? around, true) || (isDialog && native.focus(null, false));
}
function goBackTo(around, before, isAlways) {  // the part that had the keys before gets them again
    const now = native.focused();
    if (before && (isAlways || (now && around.contains(native.seenFrom(now, around)))))
        before.focus({ preventScroll: true });
}
function openDialog(dialog, isModal) {
    const name = isModal ? 'showModal' : 'show', fails = why => fail('InvalidStateError', `Failed to execute '${name}' on 'HTMLDialogElement': ${why}`);
    if (hasAttribute(dialog, 'open'))
        return isOpen(dialog) === isModal ? undefined : fails(isModal ? "The element already has an 'open' attribute, and therefore cannot be opened modally." : 'The dialog is already open as modal, and therefore cannot be opened as non-modal.');
    if (isModal && !dialog.isConnected)
        fails('The element is not in a Document.');
    if (!tellToggle(dialog, true) || hasAttribute(dialog, 'open'))
        return;
    toldToggle(dialog, true);
    setAttribute(dialog, 'open', '');
    if (isModal) {
        closePopovers(dialog);
        native.isAbove(dialog, true);
    }
    store(dialog).before = native.focused();
    focusFirst(dialog, true);
}
show(HTMLDialogElement.prototype, {
    get returnValue() { return store(this).returnValue ?? ''; },
    set returnValue(value) { store(this).returnValue = `${value}`; },
    show() { openDialog(this, false); },
    showModal() { openDialog(this, true); },
    close(value) {
        if (!hasAttribute(this, 'open'))
            return;
        tellToggle(this, false);
        if (!hasAttribute(this, 'open'))
            return;
        later(() => fire(this, 'close'));
        toldToggle(this, false);
        const wasModal = isOpen(this), { before } = store(this);
        removeAttribute(this, 'open');
        native.isAbove(this, false);
        if (value !== undefined)
            this.returnValue = value;
        if (native.focused() && this.contains(native.seenFrom(native.focused(), this)) && !before)
            native.focus(null, false);
        goBackTo(this, before, wasModal);
        store(this).before = null;
    },
    requestClose(value) {
        if (hasAttribute(this, 'open') && fire(this, 'cancel', { cancelable: true }))
            this.close(value);
    },
});
const popovers = [];             // the open ones that go when someone clicks somewhere else, each with the button that it came from
const openPopovers = () => popovers.filter(one => isOpen(one.node)).reverse();
const belongsTo = (popover, node) => node && (popover.contains(node) || openPopovers().some(one => one.node !== popover && one.node.contains(node) && one.button && popover.contains(one.button)));
show(HTMLElement.prototype, {
    get popover() {
        const kind = getAttribute(this, 'popover')?.toLowerCase();
        return kind === undefined ? null : kind === '' || kind === 'auto' ? 'auto' : kind === 'hint' ? 'hint' : 'manual';
    },
    set popover(kind) {
        if (kind === null || kind === undefined)
            removeAttribute(this, 'popover');
        else
            setAttribute(this, 'popover', kind);
    },
    showPopover({ source = null } = {}) {
        if (!hasAttribute(this, 'popover'))
            fail('NotSupportedError', "Failed to execute 'showPopover' on 'HTMLElement': Not supported on elements that do not have a valid value for the 'popover' attribute.");
        if (!this.isConnected)
            fail('InvalidStateError', "Failed to execute 'showPopover' on 'HTMLElement': Invalid on disconnected popover elements.");
        if (isOpen(this) || !tellToggle(this, true) || isOpen(this) || !this.isConnected)
            return;
        const isAuto = this.popover === 'auto';
        if (isAuto) {
            for (const { node } of openPopovers())
                if (!belongsTo(node, this) && !belongsTo(node, source))
                    node.hidePopover();
            popovers.push({ node: this, button: source });
        }
        store(this).before = isAuto ? native.focused() : null;
        native.isAbove(this, true);
        focusFirst(this, this instanceof HTMLDialogElement);
        toldToggle(this, true);
    },
    hidePopover() {
        if (!isOpen(this))
            return;
        for (const { node, button } of openPopovers())  // those that came from this one go, too
            if (node !== this && button && this.contains(button))
                node.hidePopover();
        tellToggle(this, false);
        const at = popovers.findIndex(one => one.node === this);
        if (at >= 0)
            popovers.splice(at, 1);
        if (!isOpen(this))
            return;
        native.isAbove(this, false);
        goBackTo(this, store(this).before, false);
        toldToggle(this, false);
    },
    togglePopover(options) {
        const { force, source } = isObject(options) ? options : { force: options };
        if (isOpen(this) && force !== true)
            this.hidePopover();
        else if (!isOpen(this) && force !== false)
            this.showPopover({ source });
        return isOpen(this);
    },
});
// What a button does with another part. New pages say it with "command", and others with "popovertarget".
const targetOfButton = (button, name) => {  // a script can say which part that is, or the attribute has its id
    const id = getAttribute(button, name);
    return id === null ? null : id === '' ? store(button)[name] ?? null : button.getRootNode().getElementById?.(id) ?? null;
};
function useButton(button) {
    const target = name => targetOfButton(button, name);
    if (hasAttribute(button, 'commandfor')) {
        const node = target('commandfor'), command = getAttribute(button, 'command') ?? '';
        if (!node || !fire(node, 'command', { cancelable: true, source: button, command }, CommandEvent))
            return;
        if (node.localName === 'dialog' && /^(show-modal|close|request-close)$/.test(command))
            command === 'show-modal' ? hasAttribute(node, 'open') || node.showModal() : command === 'close' ? node.close(button.value || undefined) : node.requestClose(button.value || undefined);
        if (hasAttribute(node, 'popover') && /^(show|hide|toggle)-popover$/.test(command))
            node.togglePopover({ source: button, force: command === 'toggle-popover' ? undefined : command === 'show-popover' });
        return;
    }
    const popover = target('popovertarget'), action = getAttribute(button, 'popovertargetaction');
    if (popover && hasAttribute(popover, 'popover'))
        popover.togglePopover({ source: button, force: action === 'show' ? true : action === 'hide' ? false : undefined });
}
const CommandEvent = eventKind('CommandEvent', Event, { source: null, command: '' });
share({ CommandEvent });
function closePopovers(target) { // someone clicked there
    let button = target;
    while (nodeKind(button) === 1 && !hasAttribute(button, 'popovertarget') && !hasAttribute(button, 'commandfor'))
        button = parentOf(button);
    for (const { node } of openPopovers())
        if (!belongsTo(node, target) && !(nodeKind(button) === 1 && [targetOfButton(button, 'popovertarget'), targetOfButton(button, 'commandfor')].includes(node)))
            node.hidePopover();
}
const openDialogs = () => Array.prototype.filter.call(document.querySelectorAll('dialog[open]'), isOpen);
function clickOutside(target, x, y) {
    closePopovers(target);
    const dialog = openDialogs().pop();
    if (!dialog || target !== dialog || getAttribute(dialog, 'closedby')?.toLowerCase() !== 'any')
        return;
    const { left, right, top, bottom } = dialog.getBoundingClientRect();
    if (x < left || x >= right || y < top || y >= bottom)
        dialog.requestClose('');
}
function closeDialog() {         // the newest one, with Esc. Returns whether there was one
    const [popover] = openPopovers(), dialog = openDialogs().pop();
    if (popover)
        popover.node.hidePopover();
    else if (dialog && getAttribute(dialog, 'closedby') !== 'none')
        dialog.requestClose('');
    return !!(popover || dialog);
}

// A <details> has opened or closed. Only one of those with the same name can be open.
function tellDetails(node) {
    toldToggle(node);
    const name = getAttribute(node, 'name');
    if (name && hasAttribute(node, 'open'))
        for (const other of node.getRootNode().querySelectorAll('details[name][open]'))
            if (other !== node && getAttribute(other, 'name') === name)
                removeAttribute(other, 'open');
}

// Animations. shortcut: they're over at once, show what's in between when RYGAN can paint that fast enough.
class Animation extends EventTarget {
    constructor(effect = null) {
        super();
        assign(store(this), { effect, id: '', rate: 1, state: 'idle', at: null, finished: unsettled() });
    }
    get effect() { return store(this).effect; }
    set effect(effect) { store(this).effect = effect; }
    get id() { return store(this).id; }
    set id(id) { store(this).id = `${id}`; }
    get playState() { return store(this).state; }
    get replaceState() { return 'active'; }
    get pending() { return false; }
    get startTime() { const { state, at, since, rate } = store(this); return state === 'idle' ? null : since - at / rate; }
    set startTime(time) {}
    get currentTime() {
        const { state, at, since, rate } = store(this);
        return state === 'running' ? Math.min(Math.max(at + (native.clock() - since) * rate, 0), endOf(this)) : at;
    }
    set currentTime(time) {
        store(this).at = time === null ? null : +time;
        goOn(this, store(this).state === 'idle' ? 'paused' : store(this).state);
    }
    get playbackRate() { return store(this).rate; }
    set playbackRate(rate) { this.updatePlaybackRate(rate); }
    get timeline() { return timeline; }
    get ready() { return Promise.resolve(this); }
    get finished() { return store(this).finished.promise; }
    play() {
        const data = store(this), end = endOf(this), at = this.currentTime;
        if (data.state === 'finished')
            data.finished = unsettled();
        data.at = at === null || (data.rate > 0 ? at >= end : at <= 0) ? (data.rate > 0 ? 0 : end) : at;
        goOn(this, 'running');
    }
    pause() {
        store(this).at = this.currentTime ?? 0;
        goOn(this, 'paused');
    }
    reverse() {
        this.updatePlaybackRate(-store(this).rate);
        this.play();
    }
    updatePlaybackRate(rate) {
        store(this).at = this.currentTime;
        store(this).rate = +rate;
        goOn(this, store(this).state);
    }
    finish() {
        const data = store(this), end = endOf(this);
        if (!data.rate || (data.rate > 0 && end === Infinity))
            fail('InvalidStateError', "Failed to execute 'finish' on 'Animation': Cannot finish Animation with an infinite target effect end.");
        const at = data.at = data.rate > 0 ? end : 0;
        goOn(this, 'finished');
        data.finished.resolve(this);
        later(() => fire(this, 'finish', { currentTime: at, timelineTime: native.clock() }, window.AnimationPlaybackEvent));
    }
    cancel() {
        const data = store(this), was = data.state;
        data.at = null;
        goOn(this, 'idle');
        if (was === 'idle')
            return;
        if (was !== 'finished')
            data.finished.reject(new DOMException('The user aborted a request.', 'AbortError'));
        data.finished = unsettled();
        later(() => fire(this, 'cancel', { currentTime: null, timelineTime: native.clock() }, window.AnimationPlaybackEvent));
    }
    persist() {}
    commitStyles() {
        const { target } = store(store(this).effect ?? {});
        for (const [name, value] of lastLook(this))
            target.style.setProperty(name, value);
    }
}
const unsettled = () => { const made = Promise.withResolvers(); made.promise.catch(nothing); return made; };
const timingOf = animation => store(animation).effect?.getTiming() ?? { delay: 0, endDelay: 0, duration: 0, iterations: 1 };
const endOf = animation => { const { delay, endDelay, duration, iterations } = timingOf(animation); return Math.max(delay + (+duration ? duration * iterations : 0) + endDelay, 0); };
const moving = new Set();        // those that aren't over yet

function goOn(animation, state) {
    const data = store(animation), left = (data.rate > 0 ? endOf(animation) - data.at : data.at) / Math.abs(data.rate), turn = data.turn = {};
    data.state = state;
    data.since = native.clock();
    moving[state === 'running' || state === 'paused' ? 'add' : 'delete'](animation);
    if (state === 'running' && left < 1e9)
        later(() => { if (data.turn === turn) animation.finish(); }, left);
    const { target } = store(data.effect ?? {}), { fill, iterations } = timingOf(animation);
    if (!target)
        return;
    const before = store(target).moves ?? [], others = before.filter(one => one !== animation);
    const shows = (state === 'running' && iterations !== Infinity) || (state === 'finished' && /^(forwards|both)$/.test(fill));
    store(target).moves = shows ? [...others, animation] : others;
    if (shows || before.length !== others.length)
        native.hide(target, 'MOVED', store(target).moves.map(one => lastLook(one).map(([name, value]) => `${name}: ${value}`).join(';')).join(';') || null);
}

// What it leads to: [[name, value], ...]
function lastLook(animation) {
    const { frames } = store(store(animation).effect), { direction, iterations } = timingOf(animation);
    const isBack = (/reverse/.test(direction) !== (/alternate/.test(direction) && iterations % 2 === 0)) !== store(animation).rate < 0;
    const only = value => !Array.isArray(value) ? (isBack ? undefined : value) : value[isBack ? 0 : value.length - 1];
    const last = Array.isArray(frames) ? (isBack && frames.length < 2 ? {} : only(frames)) : Object.fromEntries(Object.entries(frames ?? {}).map(([name, value]) => [name, only(value)]));
    return Object.entries(last ?? {}).filter(([name, value]) => value !== undefined && value !== null && !/^(offset|easing|composite|computedOffset)$/.test(name))
        .map(([name, value]) => [name.startsWith('--') ? name : name.replace(/^css(?=[FO])/, '').replace(/^[FO]/, one => one.toLowerCase()).replace(/[A-Z]/g, one => `-${one.toLowerCase()}`), `${value}`]);
}
giveHandlers(Animation.prototype, ['cancel']);
defineProperty(Animation.prototype, 'onfinish', { get() { return handlerOf(this, 'finish'); }, set(callback) { setHandler(this, 'finish', callback); }, enumerable: true, configurable: true });
class AnimationEffect {
    getTiming() { return { ...store(this).timing }; }
    getComputedTiming() {
        const { duration, iterations, delay, endDelay } = store(this).timing, activeDuration = +duration ? duration * iterations : 0;
        return { ...store(this).timing, duration: +duration || 0, activeDuration, endTime: delay + activeDuration + endDelay, localTime: null, progress: null, currentIteration: null };
    }
    updateTiming(timing) { assign(store(this).timing, timing); }
}
class KeyframeEffect extends AnimationEffect {
    constructor(target, frames, options) {
        super();
        const timing = isObject(options) ? options : { duration: options ?? 'auto' };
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
        const animation = new Animation(new KeyframeEffect(this, frames, options));
        store(animation).id = `${options?.id ?? ''}`;
        animation.play();
        return animation;
    },
    getAnimations(options) {
        return [...new Set([...store(this).moves ?? [], ...moving].filter(one => { const { target } = store(one.effect ?? {}); return target === this || (options?.subtree && this.contains(target)); }))];
    },
});
show(Document.prototype, { get timeline() { return timeline; }, getAnimations() { return [...moving]; } });

// Videos and sound. Pages can ask for them, but RYGAN can't play any.
class MediaError {}
class TimeRanges { get length() { return 0; } start() { fail('IndexSizeError', 'There are no ranges.'); } end() { this.start(); } }
class TextTrackList extends EventTarget { get length() { return 0; } }
share({ MediaError, TimeRanges, TextTrackList });
native.reflect(HTMLMediaElement.prototype, 'string', 'preload');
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
