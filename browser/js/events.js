
// Events: what happens on a page, and who wants to know.
class Event {
    #data;
    constructor(type, init) {
        need(arguments.length, 1, 'Event');
        this.#data = { type: `${type}`, target: null, current: null, phase: 0, path: [], stops: 0, isCanceled: false, isPassive: false, isTrusted: false,
                       isGoing: false, time: native.clock(), init: init === undefined || init === null ? {} : init };
        const wants = this.#data.init;
        this.#data.bubbles = !!wants.bubbles;
        this.#data.cancelable = !!wants.cancelable;
        this.#data.composed = !!wants.composed;
    }
    static data(event) { return event.#data; }
    static is(value) { return typeof value === 'object' && value !== null && #data in value; }
    get type() { return this.#data.type; }
    get target() { return this.#data.target; }
    get srcElement() { return this.#data.target; }
    get currentTarget() { return this.#data.current; }
    get eventPhase() { return this.#data.phase; }
    get bubbles() { return this.#data.bubbles; }
    get cancelable() { return this.#data.cancelable; }
    get composed() { return this.#data.composed; }
    get defaultPrevented() { return this.#data.isCanceled; }
    get isTrusted() { return this.#data.isTrusted; }
    get timeStamp() { return this.#data.time; }
    get returnValue() { return !this.#data.isCanceled; }
    set returnValue(value) {
        if (!value)
            this.preventDefault();
    }
    get cancelBubble() { return this.#data.stops > 0; }
    set cancelBubble(value) { this.#data.stops ||= value ? 1 : 0; }
    composedPath() {
        const { isGoing, path, current, hasInsides } = this.#data;
        return !isGoing ? [] : hasInsides ? path.filter(node => canSee(current, node)) : path.slice();
    }
    stopPropagation() { this.#data.stops ||= 1; }
    stopImmediatePropagation() { this.#data.stops = 2; }
    preventDefault() { this.#data.isCanceled ||= this.#data.cancelable && !this.#data.isPassive; }
    initEvent(type, bubbles = false, cancelable = false) {
        const data = this.#data;
        need(arguments.length, 1, 'initEvent');
        if (data.isGoing)
            return;
        data.type = `${type}`, data.bubbles = !!bubbles, data.cancelable = !!cancelable;
        data.isCanceled = data.isTrusted = false, data.stops = 0, data.target = null;
    }
}
const eventData = Event.data;
delete Event.data;
const isEvent = Event.is;
delete Event.is;
named(Event, 'NONE CAPTURING_PHASE AT_TARGET BUBBLING_PHASE');

// Most kinds of events only have more values. What a page doesn't give them is what's in here.
function eventKind(name, parent, values, methods = {}) {
    const kind = { [name]: class extends parent {
        constructor(...given) {
            super(...given);
            const data = eventData(this);
            for (const key in values) {
                const given = data.init[key], usual = values[key];
                data[key] = given === undefined ? typeof usual === 'function' ? usual() : usual
                    : typeof usual === 'number' ? +given : typeof usual === 'boolean' ? !!given : typeof usual === 'string' ? `${given}` : given;
            }
        }
    } }[name];
    for (const key in values)
        defineProperty(kind.prototype, key, { get() { return eventData(this)[key]; }, enumerable: true, configurable: true });
    show(kind.prototype, methods);
    return kind;
}
const withKeys = { ctrlKey: false, shiftKey: false, altKey: false, metaKey: false };
const modifiers = { getModifierState(key) { return { Control: this.ctrlKey, Shift: this.shiftKey, Alt: this.altKey, Meta: this.metaKey }[key] || false; } };
const start = names => function (type, bubbles, cancelable, ...rest) {  // like initMouseEvent()
    need(arguments.length, 1, 'initEvent');
    if (eventData(this).isGoing)
        return;
    this.initEvent(type, bubbles, cancelable);
    names.forEach((name, i) => { if (rest[i] !== undefined) eventData(this)[name] = rest[i]; });
};
const CustomEvent = eventKind('CustomEvent', Event, { detail: null }, { initCustomEvent: start(['detail']) });
const UIEvent = eventKind('UIEvent', Event, { view: null, detail: 0 }, { initUIEvent: start(['view', 'detail']), get which() { return eventData(this).which || 0; } });
const MouseEvent = eventKind('MouseEvent', UIEvent, { screenX: 0, screenY: 0, clientX: 0, clientY: 0, movementX: 0, movementY: 0, button: 0, buttons: 0,
    relatedTarget: null, ...withKeys }, { ...modifiers,
    initMouseEvent: start(['view', 'detail', 'screenX', 'screenY', 'clientX', 'clientY', 'ctrlKey', 'altKey', 'shiftKey', 'metaKey', 'button', 'relatedTarget']) });
show(MouseEvent.prototype, {
    get x() { return this.clientX; },
    get y() { return this.clientY; },
    get pageX() { return this.clientX + window.scrollX; },
    get pageY() { return this.clientY + window.scrollY; },
    get offsetX() { return this.clientX - placeOf(this.target).x; },
    get offsetY() { return this.clientY - placeOf(this.target).y; },
    get layerX() { return this.pageX; },
    get layerY() { return this.pageY; },
    get which() { return this.button + 1; },
});
const PointerEvent = eventKind('PointerEvent', MouseEvent, { pointerId: 0, width: 1, height: 1, pressure: 0, tangentialPressure: 0, tiltX: 0, tiltY: 0, twist: 0,
    altitudeAngle: Math.PI / 2, azimuthAngle: 0, pointerType: '', isPrimary: false },
    { getCoalescedEvents() { return eventData(this).init.coalescedEvents || []; }, getPredictedEvents() { return []; } });
const WheelEvent = eventKind('WheelEvent', MouseEvent, { deltaX: 0, deltaY: 0, deltaZ: 0, deltaMode: 0 }, {
    get wheelDelta() { return -1.2 * (this.deltaY || this.deltaX); }, get wheelDeltaX() { return -1.2 * this.deltaX; }, get wheelDeltaY() { return -1.2 * this.deltaY; } });
const DragEvent = eventKind('DragEvent', MouseEvent, { dataTransfer: null });
const KeyboardEvent = eventKind('KeyboardEvent', UIEvent, { key: '', code: '', location: 0, repeat: false, isComposing: false, charCode: 0, keyCode: 0, ...withKeys },
    { ...modifiers, get which() { return this.keyCode || this.charCode; }, initKeyboardEvent: start(['view', 'key', 'location', 'ctrlKey', 'altKey', 'shiftKey', 'metaKey']) });
const InputEvent = eventKind('InputEvent', UIEvent, { data: null, inputType: '', isComposing: false, dataTransfer: null }, { getTargetRanges() { return []; } });
const FocusEvent = eventKind('FocusEvent', UIEvent, { relatedTarget: null });
const CompositionEvent = eventKind('CompositionEvent', UIEvent, { data: '' });
const MessageEvent = eventKind('MessageEvent', Event, { data: null, origin: '', lastEventId: '', source: null, ports: () => [] });
const ErrorEvent = eventKind('ErrorEvent', Event, { message: '', filename: '', lineno: 0, colno: 0, error: undefined });
const PromiseRejectionEvent = eventKind('PromiseRejectionEvent', Event, { promise: undefined, reason: undefined });
const ProgressEvent = eventKind('ProgressEvent', Event, { lengthComputable: false, loaded: 0, total: 0 });
const BeforeUnloadEvent = eventKind('BeforeUnloadEvent', Event, {});
const ClipboardEvent = eventKind('ClipboardEvent', Event, { clipboardData: null });
share({ Event, CustomEvent, UIEvent, MouseEvent, PointerEvent, WheelEvent, DragEvent, KeyboardEvent, InputEvent, FocusEvent, CompositionEvent, MessageEvent, ErrorEvent,
    PromiseRejectionEvent, ProgressEvent, BeforeUnloadEvent, ClipboardEvent,
    HashChangeEvent: eventKind('HashChangeEvent', Event, { oldURL: '', newURL: '' }),
    PopStateEvent: eventKind('PopStateEvent', Event, { state: null, hasUAVisualTransition: false }),
    PageTransitionEvent: eventKind('PageTransitionEvent', Event, { persisted: false }),
    SubmitEvent: eventKind('SubmitEvent', Event, { submitter: null }),
    FormDataEvent: eventKind('FormDataEvent', Event, { formData: null }),
    FontFaceSetLoadEvent: eventKind('FontFaceSetLoadEvent', Event, { fontfaces: [] }),
    StorageEvent: eventKind('StorageEvent', Event, { key: null, oldValue: null, newValue: null, url: '', storageArea: null }),
    TransitionEvent: eventKind('TransitionEvent', Event, { propertyName: '', elapsedTime: 0, pseudoElement: '' }),
    AnimationEvent: eventKind('AnimationEvent', Event, { animationName: '', elapsedTime: 0, pseudoElement: '' }),
    AnimationPlaybackEvent: eventKind('AnimationPlaybackEvent', Event, { currentTime: null, timelineTime: null }),
    ToggleEvent: eventKind('ToggleEvent', Event, { oldState: '', newState: '' }),
    CloseEvent: eventKind('CloseEvent', Event, { wasClean: false, code: 0, reason: '' }),
    MediaQueryListEvent: eventKind('MediaQueryListEvent', Event, { media: '', matches: false }) });
named(WheelEvent, 'DOM_DELTA_PIXEL DOM_DELTA_LINE DOM_DELTA_PAGE');

// Who listens. A listener is { callback, isCapture, isOnce, isPassive, isGone, handler }, where handler is true for what's in onclick and so on.
function listenersOf(target, type) {
    const all = store(target).listeners ||= create(null);
    if (type === 'slotchange' && !all[type])
        native.listenToSlots(target);
    return all[type] ||= [];
}

function dropListener(target, type, callback, isCapture) {
    const list = listenersOf(target, type);
    for (let i = 0; i < list.length; i++)
        if (list[i].callback === callback && list[i].isCapture === isCapture && !list[i].handler) {
            list[i].isGone = true;
            list.splice(i, 1);
            return;
        }
}

class EventTarget {
    addEventListener(type, callback, options) {
        const target = this === undefined || this === null ? window : this;
        need(arguments.length, 2, 'addEventListener');
        const wants = isObject(options) ? options : { capture: options };
        const isCapture = !!wants.capture, isOnce = !!wants.once, { passive, signal } = wants;  // many pages find out this way which of them a browser knows
        if (signal === null)
            throw new TypeError("Failed to execute 'addEventListener' on 'EventTarget': Failed to read the 'signal' property from 'AddEventListenerOptions': Failed to convert value to 'AbortSignal'.");
        if (callback === null || callback === undefined || signal?.aborted)
            return;
        const list = listenersOf(target, `${type}`);
        for (let i = 0; i < list.length; i++)
            if (list[i].callback === callback && list[i].isCapture === isCapture && !list[i].handler)
                return;
        // Scrolling doesn't wait for those that listen to everything, unless they say so.
        const isPassive = passive ?? (/^(wheel|mousewheel|touchstart|touchmove)$/.test(type) && (target === window || target === document || target === document.documentElement || isBody(target)));
        list[list.length] = { callback, isCapture, isOnce, isPassive: !!isPassive, isGone: false, handler: false };
        if (signal)
            signal.addEventListener('abort', () => dropListener(target, `${type}`, callback, isCapture), { once: true });
    }
    removeEventListener(type, callback, options) {
        dropListener(this === undefined || this === null ? window : this, `${type}`, callback, !!(isObject(options) ? options.capture : options));
    }
    dispatchEvent(event) {
        if (!isEvent(event))
            throw new TypeError("Failed to execute 'dispatchEvent' on 'EventTarget': parameter 1 is not of type 'Event'.");
        const data = eventData(event);
        if (data.isGoing || !data.type)
            fail('InvalidStateError', 'The event is already being dispatched.');
        return dispatch(this === undefined || this === null ? window : this, event, false);
    }
}
share({ EventTarget });

// onclick and the like. In the HTML of a page they're texts, and the event gets them as functions once it needs them.
const handlerNames = ('abort animationcancel animationend animationiteration animationstart auxclick beforeinput beforematch beforetoggle blur cancel canplay canplaythrough '
    + 'change click close contextlost contextmenu contextrestored copy cuechange cut dblclick drag dragend dragenter dragleave dragover dragstart drop durationchange '
    + 'emptied ended error focus formdata gotpointercapture input invalid keydown keypress keyup load loadeddata loadedmetadata loadstart lostpointercapture mousedown '
    + 'mouseenter mouseleave mousemove mouseout mouseover mouseup mousewheel paste pause play playing pointercancel pointerdown pointerenter pointerleave pointermove '
    + 'pointerout pointerover pointerup progress ratechange reset resize scroll scrollend securitypolicyviolation seeked seeking select selectionchange selectstart '
    + 'slotchange stalled submit suspend timeupdate toggle transitioncancel transitionend transitionrun transitionstart volumechange waiting wheel').split(' ');
const windowHandlerNames = ('afterprint beforeprint beforeunload hashchange languagechange message messageerror offline online pagehide pageshow popstate rejectionhandled '
    + 'storage unhandledrejection unload').split(' ');
const ofWindow = new Set(['blur', 'error', 'focus', 'load', 'resize', 'scroll', ...windowHandlerNames]);

function setHandler(target, type, callback, isFirst) {
    const list = listenersOf(target, type), usable = isObject(callback);
    let entry = list.find(one => one.handler);
    if (!entry && usable) {
        entry = { isCapture: false, isOnce: false, isPassive: false, isGone: false, handler: true };
        if (isFirst)
            list.unshift(entry);
        else
            list.push(entry);
    }
    if (entry)
        entry.callback = usable ? callback : null;
}

// Makes a function from a text. What it finds by its name alone is what the part has, then its form, and then the document.
const evaluate = eval;
function compile(text, parameters, name, ...scopes) {
    const around = scopes.map((scope, i) => scope ? `with (this[${i}]) ` : '').join('');
    return evaluate(`(function () { ${around}return function ${name}(${parameters}) {\n${text}\n}; })`).call(scopes);
}

const isBody = target => target === document.body && target !== null;
const ownerOf = (target, type) => isBody(target) && ofWindow.has(type) ? window : target ?? window;  // <body onload="..."> is for the window

function handlerOf(target, type) {
    const holder = target === window ? ofWindow.has(type) ? document.body : null : nodeKind(target) === 1 ? target : null;
    const text = holder ? getAttribute(holder, `on${type}`) : null, texts = store(target).handlerTexts ||= create(null);
    if (text !== null && texts[type] !== text) {
        texts[type] = text;
        let made = null;
        try {
            made = target === window ? compile(text, type === 'error' ? 'event, source, lineno, colno, error' : 'event', `on${type}`)
                : compile(text, 'event', `on${type}`, document, target.form, target);
        } catch (error) {
            report(error);
        }
        setHandler(target, type, made, true);
    }
    const entry = listenersOf(target, type).find(one => one.handler);
    return entry ? entry.callback : null;
}

function giveHandlers(object, names) {
    for (const type of names)
        defineProperty(object, `on${type}`, { configurable: true, enumerable: true,
            get() { return handlerOf(ownerOf(this, type), type); },
            set(callback) { setHandler(ownerOf(this, type), type, callback); } });
}

// Where an event goes: from a part of the page up to the window, or only to other things like a timer that ran out. If it can come
// through parts with an inside of their own, there are two more lists: what each of them sees as its target and its related target.
function pathOf(target, type, isComposed, related) {
    if (!nodeKind(target))
        return [[target]];
    const lists = native.path(target, isComposed, related), last = lists[0].length - 1;
    if (lists[0][last] === document && type !== 'load') {
        lists[0][last + 1] = window;
        if (lists[1])
            lists[1][last + 1] = lists[1][last], lists[2][last + 1] = lists[2][last];
    }
    return lists;
}
function canSee(viewer, node) {  // or whether a closed inside is in the way
    for (let root; (root = native.root(node)) && native.host(root); node = native.host(root))
        if (native.shadowWays(root) & 1 && native.seenFrom(node, viewer === window ? document : viewer) !== node)
            return false;
    return true;
}

const oldNames = { animationstart: 'webkitAnimationStart', animationiteration: 'webkitAnimationIteration', animationend: 'webkitAnimationEnd', transitionend: 'webkitTransitionEnd' };
function tellListeners(target, event, data, isCapture) {
    if (nodeKind(target) === 1 ? !(ofWindow.has(data.type) && isBody(target)) : target === window)
        handlerOf(target, data.type);  // it may only be a text until now
    const known = Store.has(target) ? store(target).listeners : undefined, all = known && known[data.type];
    if (!all || !all.length) {
        const { type } = data, old = data.isTrusted && oldNames[type];
        if (old) {               // some pages only know what it was called before it became a standard
            data.type = old;
            tellListeners(target, event, data, isCapture);
            data.type = type;
        }
        return;
    }
    const list = all.slice();
    data.current = target;
    for (let i = 0; i < list.length && data.stops < 2; i++) {
        const { callback, isCapture: wantsCapture, isOnce, isPassive, isGone, handler } = list[i];
        if (isGone || !callback || wantsCapture !== isCapture)
            continue;
        if (isOnce)
            dropListener(target, data.type, callback, wantsCapture);
        const before = window.event;
        window.event = event;
        data.isPassive = isPassive;
        if (typeof callback === 'function') {
            const result = handler && data.type === 'error' && target === window && event instanceof ErrorEvent
                ? call(callback, target, [event.message, event.filename, event.lineno, event.colno, event.error]) : call(callback, target, [event]);
            if (handler && (data.type === 'error' && target === window ? result === true : result === false))
                event.preventDefault();
            else if (handler && data.type === 'beforeunload' && result !== undefined && result !== null)
                event.preventDefault();
        } else {
            running++;
            try {
                callback.handleEvent(event);
            } catch (error) {
                report(error);
            } finally {
                running--;
            }
        }
        data.isPassive = false;
        window.event = before;
        if (!running)
            native.breathe();
    }
}

function dispatch(target, event, isTrusted) {  // returns whether the browser should do what it usually does
    const data = eventData(event), related = data.relatedTarget, [path, targets, others] = pathOf(target, data.type, data.composed, related), last = path.length - 1;
    const tell = (i, isCapture) => {
        const isTarget = !i || (targets && targets[i] !== targets[i - 1]);
        if (!isTarget && !isCapture && !data.bubbles)
            return;
        data.phase = isTarget ? 2 : isCapture ? 1 : 3;
        if (targets) {
            data.target = targets[i];
            if (related)
                data.relatedTarget = others[i];
        }
        tellListeners(path[i], event, data, isCapture);
    };
    data.target = target;
    data.path = path;
    data.hasInsides = !!targets;
    data.isTrusted = isTrusted;
    data.isGoing = true;
    const undo = data.type === 'click' ? beforeClick(path, event) : null;
    for (let i = last; i >= 0 && !data.stops; i--)
        tell(i, true);
    for (let i = 0; i <= last && !data.stops; i++)
        tell(i, false);
    if (targets && last >= 0) {  // what happens in an inside stays there
        const isOver = node => node && native.host(native.root(node)) ? null : node;
        data.target = isOver(targets[last]);
        if (related)
            data.relatedTarget = isOver(others[last]);
    }
    data.isGoing = false;
    data.phase = data.stops = 0;
    data.current = null;
    if (undo)
        undo(data.isCanceled);
    return !data.isCanceled;
}
const fire = (target, type, init, kind = Event) => dispatch(target, new kind(type, init), true);
