
// Addresses, the way browsers read them: https://name:password@host:port/path?query#hash
const usualPorts = { 'http:': '80', 'https:': '443', 'ws:': '80', 'wss:': '443', 'ftp:': '21', 'file:': '' };
const isSpecial = scheme => hasOwn(usualPorts, scheme);
const percent = byte => (byte < 16 ? '%0' : '%') + byte.toString(16).toUpperCase();
function encode(text, signs, isOnPage) {  // those signs, and all that aren't usual letters, get numbers. A page can have its own numbers for some
    let done = '';
    for (const c of text) {
        const byte = c > '\x7f' && isOnPage ? native.encode(c) : 0;
        if (c > ' ' && c < '\x7f' && !signs.includes(c))
            done += c;
        else if (byte)
            done += byte > 0 ? percent(byte) : `%26%23${c.codePointAt(0)}%3B`;
        else
            for (const one of native.bytes(c))
                done += percent(one);
    }
    return done;
}
const inHash = '"<>`', inQuery = '"#<>', inPath = '"#<>?^`{}', inName = '"#<>?^`{}/:;=@[\\]|';

function toPunycode(label) {    // names with other letters, like "bücher", are xn--bcher-kva
    const all = [...label].map(c => c.codePointAt(0)), basic = all.filter(c => c < 128);
    let n = 128, delta = 0, bias = 72, done = basic.length, isFirst = true, out = String.fromCharCode(...basic) + (basic.length ? '-' : '');
    const digit = d => String.fromCharCode(d < 26 ? d + 97 : d + 22);
    while (done < all.length) {
        const next = Math.min(...all.filter(c => c >= n));
        delta += (next - n) * (done + 1);
        n = next;
        for (const c of all) {
            if (c < n)
                delta++;
            if (c !== n)
                continue;
            let q = delta;
            for (let k = 36; ; k += 36) {
                const t = k <= bias ? 1 : k >= bias + 26 ? 26 : k - bias;
                if (q < t)
                    break;
                out += digit(t + (q - t) % (36 - t));
                q = Math.floor((q - t) / (36 - t));
            }
            out += digit(q);
            delta = isFirst ? Math.floor(delta / 700) : delta >> 1;
            delta += Math.floor(delta / (done + 1));
            for (bias = 0; delta > 455; bias += 36)
                delta = Math.floor(delta / 35);
            bias += Math.floor(36 * delta / (delta + 38));
            delta = 0;
            isFirst = false;
            done++;
        }
        delta++, n++;
    }
    return `xn--${out}`;
}

function readNumber(text) {     // of an address like 0x7f.1
    if (text === '')
        return NaN;
    const isHex = /^0x/i.test(text), digits = isHex ? text.slice(2) : text;
    const base = isHex ? 16 : digits.length > 1 && digits[0] === '0' ? 8 : 10;
    return digits === '' ? 0 : (base === 16 ? /^[0-9a-f]+$/i : base === 8 ? /^[0-7]+$/ : /^\d+$/).test(digits) ? parseInt(digits, base) : NaN;
}

