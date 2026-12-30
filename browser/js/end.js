
// Names of modules can lead anywhere, if a page has a map for them.
const imports = {}, scopes = new Map();
const isAddress = name => /^(\.{0,2}\/|[a-z][a-z0-9+.-]*:)/i.test(name);
const wholeLink = (link, from) => { const url = readURL(link, readURL(from)); return url ? writeURL(url) : undefined; };
function addMap(text) {
    let map;
    try {
        map = JSON.parse(text);
    } catch (error) {
        report(error);
        return;
    }
    const base = document.baseURI, whole = list => Object.fromEntries(Object.entries(list ?? {}).map(([name, link]) => [isAddress(name) ? wholeLink(name, base) : name, wholeLink(`${link}`, base)]));
    assign(imports, whole(map.imports));
    for (const [scope, list] of Object.entries(map.scopes ?? {}))
        scopes.set(wholeLink(scope, base), whole(list));
}
function lookUp(list, name) {
    if (hasOwn(list, name))
        return list[name];
    const start = keys(list).filter(key => key.endsWith('/') && name.startsWith(key)).sort((a, b) => b.length - a.length)[0];
    return start === undefined ? undefined : wholeLink(name.slice(start.length), list[start]);
}
function resolve(from, name) {
    const link = isAddress(name) ? wholeLink(name, from) : undefined, wanted = link ?? name;
    for (const scope of [...scopes.keys()].sort((a, b) => b.length - a.length))
        if (from === scope || (scope.endsWith('/') && from.startsWith(scope))) {
            const found = lookUp(scopes.get(scope), wanted);
            if (found)
                return found;
        }
    return lookUp(imports, wanted) ?? link;
}

for (const name of ['window', 'self', 'frames', 'parent', 'top'])
    defineProperty(window, name, { value: window, writable: name === 'self', enumerable: true, configurable: name !== 'window' && name !== 'top' });
defineProperty(window, 'document', { get() { return document; }, enumerable: true });

// The functions that the browser calls, see script.h.
return {
    error: (type, error, promise) => report(error, type, promise),
    make_error: (message, name) => new DOMException(message, name),
    fire: (node, type) => {
        if (type === 'DOMContentLoaded') {
            times.domInteractive = times.domContentLoadedEventStart = native.clock();
            fire(document, 'readystatechange');
            fire(document, type, { bubbles: true });
            times.domContentLoadedEventEnd = native.clock();
        } else if (!node && type === 'load') {
            times.domComplete = times.loadEventStart = native.clock();
            fire(document, 'readystatechange');
            fire(window, type);
            times.loadEventEnd = native.clock();
            fire(window, 'pageshow', { persisted: false }, window.PageTransitionEvent);
        } else {
            fire(node ?? window, type);
        }
    },
    tick: now => {
        runTimers(now);
        return timers.length ? timers[0].at : Infinity;
    },
    frame: (now, isResized, parts) => {
        if (isResized) {
            fire(window, 'resize', { view: window }, UIEvent);
            fire(viewport, 'resize');
            lookAtQueries();
        }
        for (const part of parts)
            tellScrolled(part);
        runFrames(now);
    },
    look,
    resolve: (from, name) => name === undefined ? addMap(from) : resolve(from, name),
    changed,
    custom: (element, callback, ...args) => {
        if (callback === undefined)
            upgrade(element);
        else
            tellElement(element, callback, ...args, ...callback === 'attributeChangedCallback' ? [null] : []);
    },
    moved: (from, to, state) => {  // to another visit of the same page
        history_state = JSON.parse(state ?? 'null');
        fire(window, 'popstate', { state: history_state }, window.PopStateEvent);
        if (readURL(from)?.hash !== readURL(to)?.hash)
            fire(window, 'hashchange', { oldURL: from, newURL: to }, window.HashChangeEvent);
    },
    sheet: node => node ? sourceOfSheet(store(node).sheet) : document.adoptedStyleSheets.map(sourceOfSheet).join('\n'),
    input: (what, ...args) => inputs[what](...args),
};
})
