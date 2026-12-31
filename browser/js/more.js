
// Everything else that pages expect from a browser.
const soon = (callback, ...args) => putTimer({ id: ++lastTimer, at: native.clock(), callback, args, delay: 0, repeats: false, nesting: 0 });
const constants = (proto, values) => {  // properties that never change
    for (const name in values)
        defineProperty(proto, name, { get() { return values[name]; }, enumerable: true, configurable: true });
};

class Crypto {
    constructor() { illegal(); }
    getRandomValues(view) {
        if (!isView(view) || view instanceof DataView || view instanceof Float32Array || view instanceof Float64Array)
            fail('TypeMismatchError', "Failed to execute 'getRandomValues' on 'Crypto': The provided ArrayBufferView is not an integer array type.");
        if (view.byteLength > 65536)
            fail('QuotaExceededError', `Failed to execute 'getRandomValues' on 'Crypto': The ArrayBufferView's byte length (${view.byteLength}) exceeds the number of bytes of entropy available via this API (65536).`);
        new Uint8Array(view.buffer, view.byteOffset, view.byteLength).set(native.random(view.byteLength));
        return view;
    }
    randomUUID() {
        const bytes = native.random(16);
        bytes[6] = bytes[6] & 15 | 64, bytes[8] = bytes[8] & 63 | 128;
        return Array.from(bytes, byte => byte.toString(16).padStart(2, '0')).join('').replace(/^(.{8})(.{4})(.{4})(.{4})/, '$1-$2-$3-$4-');
    }
}
const cryptoObject = create(Crypto.prototype);
class SubtleCrypto {             // shortcut: only fingerprints of data, which logins need. Add keys when a page that matters wants them
    constructor() { illegal(); }
    async digest(way, data) {
        const name = typeof way === 'object' ? way.name : `${way}`;
        return native.digest(name, new Uint8Array(bytesIn(data))) ?? fail('NotSupportedError', `Unrecognized name: ${name}`);
    }
}
for (const name of ['decrypt', 'deriveBits', 'deriveKey', 'encrypt', 'exportKey', 'generateKey', 'importKey', 'sign', 'unwrapKey', 'verify', 'wrapKey'])
    defineProperty(SubtleCrypto.prototype, name, { value: { async [name]() { fail('NotSupportedError', 'RYGAN can\'t do that yet.'); } }[name], writable: true, enumerable: true, configurable: true });
const isSafe = /^https:|^http:\/\/(localhost|127\.)/.test(location.href);
if (isSafe) {                    // like in other browsers, only pages that nobody can have changed on the way have it
    const subtle = create(SubtleCrypto.prototype);
    defineProperty(Crypto.prototype, 'subtle', { get() { return subtle; }, enumerable: true, configurable: true });
    share({ SubtleCrypto });
}
share({ Crypto });

// Messages between parts of a page. Each one is told on its own, a little later.
class MessagePort extends EventTarget {
    constructor() { super(); illegal(); }
    postMessage(message, options) {
        const { other, isClosed } = store(this), transfer = Array.isArray(options) ? options : options?.transfer ?? [];
        const data = structuredClone(message, { transfer });
        if (other && !isClosed)
            tellPort(other, data, transfer.filter(one => one instanceof MessagePort));
    }
    start() {
        const data = store(this);
        data.isOpen = true;
        for (const event of data.queue?.splice(0) ?? [])
            soon(() => dispatch(this, event, true));
    }
    close() { store(this).isClosed = true; }
    get onmessage() { return handlerOf(this, 'message'); }
    set onmessage(callback) {
        setHandler(this, 'message', callback);
        this.start();
    }
}
function tellPort(port, data, ports) {
    const known = store(port), event = new MessageEvent('message', { data, ports });
    if (known.isOpen)
        soon(() => known.isClosed || dispatch(port, event, true));
    else
        (known.queue ||= []).push(event);
}
giveHandlers(MessagePort.prototype, ['messageerror']);
class MessageChannel {
    constructor() {
        const [a, b] = [create(MessagePort.prototype), create(MessagePort.prototype)];
        store(a).other = b, store(b).other = a;
        assign(store(this), { port1: a, port2: b });
    }
    get port1() { return store(this).port1; }
    get port2() { return store(this).port2; }
}
const channels = new Set();      // shortcut: only this page can hear them, because there's only one at a time
class BroadcastChannel extends EventTarget {
    constructor(name) {
        super();
        store(this).name = `${name}`;
        channels.add(this);
    }
    get name() { return store(this).name; }
    postMessage(message) {
        const data = structuredClone(message);
        for (const other of channels)
            if (other !== this && other.name === this.name)
                soon(() => fire(other, 'message', { data, origin: location.origin }, MessageEvent));
    }
    close() { channels.delete(this); }
}
giveHandlers(BroadcastChannel.prototype, ['message', 'messageerror']);
share({ MessagePort, MessageChannel, BroadcastChannel });

