
// The document, and what belongs to its window.
class Document extends Node {
    constructor() { return plainDocument(new.target.prototype, 'application/xml'); }
    get title() { return (this.querySelector('title')?.textContent ?? '').replace(/[ \t\n\r\f]+/g, ' ').replace(/^ | $/g, ''); }
    set title(text) {
        const title = this.querySelector('title') ?? this.head?.appendChild(this.createElement('title'));
        if (title)
            title.textContent = text;
    }
    get URL() { return this === document ? location.href : store(this).address ?? 'about:blank'; }
    get documentURI() { return this.URL; }
    get baseURI() { return native.base(); }
    get compatMode() { return native.age() === 2 ? 'BackCompat' : 'CSS1Compat'; }
    get characterSet() { return this === document ? native.encoding() : 'UTF-8'; }
    get charset() { return this.characterSet; }
    get inputEncoding() { return this.characterSet; }
    get contentType() { return store(this).contentType ?? 'text/html'; }
    get defaultView() { return this === document ? window : store(this).frame?.window ?? null; }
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
    get hidden() { return isLeft; }
    get visibilityState() { return isLeft ? 'hidden' : 'visible'; }
    get webkitHidden() { return isLeft; }
    get webkitVisibilityState() { return this.visibilityState; }
    get prerendering() { return false; }
    get anchors() { return this.querySelectorAll('a[name]'); }
    get applets() { return this.getElementsByTagName('applet'); }
    get plugins() { return this.embeds; }
    get scrollingElement() { return native.age() === 2 ? this.body : this.documentElement; }
    get activeElement() { return this === document ? native.seenFrom(native.focused(), this) ?? this.body ?? this.documentElement : this.body; }
    get implementation() {
        const known = store(this);
        if (!known.implementation)
            store(known.implementation = create(DOMImplementation.prototype)).owner = this;
        return known.implementation;
    }
    get fullscreenElement() { return null; }
    get fullscreenEnabled() { return false; }
    get pointerLockElement() { return null; }
    get pictureInPictureElement() { return null; }
    hasFocus() { return true; }
    importNode(node, deep = false) {
        if (nodeKind(node) === 9 || native.host(node))
            fail('NotSupportedError', "Failed to execute 'importNode' on 'Document': The node provided is a document or a shadow root, which may not be imported.");
        const copy = node.cloneNode(deep);
        if (nodeKind(copy) && copy.ownerDocument !== this)
            native.own(copy, this);
        if (definitions.size)    // in a <template>, they were only names
            customElements.upgrade(copy);
        return copy;
    }
    adoptNode(node) {
        if (nodeKind(node) === 9)
            fail('NotSupportedError', "Failed to execute 'adoptNode' on 'Document': The node provided is of type '#document', which may not be adopted.");
        if (native.host(node))
            fail('HierarchyRequestError', "Failed to execute 'adoptNode' on 'Document': The node provided is a shadow root, which may not be adopted.");
        if (node instanceof Attr)
            node.ownerElement?.removeAttributeNode(node);
        else if (nodeKind(node) === 11)
            native.own(node, this);
        else
            node.remove(), native.own(node, this);
        return node;
    }
    createAttribute(name) {
        need(arguments.length, 1, 'createAttribute');
        return attributeOf(null, goodAttribute(store(this).contentType ? `${name}` : `${name}`.toLowerCase()), '');
    }
    createAttributeNS(space, name) {
        need(arguments.length, 2, 'createAttributeNS');
        const made = attributeOf(null, goodAttribute(`${name}`), ''), prefix = made.name.includes(':') ? made.name.split(':')[0] : made.name === 'xmlns' ? 'xmlns' : '';
        space = space ? `${space}` : null;
        if ((made.name.includes(':') && !space) || (prefix === 'xml' && space !== attributeSpaces.xml) || (prefix === 'xmlns') !== (space === attributeSpaces.xmlns))
            fail('NamespaceError', `The namespace URI provided ('${space ?? ''}') is not valid for the qualified name provided ('${name}').`);
        store(made).space = space;
        return made;
    }
    createCDATASection(text) {
        return this.contentType === 'text/html' ? fail('NotSupportedError', 'This operation is not supported for HTML documents.')
            : `${text}`.includes(']]>') ? fail('InvalidCharacterError', "String cannot contain ']]>' since that is the end delimiter of a CData section.") : this.createTextNode(text);
    }
    createProcessingInstruction(target, text) {
        if (!/^[a-z:_\u0080-\uffff][-a-z0-9.:_\u0080-\uffff]*$/i.test(target) || `${text}`.includes('?>'))
            fail('InvalidCharacterError', 'The target or the data of this processing instruction is not valid.');
        return this.createComment(`?${target} ${text}`);
    }
    createEvent(kind) {
        const name = { events: 'Event', htmlevents: 'Event', event: 'Event', mouseevents: 'MouseEvent', uievents: 'UIEvent', keyevents: 'KeyboardEvent',
            keyboardevent: 'KeyboardEvent', customevent: 'CustomEvent', mouseevent: 'MouseEvent', uievent: 'UIEvent', focusevent: 'FocusEvent',
            messageevent: 'MessageEvent', storageevent: 'StorageEvent', compositionevent: 'CompositionEvent', dragevent: 'DragEvent',
            hashchangeevent: 'HashChangeEvent', beforeunloadevent: 'BeforeUnloadEvent', svgevents: 'Event', textevent: 'CompositionEvent' }[`${kind}`.toLowerCase()];
        return name ? new eventClasses[name]('') : fail('NotSupportedError', `The provided event type ('${kind}') is invalid.`);
    }
    write(...texts) {
        if (this === document)
            native.write(texts.join(''));
        else
            writeInto(this, texts.join(''));
    }
    writeln(...texts) { this.write(...texts, '\n'); }
    open() {
        if (this === document)
            native.write('');
        else
            assign(store(this), { written: '' }), this.replaceChildren();
        return this;
    }
    close() { closeWritten(this); }
    queryCommandState() { return false; }
    exitFullscreen() { return Promise.reject(new TypeError('Not in fullscreen mode')); }
    exitPointerLock() {}
}
const goodAttribute = name => /^[^\0\t\n\f\r /=>]+$/.test(name) ? name : fail('InvalidCharacterError', `'${name}' is not a valid attribute name.`);
// One with nothing in it, where names are what they are.
function plainDocument(proto, contentType) {
    const made = Object.setPrototypeOf(native.document(''), proto);
    made.replaceChildren();
    store(made).contentType = contentType;
    defineProperty(made, 'createElement', { value: name => made.createElementNS(made.contentType === 'application/xhtml+xml' ? 'http://www.w3.org/1999/xhtml' : null, name), writable: true, configurable: true });
    return made;
}
class HTMLDocument extends Document {}
class XMLDocument extends Document {}
const eventClasses = { Event, CustomEvent, UIEvent, MouseEvent, KeyboardEvent, FocusEvent, MessageEvent, CompositionEvent, DragEvent, BeforeUnloadEvent,
    StorageEvent: window.StorageEvent, HashChangeEvent: window.HashChangeEvent };
