// Frames: pages inside of a page. shortcut: what's in them isn't loaded or shown yet. But scripts get a window and a document for each of
// them, so that they don't stumble. Those of other websites are closed, like in every browser.
const frameMessage = (made, message, options, transfer) => {
    const wants = isObject(options) ? options : { targetOrigin: options, transfer }, data = structuredClone(message, { transfer: wants.transfer ?? [] });
    if (made)
        soon(() => fire(made, 'message', { data, origin: location.origin, source: window, ports: (wants.transfer ?? []).filter(one => one instanceof MessagePort) }, MessageEvent));
};
function openFrame(element) {    // everything that isn't its own comes from the window around it
    const made = create(window), frame = { window: made }, inside = { closed: false, length: 0, opener: null, name: getAttribute(element, 'name') ?? '' };
    for (const name of ['window', 'self', 'frames'])
        inside[name] = made;
    for (const name in inside)
        defineProperty(made, name, { value: inside[name], writable: true, enumerable: true, configurable: true });
    show(made, {
        get document() { return frame.document; }, get parent() { return window; }, get top() { return window; }, get frameElement() { return element; },
        get location() { return frame.location; }, set location(address) {},
        postMessage(message, options, transfer) { frameMessage(made, message, options, transfer); },
    });
    return frame;
}
function closedFrame() {
    const refuse = (target, name) => fail('SecurityError', `Failed to read a named property '${String(name)}' from 'Window': Blocked a frame with origin "${location.origin}" from accessing a cross-origin frame.`);
    const inside = { closed: false, length: 0, opener: null, parent: window, top: window, close() {}, focus() {}, blur() {},
        location: freeze({ replace: nothing, get href() { return refuse(null, 'href'); }, set href(address) {} }),
        postMessage(message, options, transfer) { frameMessage(null, message, options, transfer); } };
    const made = new Proxy(inside, { get: (target, name) => hasOwn(target, name) || typeof name === 'symbol' || name === 'then' ? target[name] : refuse(target, name), set: (target, name) => name === 'location' || refuse(target, name) });
    inside.window = inside.self = inside.frames = made;
    return { window: made, document: null };
}
function frameOf(element) {
    if (!element.isConnected)
        return null;
    const known = store(element), source = hasAttribute(element, 'srcdoc') ? 'about:srcdoc' : getAttribute(element, 'src') ? linkOf(element, 'src') : 'about:blank';
    if (known.frame && known.frame.source === source)
        return known.frame;
    const url = readURL(source), isOpen = /^(about|blob|javascript):/i.test(source) || (url && originOf(url) === location.origin);
    const frame = known.frame = known.frame && !!known.frame.document === isOpen ? known.frame : isOpen ? openFrame(element) : closedFrame();
    frame.source = source;
    if (isOpen) {
        frame.document = native.document(source === 'about:srcdoc' ? getAttribute(element, 'srcdoc') : '<html><head></head><body></body></html>');
        frame.location = show({ href: source, assign() {}, replace() {}, reload() {}, toString: () => source }, addressParts(() => url ?? readURL('about:blank'), nothing));
        assign(store(frame.document), { frame, address: source });
    }
    return frame;
}
for (const kind of [HTMLIFrameElement, html.HTMLFrameElement])
    show(kind.prototype, { get contentWindow() { return frameOf(this)?.window ?? null; }, get contentDocument() { return frameOf(this)?.document ?? null; } });

// document.write() in there. The page as it was written until now is read again each time.
function writeInto(page, text) {
    const known = store(page);
    known.written = (known.written ?? '') + text;
    page.replaceChildren();
    page.append(...native.document(known.written).childNodes);
}
function closeWritten(page) {
    const known = store(page), element = known.frame?.window.frameElement;
    if (known.written !== undefined && element)
        later(() => fire(element, 'load'));
    known.written = undefined;
}