// What someone copies, pastes or drags.
class DataTransfer {
    constructor() { assign(store(this), { values: new Map(), files: [], dropEffect: 'none', effectAllowed: 'none' }); }
    get dropEffect() { return store(this).dropEffect; }
    set dropEffect(value) { store(this).dropEffect = value; }
    get effectAllowed() { return store(this).effectAllowed; }
    set effectAllowed(value) { store(this).effectAllowed = value; }
    get types() { return freeze([...store(this).values.keys(), ...(store(this).files.length ? ['Files'] : [])]); }
    get files() { return fileList([...store(this).files]); }
    get items() {
        const { values, files } = store(this), item = (kind, type, more) => assign(create(DataTransferItem.prototype), { kind, type, getAsString() {}, getAsFile: () => null, ...more });
        const list = listOf(DataTransferItemList.prototype, () => [...keys(Object.fromEntries(values)).map(type => item('string', type, { getAsString: callback => soon(callback, this.getData(type)) })),
            ...files.map(file => item('file', file.type, { getAsFile: () => file }))]);
        store(list).transfer = this;
        return list;
    }
    getData(type) { return store(this).values.get(typeOfData(type)) ?? ''; }
    setData(type, text) { store(this).values.set(typeOfData(type), `${text}`); }
    clearData(type) {
        if (type === undefined)
            store(this).values.clear();
        else
            store(this).values.delete(typeOfData(type));
    }
    setDragImage() {}
}
const typeOfData = type => ({ text: 'text/plain', url: 'text/uri-list' }[`${type}`.toLowerCase()] ?? `${type}`.toLowerCase());
class DataTransferItem {}
class DataTransferItemList {
    add(data, type) {
        const { transfer } = store(this);
        if (data instanceof File)
            store(transfer).files.push(data);
        else
            transfer.setData(type, data);
        return this[this.length - 1];
    }
    clear() {
        const { values, files } = store(store(this).transfer);
        values.clear();
        files.length = 0;
    }
}
class ClipboardItem {
    constructor(items) { store(this).items = { ...items }; }
    get types() { return freeze(keys(store(this).items)); }
    async getType(type) {
        const item = await store(this).items[type];
        return typeof item === 'string' ? new Blob([item], { type }) : item ?? fail('NotFoundError', 'The type was not found');
    }
    static supports(type) { return type === 'text/plain'; }
}
class Clipboard extends EventTarget {
    constructor() { super(); illegal(); }
    async writeText(text) { native.copy(`${text}`); }
    async write(items) {
        for (const item of items)
            if (item.types.includes('text/plain'))
                native.copy(await (await item.getType('text/plain')).text());
    }
    async readText() { fail('NotAllowedError', "Failed to execute 'readText' on 'Clipboard': Read permission denied."); }  // only Ctrl+V does that
    async read() { fail('NotAllowedError', "Failed to execute 'read' on 'Clipboard': Read permission denied."); }
}
share({ DataTransfer, DataTransferItem, DataTransferItemList, ClipboardItem, Clipboard });

// What this browser is, and what it can do.
class PluginArray { get length() { return 0; } item() { return null; } namedItem() { return null; } refresh() {} }
class MimeTypeArray { get length() { return 0; } item() { return null; } namedItem() { return null; } }
for (const kind of [PluginArray, MimeTypeArray])
    defineProperty(kind.prototype, Symbol.iterator, { value: listValues, writable: true, configurable: true });
