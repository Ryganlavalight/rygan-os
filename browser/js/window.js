
// The document, and what belongs to its window.
class Document extends Node {
    constructor() { return native.document('<!doctype html><html><head></head><body></body></html>'); }
    get title() { return (this.querySelector('title')?.textContent ?? '').trim().replace(/[ \t\n\r\f]+/g, ' '); }
    set title(text) {
        const title = this.querySelector('title') ?? this.head?.appendChild(this.createElement('title'));
        if (title)
            title.textContent = text;
    }
    get URL() { return this === document ? location.href : 'about:blank'; }
    get documentURI() { return this.URL; }
    get baseURI() { return native.base(); }
    get compatMode() { return native.age() === 2 ? 'BackCompat' : 'CSS1Compat'; }
    get characterSet() { return 'UTF-8'; }
    get charset() { return 'UTF-8'; }
    get inputEncoding() { return 'UTF-8'; }
    get contentType() { return store(this).contentType ?? 'text/html'; }
    get defaultView() { return this === document ? window : null; }
    get readyState() { return this === document ? native.state() : 'complete'; }
    get currentScript() { return native.script(); }
    get referrer() {             // another website only says which one it is
        const from = readURL(native.from());
        return !from ? '' : originOf(from) === location.origin ? writeURL(from, false) : `${originOf(from)}/`;
    }
    get domain() { return location.hostname; }
    set domain(name) {}
    get lastModified() { return new Date().toLocaleString('en-US', { hour12: false }).replace(',', ''); }
    get dir() { return this.documentElement?.dir ?? ''; }
    set dir(value) { if (this.documentElement) this.documentElement.dir = value; }
    get designMode() { return 'off'; }
    get hidden() { return false; }
    get visibilityState() { return 'visible'; }
    get webkitHidden() { return false; }
    get webkitVisibilityState() { return 'visible'; }
    get prerendering() { return false; }
    get anchors() { return this.querySelectorAll('a[name]'); }
    get applets() { return this.getElementsByTagName('applet'); }
    get plugins() { return this.embeds; }
    get scrollingElement() { return native.age() === 2 ? this.body : this.documentElement; }
    get activeElement() { return this === document ? native.focused() ?? this.body ?? this.documentElement : this.body; }
    get implementation() { return implementation; }
    get fullscreenElement() { return null; }
    get fullscreenEnabled() { return false; }
    get pointerLockElement() { return null; }
    get pictureInPictureElement() { return null; }
    hasFocus() { return true; }
    getElementsByTagNameNS(space, name) { return this.getElementsByTagName(name); }
    importNode(node, deep = false) {
        const copy = node.cloneNode(deep);
        if (definitions.size)    // in a <template>, they were only names
            customElements.upgrade(copy);
        return copy;
    }
    adoptNode(node) {
        node.remove?.();
        return node;
    }
    createAttribute(name) { return attributeOf(null, `${name}`.toLowerCase(), ''); }
    createAttributeNS(space, name) { return attributeOf(null, `${name}`, ''); }
    createCDATASection(text) { return this.createTextNode(text); }
    createProcessingInstruction(target, text) { return this.createComment(`?${target} ${text}`); }
    createEvent(kind) {
        const name = { events: 'Event', htmlevents: 'Event', event: 'Event', mouseevents: 'MouseEvent', uievents: 'UIEvent', keyevents: 'KeyboardEvent',
            keyboardevent: 'KeyboardEvent', customevent: 'CustomEvent', mouseevent: 'MouseEvent', uievent: 'UIEvent', focusevent: 'FocusEvent',
            messageevent: 'MessageEvent', storageevent: 'StorageEvent', compositionevent: 'CompositionEvent', dragevent: 'DragEvent',
            hashchangeevent: 'HashChangeEvent', beforeunloadevent: 'BeforeUnloadEvent', svgevents: 'Event', textevent: 'CompositionEvent' }[`${kind}`.toLowerCase()];
        return name ? new eventClasses[name]('') : fail('NotSupportedError', `The provided event type ('${kind}') is invalid.`);
    }
    write(...texts) { native.write(texts.join('')); }
    writeln(...texts) { native.write(texts.join('') + '\n'); }
    open() {
        native.write('');
        return this;
    }
    close() {}
    queryCommandState() { return false; }
    exitFullscreen() { return Promise.reject(new TypeError('Not in fullscreen mode')); }
    exitPointerLock() {}
    getAnimations() { return []; }
}
class HTMLDocument extends Document {}
class XMLDocument extends Document {}
const eventClasses = { Event, CustomEvent, UIEvent, MouseEvent, KeyboardEvent, FocusEvent, MessageEvent, CompositionEvent, DragEvent, BeforeUnloadEvent,
    StorageEvent: window.StorageEvent, HashChangeEvent: window.HashChangeEvent };
class DOMImplementation {
    hasFeature() { return true; }
    createHTMLDocument(title) {
        const made = native.document('<!doctype html><html><head></head><body></body></html>');
        if (title !== undefined)
            made.head.appendChild(made.createElement('title')).textContent = title;
        return made;
    }
    createDocument(space, name) {
        const made = native.document('');
        made.replaceChildren(...name ? [made.createElementNS(space, name)] : []);
        return made;
    }
    createDocumentType(name) { return native.document(`<!doctype ${name}>`).doctype; }
}
const implementation = create(DOMImplementation.prototype);
share({ Document, HTMLDocument, XMLDocument, DOMImplementation });
giveHandlers(Document.prototype, handlerNames);
defineProperty(Document.prototype, 'onreadystatechange', { get() { return handlerOf(this, 'readystatechange'); },
    set(callback) { setHandler(this, 'readystatechange', callback); }, configurable: true, enumerable: true });