function readHost(text, scheme) {  // null if it can't be one
    if (text[0] === '[')
        return text.endsWith(']') ? readLongNumber(text.slice(1, -1)) : null;
    if (!isSpecial(scheme))
        return /[\0\t\n\r #/:<>?@[\\\]^|]/.test(text) ? null : encode(text, '');
    try {
        text = decodeURIComponent(text);
    } catch {
        return null;
    }
    text = text.normalize('NFKC').toLowerCase().replace(/[\u3002\uff0e\uff61]/g, '.').replace(/\u00ad/g, '');
    if (/[^\0-\x7f]/.test(text))
        text = text.split('.').map(label => /[^\0-\x7f]/.test(label) ? toPunycode(label) : label).join('.');
    if (text === '' || /[\0-\x20"#%/:<>?@[\\\]^`{|}\x7f]/.test(text))
        return null;
    const parts = text.split('.');
    if (parts.length > 1 && parts[parts.length - 1] === '')
        parts.pop();
    if (!/^(\d+|0x[0-9a-f]*)$/i.test(parts[parts.length - 1]))
        return text;
    const numbers = parts.map(readNumber), last = numbers.pop();
    if (numbers.length > 3 || numbers.some(n => !(n < 256)) || !(last < 256 ** (4 - numbers.length)))
        return null;
    const whole = numbers.reduce((sum, n, i) => sum + n * 256 ** (3 - i), last);
    return [24, 16, 8, 0].map(shift => Math.floor(whole / 2 ** shift) % 256).join('.');
}

function readLongNumber(text) {  // like ::1
    const four = /^(.*:)(\d+)\.(\d+)\.(\d+)\.(\d+)$/.exec(text);
    if (four) {
        if (four.slice(2).some(n => +n > 255))
            return null;
        text = `${four[1]}${(+four[2] * 256 + +four[3]).toString(16)}:${(+four[4] * 256 + +four[5]).toString(16)}`;
    }
    const halves = text.split('::'), sides = halves.map(half => half === '' ? [] : half.split(':'));
    const count = sides.reduce((sum, side) => sum + side.length, 0);
    if (halves.length > 2 || sides.some(side => side.some(part => !/^[0-9a-f]{1,4}$/i.test(part))) || (halves.length === 2 ? count > 7 : count !== 8))
        return null;
    const all = (halves.length === 2 ? [...sides[0], ...Array(8 - count).fill('0'), ...sides[1]] : sides[0]).map(part => parseInt(part, 16).toString(16));
    let best = 1, at = -1;       // the longest row of zeros gets left out
    for (let i = 0, start = 0; i <= 8; i++)
        if (all[i] !== '0') {
            if (i - start > best)
                best = i - start, at = start;
            start = i + 1;
        }
    return `[${at < 0 ? all.join(':') : `${all.slice(0, at).join(':')}::${all.slice(at + best).join(':')}`}]`;
}

function readPath(text, scheme, before = []) {
    const path = before.slice(), parts = (isSpecial(scheme) ? text.replaceAll('\\', '/') : text).split('/');
    parts.forEach((part, i) => {
        const isLast = i === parts.length - 1, plain = part.replace(/%2e/gi, '.');
        if (plain === '..') {
            if (path.length && !(scheme === 'file:' && path.length === 1 && /^[a-z]:$/i.test(path[0])))
                path.pop();
            if (isLast)
                path.push('');
        } else if (plain !== '.') {
            path.push(scheme === 'file:' && !path.length && /^[a-z][:|]$/i.test(part) ? `${part[0]}:` : encode(part, inPath));
        } else if (isLast) {
            path.push('');
        }
    });
    return path;
}

// Returns null if the text is no address. `base` is one that has been read already.
function readURL(text, base = null, isOnPage = false) {
    text = text.replace(/^[\0-\x20]+|[\0-\x20]+$/g, '').replace(/[\t\n\r]/g, '');
    const hashAt = text.indexOf('#'), hash = hashAt < 0 ? null : encode(text.slice(hashAt + 1), inHash);
    if (hashAt >= 0)
        text = text.slice(0, hashAt);
    const found = /^([a-z][a-z0-9+.-]*):/i.exec(text), queryAt = text.indexOf('?');
    const url = { scheme: found ? found[1].toLowerCase() + ':' : base?.scheme, user: '', password: '', host: null, port: '', path: [], query: null, hash };
    if (!url.scheme)
        return null;
    const special = isSpecial(url.scheme);
    if (queryAt >= 0 && queryAt > (found ? found[0].length - 1 : -1)) {
        url.query = encode(text.slice(queryAt + 1), special ? inQuery + "'" : inQuery, isOnPage && special);
        text = text.slice(0, queryAt);
    }
    let rest = found ? text.slice(found[0].length) : text;
    const slashes = /^[/\\]*/.exec(special ? rest : rest.replaceAll('\\', ' '))[0].length;
    if (found && !(special && base && base.scheme === url.scheme && slashes === 0 && url.scheme !== 'file:')) {
        if (!special && slashes < 2) {
            if (slashes)
                url.path = readPath(rest.slice(1), url.scheme);
            else
                url.path = encodeOpaque(rest, url);
            return url;
        }
    } else {
        if (typeof base?.path === 'string')
            return !found && text === '' && url.query === null && hashAt >= 0 ? { ...base, hash } : null;
        if (slashes < 2 && !(special && url.scheme !== 'file:' && slashes >= 2)) {
            for (const name of ['user', 'password', 'host', 'port'])
                url[name] = base[name];
            if (slashes) {
                url.path = readPath(rest.slice(1), url.scheme);
            } else if (rest === '') {
                url.path = base.path.slice();
                url.query ??= base.query;
            } else {
                url.path = readPath(rest, url.scheme, base.path.slice(0, -1));
            }
            return url;
        }
    }
    if (url.scheme === 'file:') {
        const end = slashes >= 2 ? rest.slice(2).search(/[/\\]/) : 0, host = slashes === 2 ? end < 0 ? rest.slice(2) : rest.slice(2, 2 + end) : '';
        const isDrive = /^[a-z][:|]$/i.test(host);
        url.host = host === '' || isDrive ? '' : readHost(host, url.scheme);
        if (url.host === null)
            return null;
        url.host = url.host === 'localhost' ? '' : url.host;
        url.path = readPath((isDrive ? rest.slice(2) : slashes === 2 ? end < 0 ? '' : rest.slice(2 + end) : rest.slice(Math.max(0, slashes - 1))).replace(/^[/\\]/, ''), url.scheme);
        return url;
    }
    rest = rest.slice(special ? slashes : 2);
    const end = rest.search(special ? /[/\\]/ : /\//), authority = end < 0 ? rest : rest.slice(0, end), nameEnd = authority.lastIndexOf('@');
    if (nameEnd >= 0) {
        const [, user, password] = /^([^:]*):?([^]*)$/.exec(authority.slice(0, nameEnd));
        url.user = encode(user, inName), url.password = encode(password, inName);
    }
    const place = /^(\[[^\]]*\]|[^:]*)(?::(\d*))?$/.exec(authority.slice(nameEnd + 1));
    if (!place || (place[1] === '' && (special || nameEnd >= 0 || place[2])) || +place[2] > 65535)
        return null;
    url.host = place[1] === '' ? '' : readHost(place[1], url.scheme);
    if (url.host === null)
        return null;
    url.port = place[2] && `${+place[2]}` !== usualPorts[url.scheme] ? `${+place[2]}` : '';
    url.path = end < 0 ? special ? [''] : [] : readPath(rest.slice(end + 1), url.scheme);
    return url;
}
const encodeOpaque = (text, url) => {
    let done = '';
    for (const c of text)
        done += c >= ' ' && c < '\x7f' ? c : [...native.bytes(c)].map(percent).join('');
    return url.query === null && url.hash === null ? done.replace(/ +$/, '') : done.replace(/ $/, '%20');
};

const pathText = url => typeof url.path === 'string' ? url.path : url.path.length ? `/${url.path.join('/')}` : '';
const hostOf = url => url.host === null ? '' : url.host + (url.port ? `:${url.port}` : '');
function writeURL(url, hasHash = true) {
    const name = url.user || url.password ? `${url.user}${url.password ? `:${url.password}` : ''}@` : '';
    return url.scheme + (url.host !== null ? `//${name}${hostOf(url)}` : typeof url.path !== 'string' && url.path.length > 1 && url.path[0] === '' ? '/.' : '')
        + pathText(url) + (url.query === null ? '' : `?${url.query}`) + (hasHash && url.hash !== null ? `#${url.hash}` : '');
}
const originOf = url => {
    if (url.scheme === 'blob:') {
        const inner = readURL(pathText(url));
        return inner && /^https?:$/.test(inner.scheme) ? originOf(inner) : 'null';
    }
    return isSpecial(url.scheme) && url.scheme !== 'file:' ? `${url.scheme}//${hostOf(url)}` : 'null';
};

// The parts of an address that anyone can read and change. `read` gets the address of the object, and `write` is called with the new one.
function addressParts(read, write) {
    const change = (object, by) => {
        const url = read(object);
        if (url && by(url) !== false)
            write(object, url);
    };
    const parts = {
        get protocol() { return read(this)?.scheme ?? ':'; },
        set protocol(value) { change(this, url => { const m = /^([a-z][a-z0-9+.-]*):?/i.exec(value); if (!m || isSpecial(`${m[1].toLowerCase()}:`) !== isSpecial(url.scheme)) return false; url.scheme = `${m[1].toLowerCase()}:`; if (url.port === usualPorts[url.scheme]) url.port = ''; }); },
        get username() { return read(this)?.user ?? ''; },
        set username(value) { change(this, url => { url.user = encode(`${value}`, inName); }); },
        get password() { return read(this)?.password ?? ''; },
        set password(value) { change(this, url => { url.password = encode(`${value}`, inName); }); },
        get host() { return hostOf(read(this) ?? { host: null }); },
        set host(value) { change(this, url => { const other = readURL(`${url.scheme}//${value}`); if (!other || !other.host) return false; url.host = other.host; if (/:\d+$/.test(`${value}`.split(/[/?#\\]/)[0])) url.port = other.port; }); },
        get hostname() { return read(this)?.host ?? ''; },
        set hostname(value) { change(this, url => { const host = readHost(`${value}`.split(/[/?#\\:]/)[0], url.scheme); if (!host) return false; url.host = host; }); },
        get port() { return read(this)?.port ?? ''; },
        set port(value) { change(this, url => { const m = /^\d*/.exec(value)[0]; if ((m === '' && `${value}` !== '') || +m > 65535) return false; url.port = m && `${+m}` !== usualPorts[url.scheme] ? `${+m}` : ''; }); },
        get pathname() { const url = read(this); return url ? pathText(url) : ''; },
        set pathname(value) { change(this, url => { if (typeof url.path === 'string') return false; url.path = readPath(`${value}`.replace(isSpecial(url.scheme) ? /^[/\\]/ : /^\//, '').replace(/[?#]/g, encodeURIComponent), url.scheme); }); },
        get search() { return read(this)?.query ? `?${read(this).query}` : ''; },
        set search(value) { change(this, url => { url.query = `${value}` === '' ? null : encode(`${value}`.replace(/^\?/, ''), isSpecial(url.scheme) ? inQuery + "'" : inQuery); }); },
        get hash() { return read(this)?.hash ? `#${read(this).hash}` : ''; },
        set hash(value) { change(this, url => { url.hash = `${value}` === '' ? null : encode(`${value}`.replace(/^#/, ''), inHash); }); },
    };
    return parts;
}

class URLSearchParams {
    #list = [];
    #owner = null;               // the URL that changes with it
    constructor(init = '') {
        if (isObject(init) && typeof init[Symbol.iterator] === 'function') {
            for (const pair of init) {
                const both = [...pair];
                if (both.length !== 2)
                    throw new TypeError("Failed to construct 'URLSearchParams': Sequence initializer must only contain pair elements");
                this.#list.push([`${both[0]}`, `${both[1]}`]);
            }
        } else if (isObject(init)) {
            for (const name of Reflect.ownKeys(init))
                if (typeof name === 'string' && Object.prototype.propertyIsEnumerable.call(init, name))
                    this.#list.push([name, `${init[name]}`]);
        } else {
            this.#list = readForm(`${init}`.replace(/^\?/, ''));
        }
    }
    static connect(params, owner) { params.#owner = owner; }
    static fill(params, query) { params.#list = readForm(query ?? ''); }
    #changed() {
        if (this.#owner)
            this.#owner(this.toString());
    }
    get size() { return this.#list.length; }
    append(name, value) { this.#list.push([`${name}`, `${value}`]); this.#changed(); }
    delete(name, value) {
        this.#list = this.#list.filter(pair => pair[0] !== `${name}` || (value !== undefined && pair[1] !== `${value}`));
        this.#changed();
    }
    get(name) { return this.#list.find(pair => pair[0] === `${name}`)?.[1] ?? null; }
    getAll(name) { return this.#list.filter(pair => pair[0] === `${name}`).map(pair => pair[1]); }
    has(name, value) { return this.#list.some(pair => pair[0] === `${name}` && (value === undefined || pair[1] === `${value}`)); }
    set(name, value) {
        const first = this.#list.findIndex(pair => pair[0] === `${name}`);
        if (first < 0) {
            this.append(name, value);
            return;
        }
        this.#list[first][1] = `${value}`;
        this.#list = this.#list.filter((pair, i) => i <= first || pair[0] !== `${name}`);
        this.#changed();
    }
    sort() {
        this.#list.sort((a, b) => a[0] < b[0] ? -1 : a[0] > b[0] ? 1 : 0);
        this.#changed();
    }
    forEach(callback, self) {
        for (const [name, value] of this.entries())
            Reflect.apply(callback, self, [value, name, this]);
    }
    *entries() {
        for (let i = 0; i < this.#list.length; i++)
            yield [...this.#list[i]];
    }
    *keys() {
        for (let i = 0; i < this.#list.length; i++)
            yield this.#list[i][0];
    }
    *values() {
        for (let i = 0; i < this.#list.length; i++)
            yield this.#list[i][1];
    }
    toString() { return writeForm(this.#list); }
}
URLSearchParams.prototype[Symbol.iterator] = URLSearchParams.prototype.entries;
const { connect: connectParams, fill: fillParams } = URLSearchParams;
delete URLSearchParams.connect;
delete URLSearchParams.fill;
const readForm = text => text === '' ? [] : text.split('&').filter(Boolean).map(pair => {
    const at = pair.indexOf('='), plain = part => native.unescape(part.replaceAll('+', ' '));
    return at < 0 ? [plain(pair), ''] : [plain(pair.slice(0, at)), plain(pair.slice(at + 1))];
});
const formPart = text => {
    let done = '';
    for (const c of text)
        if (/[a-zA-Z0-9*\-._]/.test(c))
            done += c;
        else
            done += c === ' ' ? '+' : [...native.bytes(c)].map(percent).join('');
    return done;
};
const writeForm = list => list.map(([name, value]) => `${formPart(name)}=${formPart(value)}`).join('&');

class URL {
    #url;
    #params = null;
    constructor(address, base) {
        need(arguments.length, 1, 'URL');
        const from = base === undefined ? null : readURL(`${base}`);
        this.#url = base !== undefined && !from ? null : readURL(`${address}`, from);
        if (!this.#url)
            throw new TypeError(`Failed to construct 'URL': Invalid ${base !== undefined && !from ? 'base ' : ''}URL`);
    }
    static canParse(address, base = undefined) {
        need(arguments.length, 1, 'canParse\' on \'URL');
        return URL.parse(address, base) !== null;
    }
    static parse(address, base = undefined) {
        try {
            return new URL(address, base);
        } catch {
            return null;
        }
    }
    static createObjectURL(blob) { return keepBlob(blob); }
    static revokeObjectURL(address) { dropBlob(address); }
    static read(object) { return object.#url; }
    static write(object, url) {
        object.#url = url;
        if (object.#params)
            fillParams(object.#params, url.query);
    }
    get href() { return writeURL(this.#url); }
    set href(value) {
        const url = readURL(`${value}`);
        if (!url)
            throw new TypeError("Failed to set the 'href' property on 'URL': Invalid URL");
        URL_write(this, url);
    }
    get origin() { return originOf(this.#url); }
    get searchParams() {
        if (!this.#params) {
            this.#params = new URLSearchParams(this.#url.query ?? '');
            connectParams(this.#params, query => { this.#url.query = query === '' ? null : query; });
        }
        return this.#params;
    }
    toString() { return this.href; }
    toJSON() { return this.href; }
}
const { read: URL_read, write: URL_write } = URL;
delete URL.read;
delete URL.write;
show(URL.prototype, addressParts(URL_read, URL_write));
share({ URL, URLSearchParams });
defineProperty(window, 'webkitURL', { value: URL, writable: true, configurable: true });

// Attributes that are links. What a script gets is a whole address.
const linkOf = (element, name) => {
    const text = getAttribute(element, name), url = text === null ? null : readURL(text, readURL(document.baseURI), !native.encoding().startsWith('UTF'));
    return url ? writeURL(url) : text ?? '';
};
for (const [proto, names] of withLinks)
    for (const pair of names.split(' ')) {
        const [name, attribute = name] = pair.split('=');
        defineProperty(proto, name, { get() { return linkOf(this, attribute); }, set(value) { setAttribute(this, attribute, value); }, enumerable: true, configurable: true });
    }

// Links have the same parts.
const urlOfLink = link => hasAttribute(link, 'href') ? readURL(getAttribute(link, 'href'), readURL(document.baseURI), !native.encoding().startsWith('UTF')) : null;
for (const kind of [html.HTMLAnchorElement, html.HTMLAreaElement])
    show(kind.prototype, addressParts(urlOfLink, (link, url) => setAttribute(link, 'href', writeURL(url))),
         { get origin() { const url = urlOfLink(this); return url ? originOf(url) : ''; }, toString() { return this.href; } });

// Where the page is, and where it can go.
const here = () => readURL(native.address());
const isSamePage = (a, b) => writeURL(a, false) === writeURL(b, false);
function goTo(address, way) {    // "assign" or "replace"
    const from = here(), to = readURL(`${address}`, readURL(document.baseURI));
    if (!to)
        fail('SyntaxError', `'${address}' is not a valid URL.`);
    if (to.scheme === 'javascript:') {
        const code = native.unescape(pathText(to));
        later(() => evaluate(code));
    } else if (to.hash !== null && isSamePage(from, to)) {
        goToPart(from, to, way === 'replace');
    } else {
        native.go(writeURL(to), way === 'replace' || native.state() !== 'complete');
    }
}
function goToPart(from, to, isInstead) {  // another part of the same page
    if (from.hash === to.hash && !isInstead) {
        native.showAnchor(writeURL(to));
        return;
    }
    native.visit(writeURL(to), null, !isInstead);
    history_state = null;
    native.showAnchor(writeURL(to));
    tellPart(writeURL(from), writeURL(to));
}
function tellPart(oldURL, newURL) {
    fire(window, 'popstate', { state: history_state }, window.PopStateEvent);
    if (oldURL !== newURL && isSamePage(readURL(oldURL), readURL(newURL)))
        later(() => fire(window, 'hashchange', { oldURL, newURL }, window.HashChangeEvent));
}
class Location {
    constructor() { illegal(); }
}
const location = create(Location.prototype);
{
    const parts = addressParts(here, (object, url) => goTo(writeURL(url), 'assign'));
    delete parts.username;
    delete parts.password;
    show(location, parts, {
        get href() { return native.address(); },
        set href(value) { goTo(value, 'assign'); },
        get origin() { return originOf(here()); },
        get hash() { return here().hash ? `#${here().hash}` : ''; },
        set hash(value) {        // even without one, that stays on the same page
            const from = here(), to = readURL(`#${`${value}`.replace(/^#/, '')}`, from);
            if ((from.hash ?? '') !== to.hash)
                goToPart(from, to, false);
        },
        get ancestorOrigins() { return []; },
        assign(address) { goTo(address, 'assign'); },
        replace(address) { goTo(address, 'replace'); },
        reload() { native.go(null, true); },
        toString() { return this.href; },
    });
}
let history_state = JSON.parse(native.visitState() ?? 'null');
class History {
    constructor() { illegal(); }
    get length() { return native.visits(); }
    get state() { return history_state; }
    get scrollRestoration() { return store(this).scrollRestoration || 'auto'; }
    set scrollRestoration(value) {
        store(this).scrollRestoration = value === 'manual' ? value : 'auto';
        native.restores(value !== 'manual');
    }
    pushState(state, title, address) { changeVisit(state, address, true); }
    replaceState(state, title, address) { changeVisit(state, address, false); }
    back() { native.back(-1); }
    forward() { native.back(1); }
    go(by = 0) {
        if (+by)
            native.back(Math.trunc(+by) || 0);
        else
            native.go(null, true);
    }
}
function changeVisit(state, address, isNew) {
    const from = here(), to = address === undefined || address === null ? from : readURL(`${address}`, readURL(document.baseURI));
    if (!to || originOf(to) !== originOf(from))
        fail('SecurityError', `A history state object with URL '${address}' cannot be created in a document with origin '${originOf(from)}'.`);
    const copy = structuredClone(state);
    native.visit(writeURL(to), textOfState(copy), isNew);
    history_state = copy;
}
const textOfState = state => {   // for when the page is loaded again. shortcut: only what JSON knows is still there then
    try {
        return JSON.stringify(state) ?? 'null';
    } catch {
        return 'null';
    }
};
const history = create(History.prototype);
share({ Location, History });
defineProperty(window, 'location', { get() { return location; }, set(address) { goTo(address, 'assign'); }, enumerable: true });
defineProperty(Document.prototype, 'location', { get() { return this === document ? location : null; }, set(address) { goTo(address, 'assign'); }, enumerable: true, configurable: true });
show(window, { get history() { return history; }, get origin() { return location.origin; } });