class PermissionStatus extends EventTarget { get state() { return store(this).state; } get name() { return store(this).name; } get onchange() { return handlerOf(this, 'change'); } set onchange(callback) { setHandler(this, 'change', callback); } }
class Permissions {
    async query({ name }) {
        const status = create(PermissionStatus.prototype);
        assign(store(status), { name, state: name === 'clipboard-write' ? 'granted' : 'denied' });
        return status;
    }
}
class Geolocation {
    getCurrentPosition(done, failed) { soon(() => failed?.({ code: 1, message: 'User denied Geolocation', PERMISSION_DENIED: 1, POSITION_UNAVAILABLE: 2, TIMEOUT: 3 })); }
    watchPosition(done, failed) {
        this.getCurrentPosition(done, failed);
        return 1;
    }
    clearWatch() {}
}
class StorageManager {
    async estimate() { return { quota: 5 << 20, usage: 0 }; }
    async persist() { return false; }
    async persisted() { return false; }
}
class UserActivation { get isActive() { return native.clock() - mouse.usedAt < 5000; } get hasBeenActive() { return mouse.usedAt > 0; } }
class Navigator {
    constructor() { illegal(); }
    javaEnabled() { return false; }
    sendBeacon(address, value) {
        need(arguments.length, 1, "sendBeacon' on 'Navigator");
        return sendBeacon(address, value);
    }
    vibrate() { return false; }
    getGamepads() { return []; }
    registerProtocolHandler() {}
    unregisterProtocolHandler() {}
}
const agent = 'Mozilla/5.0 (compatible)';  // the same as in kernel/web.c
constants(Navigator.prototype, { userAgent: agent, appVersion: agent.slice(8), appName: 'Netscape', appCodeName: 'Mozilla', platform: 'Linux x86_64', product: 'Gecko', productSub: '20030107',
    vendor: '', vendorSub: '', language: 'en-US', languages: freeze(['en-US', 'en']), onLine: true, cookieEnabled: true, hardwareConcurrency: 1, maxTouchPoints: 0, webdriver: false, doNotTrack: null,
    pdfViewerEnabled: false, plugins: create(PluginArray.prototype), mimeTypes: create(MimeTypeArray.prototype), clipboard: create(Clipboard.prototype), permissions: create(Permissions.prototype),
    geolocation: create(Geolocation.prototype), storage: create(StorageManager.prototype), userActivation: create(UserActivation.prototype) });
const navigator = create(Navigator.prototype);
share({ Navigator, PluginArray, MimeTypeArray, Permissions, PermissionStatus, Geolocation, StorageManager, UserActivation });

// How long things take.
class PerformanceEntry {
    toJSON() { return { name: this.name, entryType: this.entryType, startTime: this.startTime, duration: this.duration }; }
}
for (const name of ['name', 'entryType', 'startTime', 'duration'])
    defineProperty(PerformanceEntry.prototype, name, { get() { return store(this)[name]; }, enumerable: true, configurable: true });
class PerformanceMark extends PerformanceEntry {
    constructor(name, options) { return performanceMark(name, options); }
    get detail() { return store(this).detail; }
}
class PerformanceMeasure extends PerformanceEntry { get detail() { return store(this).detail; } }
class PerformanceResourceTiming extends PerformanceEntry {}
class PerformanceNavigationTiming extends PerformanceResourceTiming {}
const entries = [], performanceObservers = new Set(), timeOrigin = Date.now() - native.clock();
function entryOf(kind, name, entryType, startTime, duration, detail) {
    const entry = create(kind.prototype);
    assign(store(entry), { name: `${name}`, entryType, startTime, duration, detail });
    return entry;
}
const performanceMark = (name, options) => entryOf(PerformanceMark, name, 'mark', options?.startTime ?? native.clock(), 0, options?.detail ?? null);
function noteEntry(entry) {
    entries.push(entry);
    for (const observer of performanceObservers) {
        const data = store(observer);
        if (!data.types.has(entry.entryType))
            continue;
        if (!data.records.length)
            soon(() => tellPerformance(observer));
        data.records.push(entry);
    }
    return entry;
}
function tellPerformance(observer) {
    const records = observer.takeRecords();
    if (records.length)
        call(store(observer).callback, observer, [entryList(records), observer]);
}
const pickEntries = (all, name, type) => all.filter(entry => (name === undefined || entry.name === name) && (type === undefined || entry.entryType === type)).sort((a, b) => a.startTime - b.startTime);
const entryList = all => assign(create(PerformanceObserverEntryList.prototype), {
    getEntries: () => pickEntries(all), getEntriesByType: type => pickEntries(all, undefined, type), getEntriesByName: (name, type) => pickEntries(all, name, type) });