class DOMImplementation {
    constructor() { illegal(); }
    hasFeature() { return true; }
    createHTMLDocument(title) {
        const made = native.document('<!doctype html><html><head></head><body></body></html>');
        if (title !== undefined)
            made.head.appendChild(made.createElement('title')).append(`${title}`);
        return made;
    }
    createDocument(space, name, doctype = null) {
        need(arguments.length, 2, 'createDocument');
        const kinds = { 'http://www.w3.org/1999/xhtml': 'application/xhtml+xml', 'http://www.w3.org/2000/svg': 'image/svg+xml' };
        const made = plainDocument(XMLDocument.prototype, kinds[space] ?? 'application/xml'), root = name === null || name === '' ? null : made.createElementNS(space, name);
        if (doctype)
            made.appendChild(doctype);
        if (root)
            made.appendChild(root);
        return made;
    }
    createDocumentType(name, publicId, systemId) {
        need(arguments.length, 3, 'createDocumentType');
        if (/[\0\t\n\f\r >]/.test(name))
            fail('InvalidCharacterError', `'${name}' is not a valid name.`);
        const made = native.doctype(name, publicId);
        store(made).systemId = `${systemId}`;
        native.own(made, store(this).owner);
        return made;
    }
}
share({ Document, HTMLDocument, XMLDocument, DOMImplementation });
giveHandlers(Document.prototype, [...handlerNames, 'readystatechange']);
for (const [kind, made] of [['document', HTMLDocument], ['text', Text], ['comment', Comment], ['doctype', DocumentType], ['fragment', DocumentFragment]])
    native.looks(kind, '', made.prototype);
const document = native.page();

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
            timer.at = Math.max(native.clock(), timer.at + Math.max(timer.delay, 4));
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