for (const [kind, made] of [['document', HTMLDocument], ['text', Text], ['comment', Comment], ['doctype', DocumentType], ['fragment', DocumentFragment]])
    native.looks(kind, '', made.prototype);
const document = native.root();

// The window is the global object. What it doesn't have itself, it finds in here: first the names of parts of the page.
class Window extends EventTarget {
    constructor() { super(); illegal(); }
}
Object.setPrototypeOf(Window.prototype, Object.setPrototypeOf(native.names(), EventTarget.prototype));
Object.setPrototypeOf(window, Window.prototype);
share({ Window });
delete window[Symbol.toStringTag];
giveHandlers(window, [...handlerNames, ...windowHandlerNames]);

// Timers. The next one that runs out comes first.
const timers = [];
let lastTimer = 0, nesting = 0;
function addTimer(callback, delay, args, repeats) {
    delay = Math.max(+delay || 0, nesting > 4 ? 4 : 0);
    const timer = { id: ++lastTimer, at: native.clock() + delay, callback, args, delay, repeats, nesting: nesting + 1 };
    putTimer(timer);
    return timer.id;
}
function putTimer(timer) {
    let place = timers.length;
    while (place && timers[place - 1].at > timer.at)
        place--;
    timers.splice(place, 0, timer);
    if (!place)
        native.wake(timer.at);
}
function dropTimer(id) {
    for (let i = 0; i < timers.length; i++)
        if (timers[i].id === id) {
            timers.splice(i, 1);
            return;
        }
    for (const timer of due)
        if (timer.id === id)
            timer.isGone = true;
}
let due = [];
function runTimers(now) {
    let count = 0;
    while (count < timers.length && timers[count].at <= now)
        count++;
    const before = due;
    due = timers.splice(0, count);
    for (const timer of due) {
        if (timer.isGone)
            continue;
        nesting = timer.nesting;
        if (timer.repeats)
            timer.at = Math.max(native.clock(), timer.at + timer.delay);
        if (typeof timer.callback === 'function')
            call(timer.callback, window, timer.args);
        else
            call(evaluate, undefined, [`${timer.callback}`]);
        nesting = 0;
        native.breathe();
        if (timer.repeats && !timer.isGone)
            putTimer(timer);
    }
    due = before;
}
const later = (callback, delay = 0) => addTimer(callback, delay, [], false);  // for the browser itself

// What wants to run before the page is painted again.
let frames = [], lastFrame = 0;
function runFrames(now) {
    const all = frames;
    frames = [];
    for (const frame of all) {
        if (frame.isGone)
            continue;
        call(frame.callback, window, [now]);
        native.breathe();
    }
}

show(window, {
    setTimeout(callback, delay, ...args) { return addTimer(callback, delay, args, false); },
    setInterval(callback, delay, ...args) { return addTimer(callback, delay, args, true); },
    clearTimeout(id) { dropTimer(id); },
    clearInterval(id) { dropTimer(id); },
    requestAnimationFrame(callback) {
        if (typeof callback !== 'function')
            throw new TypeError("Failed to execute 'requestAnimationFrame': parameter 1 is not of type 'Function'.");
        frames.push({ id: ++lastFrame, callback });
        native.wantsFrame();
        return lastFrame;
    },
    cancelAnimationFrame(id) {
        for (const frame of frames)
            if (frame.id === id)
                frame.isGone = true;
    },
    requestIdleCallback(callback, options) {
        return addTimer(() => callback({ didTimeout: false, timeRemaining: () => 10 }), 1, [], false);
    },
    cancelIdleCallback(id) { dropTimer(id); },
    queueMicrotask(callback) { Promise.resolve().then(() => { call(callback, undefined, []); }); },
    reportError(error) { report(error); },
});

const written = value => typeof value === 'string' ? value : value instanceof Error ? `${value.stack ? `${value}\n${value.stack}` : value}`
    : typeof value === 'function' ? `${value}` : typeof value === 'object' && value !== null ? nodeKind(value) ? value.outerHTML ?? value.nodeName : inspect(value) : String(value);
function inspect(value) {
    const seen = new Set();
    try {
        return JSON.stringify(value, (key, inner) => {
            if (typeof inner === 'bigint' || typeof inner === 'symbol' || typeof inner === 'function')
                return String(inner);
            if (typeof inner === 'object' && inner !== null) {
                if (seen.has(inner) || nodeKind(inner))
                    return nodeKind(inner) ? inner.nodeName : '[…]';
                seen.add(inner);
            }
            return inner;
        }) ?? String(value);
    } catch {
        return Object.prototype.toString.call(value);
    }
}
const say = (...values) => native.say(values.map(written).join(' '));
const counts = create(null), started = create(null);
const console = { log: say, info: say, debug: say, warn: say, error: say, dir: say, dirxml: say, table: say, group: say, groupCollapsed: say, groupEnd: nothing, clear: nothing,
    trace: (...values) => say(...values, new Error().stack), assert: (right, ...values) => { if (!right) say('Assertion failed:', ...values); },
    count: (name = 'default') => say(`${name}: ${counts[name] = (counts[name] || 0) + 1}`), countReset: (name = 'default') => { counts[name] = 0; },
    time: (name = 'default') => { started[name] = native.clock(); }, timeLog: (name = 'default') => say(`${name}: ${native.clock() - started[name]} ms`),
    timeEnd: (name = 'default') => say(`${name}: ${native.clock() - started[name]} ms`), timeStamp: nothing, profile: nothing, profileEnd: nothing };
defineProperty(window, 'console', { value: console, writable: true, configurable: true });