class PerformanceObserverEntryList {}
class PerformanceObserver {
    constructor(callback) { assign(store(this), { callback, types: new Set(), records: [] }); }
    static get supportedEntryTypes() { return freeze(['mark', 'measure', 'navigation']); }
    observe({ type, entryTypes = [type], buffered = false } = {}) {
        for (const one of entryTypes)
            store(this).types.add(one);
        performanceObservers.add(this);
        if (buffered && pickEntries(entries, undefined, type).length) {
            store(this).records.push(...pickEntries(entries, undefined, type));
            soon(() => tellPerformance(this));
        }
    }
    disconnect() { performanceObservers.delete(this); }
    takeRecords() { return store(this).records.splice(0); }
}
class Performance extends EventTarget {
    constructor() { super(); illegal(); }
    get timeOrigin() { return timeOrigin; }
    now() { return native.clock(); }
    mark(name, options) { return noteEntry(performanceMark(name, options)); }
    measure(name, from, to) {
        const wants = isObject(from) ? from : { start: from, end: to };
        const timeOf = (what, usual) => what === undefined ? usual : typeof what === 'number' ? what : pickEntries(entries, `${what}`, 'mark').pop()?.startTime
            ?? fail('SyntaxError', `Failed to execute 'measure' on 'Performance': The mark '${what}' does not exist.`);
        const end = wants.end === undefined && wants.duration !== undefined ? timeOf(wants.start, 0) + wants.duration : timeOf(wants.end, native.clock());
        const start = wants.start === undefined && wants.duration !== undefined ? end - wants.duration : timeOf(wants.start, 0);
        return noteEntry(entryOf(PerformanceMeasure, name, 'measure', start, end - start, wants.detail ?? null));
    }
    clearMarks(name) { dropEntries('mark', name); }
    clearMeasures(name) { dropEntries('measure', name); }
    clearResourceTimings() {}
    setResourceTimingBufferSize() {}
    getEntries() { return pickEntries(entries); }
    getEntriesByType(type) { return pickEntries(entries, undefined, `${type}`); }
    getEntriesByName(name, type) { return pickEntries(entries, `${name}`, type); }
    get timing() { return assign(create(PerformanceTiming.prototype), Object.fromEntries(timingNames.map(name => [name, Math.round(timeOrigin + (times[name] ?? 0))]))); }
    get navigation() { return { type: 0, redirectCount: 0 }; }
    toJSON() { return { timeOrigin, timing: this.timing, navigation: this.navigation }; }
}
const timingNames = ['navigationStart', 'redirectStart', 'redirectEnd', 'fetchStart', 'domainLookupStart', 'domainLookupEnd', 'connectStart', 'connectEnd', 'secureConnectionStart', 'requestStart',
    'responseStart', 'responseEnd', 'unloadEventStart', 'unloadEventEnd', 'domLoading', 'domInteractive', 'domContentLoadedEventStart', 'domContentLoadedEventEnd', 'domComplete', 'loadEventStart', 'loadEventEnd'];
const times = {};                // when the page got there
class PerformanceTiming {}
const dropEntries = (type, name) => {
    for (let i = entries.length; i--;)
        if (entries[i].entryType === type && (name === undefined || entries[i].name === name))
            entries.splice(i, 1);
};
const performance = create(Performance.prototype);
share({ PerformanceEntry, PerformanceMark, PerformanceMeasure, PerformanceResourceTiming, PerformanceNavigationTiming, PerformanceObserver, PerformanceObserverEntryList, Performance, PerformanceTiming });
entries.push(entryOf(PerformanceNavigationTiming, location.href, 'navigation', 0, 0));
for (const name of timingNames)
    defineProperty(PerformanceNavigationTiming.prototype, name, { get() { return times[name] ?? 0; }, enumerable: true, configurable: true });
constants(PerformanceNavigationTiming.prototype, { type: 'navigate', redirectCount: 0, transferSize: 0, encodedBodySize: 0, decodedBodySize: 0, initiatorType: 'navigation', nextHopProtocol: 'http/1.1' });

// Another window of the browser. shortcut: the two pages can't talk to each other, until a website needs that.
function openWindow(address) {
    const to = readURL(`${address}`, readURL(document.baseURI));
    if (/^https?:$/.test(to?.scheme))
        native.openWindow(writeURL(to));
    else
        goTo(address, 'assign');
}
const openedWindow = () => {
    const place = { get href() { return 'about:blank'; }, set href(address) { openWindow(address); }, assign: openWindow, replace: openWindow, toString() { return this.href; } };
    return { closed: false, opener: window, name: '', document: document.implementation.createHTMLDocument(''), focus() {}, blur() {}, postMessage() {}, moveTo() {}, resizeTo() {},
        addEventListener() {}, removeEventListener() {}, close() { this.closed = true; }, get location() { return place; }, set location(address) { openWindow(address); } };
};
let openedAt = -Infinity;        // by the click or key from then
class BarProp { get visible() { return true; } }
show(window, {
    alert(message = '') { native.ask(0, `${message}`, ''); },
    confirm(message = '') { return native.ask(1, `${message}`, ''); },
    prompt(message = '', usual = '') {
        const answer = native.ask(2, `${message}`, `${usual}`);
        return answer === false ? null : answer;
    },
    print() {}, focus() {}, blur() {}, close() {}, stop() {}, moveTo() {}, moveBy() {}, resizeTo() {}, resizeBy() {}, captureEvents() {}, releaseEvents() {},
    open(address = '', target = '') {
        const isHere = /^_(self|parent|top)$/i.test(target), hasPlace = `${address}` && `${address}` !== 'about:blank';
        if (!isHere && !(mouse.usedAt > openedAt && navigator.userActivation.isActive))
            return null;         // nobody wants that window
        if (hasPlace)
            (isHere ? goTo : openWindow)(address, 'assign');
        openedAt = isHere ? openedAt : mouse.usedAt;
        return isHere ? window : openedWindow();
    },
    postMessage(message, options, transfer) {
        const wants = isObject(options) ? options : { targetOrigin: options, transfer };
        const target = `${wants.targetOrigin ?? '/'}`, data = structuredClone(message, { transfer: wants.transfer ?? [] }), url = target === '*' || target === '/' ? null : readURL(target);
        if (target !== '*' && target !== '/' && !url)
            fail('SyntaxError', `Failed to execute 'postMessage' on 'Window': Invalid target origin '${target}' in a call to 'postMessage'.`);
        if (!url || originOf(url) === location.origin)
            soon(() => fire(window, 'message', { data, origin: location.origin, source: window, ports: (wants.transfer ?? []).filter(one => one instanceof MessagePort) }, MessageEvent));
    },
    get crypto() { return cryptoObject; }, get navigator() { return navigator; }, get clientInformation() { return navigator; }, get performance() { return performance; },
    set performance(value) { defineProperty(window, 'performance', { value, writable: true, enumerable: true, configurable: true }); },
    get closed() { return false; }, get length() { return document.getElementsByTagName('iframe').length; }, get frameElement() { return null; }, get isSecureContext() { return isSafe; },
    get crossOriginIsolated() { return false; }, get external() { return {}; },
});
assign(window, { name: '', opener: null, status: '', event: undefined });
for (const name of ['locationbar', 'menubar', 'personalbar', 'scrollbars', 'statusbar', 'toolbar'])
    defineProperty(window, name, { value: create(BarProp.prototype), writable: true, enumerable: true, configurable: true });
delete window.SharedArrayBuffer;
