
// Bytes, texts and files, and copies of all kinds of values.
const encodings_of = { 'utf-8': 'utf-8 utf8 unicode-1-1-utf-8 unicode11utf8 unicode20utf8 x-unicode20utf8', 'utf-16le': 'utf-16le utf-16 ucs-2 unicode iso-10646-ucs-2 unicodefeff csunicode',
    'utf-16be': 'utf-16be unicodefffe', 'windows-1252': 'windows-1252 latin1 iso-8859-1 iso8859-1 iso88591 iso_8859-1 l1 ascii us-ascii cp1252 cp819 x-cp1252 ansi_x3.4-1968' };
const middleOfLatin = '\u20ac\x81\u201a\u0192\u201e\u2026\u2020\u2021\u02c6\u2030\u0160\u2039\u0152\x8d\u017d\x8f\x90\u2018\u2019\u201c\u201d\u2022\u2013\u2014\u02dc\u2122\u0161\u203a\u0153\x9d\u017e\u0178';
const isView = value => ArrayBuffer.isView(value), isBuffer = value => value instanceof ArrayBuffer;
const bytesIn = value => isBuffer(value) ? new Uint8Array(value) : isView(value) ? new Uint8Array(value.buffer, value.byteOffset, value.byteLength)
    : (() => { throw new TypeError("The provided value is not of type '(ArrayBuffer or ArrayBufferView)'."); })();
const joinBytes = all => {
    const whole = new Uint8Array(all.reduce((sum, bytes) => sum + bytes.length, 0));
    let at = 0;
    for (const bytes of all) {
        whole.set(bytes, at);
        at += bytes.length;
    }
    return whole;
};
const textFrom = bytes => native.fromBytes(bytes, false, false)[0];
const withoutMark = text => text.charCodeAt(0) === 0xfeff ? text.slice(1) : text;
class TextEncoder {
    get encoding() { return 'utf-8'; }
    encode(text = '') { return native.bytes(`${text}`); }
    encodeInto(text, to) {
        let read = 0, written = 0;
        for (const letter of `${text}`) {
            const bytes = native.bytes(letter);
            if (written + bytes.length > to.length)
                break;
            to.set(bytes, written);
            read += letter.length, written += bytes.length;
        }
        return { read, written };
    }
}
class TextDecoder {
    constructor(label = 'utf-8', { fatal = false, ignoreBOM = false } = {}) {
        const name = `${label}`.trim().toLowerCase(), encoding = keys(encodings_of).find(one => encodings_of[one].split(' ').includes(name));
        if (!encoding)
            throw new RangeError(`Failed to construct 'TextDecoder': The encoding label provided ('${label}') is invalid.`);
        assign(store(this), { encoding, fatal: !!fatal, ignoreBOM: !!ignoreBOM, rest: null, isGoing: false });
    }
    get encoding() { return store(this).encoding; }
    get fatal() { return store(this).fatal; }
    get ignoreBOM() { return store(this).ignoreBOM; }
    decode(input, { stream = false } = {}) {
        const data = store(this), { encoding, fatal } = data;
        let bytes = input === undefined ? new Uint8Array() : bytesIn(input), text, left = 0;
        if (data.rest)
            bytes = joinBytes([data.rest, bytes]);
        if (encoding === 'utf-8') {
            [text, left] = native.fromBytes(bytes, fatal, !!stream);
        } else if (encoding === 'windows-1252') {
            text = Array.from(bytes, byte => byte >= 128 && byte < 160 ? middleOfLatin[byte - 128] : String.fromCharCode(byte)).join('');
        } else {
            const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength), codes = [];
            for (let i = 0; i + 1 < bytes.length; i += 2)
                codes.push(view.getUint16(i, encoding === 'utf-16le'));
            text = codes.map(code => String.fromCharCode(code)).join('').toWellFormed();
            left = stream ? bytes.length % 2 : 0;
        }
        data.rest = left ? bytes.slice(bytes.length - left) : null;
        if (text === undefined)
            throw new TypeError("Failed to execute 'decode' on 'TextDecoder': The encoded data was not valid.");
        if (!data.isGoing && !data.ignoreBOM)
            text = withoutMark(text);
        data.isGoing = !!stream && (data.isGoing || text !== '');
        return text;
    }
}
share({ TextEncoder, TextDecoder });

const base64 = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/';
const toBase64 = bytes => {
    const parts = [];
    for (let i = 0; i < bytes.length; i += 3) {
        const bits = bytes[i] << 16 | bytes[i + 1] << 8 | bytes[i + 2];
        parts.push(base64[bits >> 18] + base64[bits >> 12 & 63] + (i + 1 < bytes.length ? base64[bits >> 6 & 63] : '=') + (i + 2 < bytes.length ? base64[bits & 63] : '='));
    }
    return parts.join('');
};
show(window, {
    btoa(text) {
        text = `${text}`;
        if (/[^\0-\xff]/.test(text))
            fail('InvalidCharacterError', "Failed to execute 'btoa' on 'Window': The string to be encoded contains characters outside of the Latin1 range.");
        return toBase64(Uint8Array.from(text, letter => letter.charCodeAt(0)));
    },
    atob(text) {
        const clean = `${text}`.replace(/[\t\n\f\r ]+/g, ''), short = clean.length % 4 ? clean : clean.replace(/==?$/, '');
        if (short.length % 4 === 1 || /[^A-Za-z0-9+/]/.test(short))
            fail('InvalidCharacterError', "Failed to execute 'atob' on 'Window': The string to be decoded is not correctly encoded.");
        const parts = [];
        let bits = 0, count = 0;
        for (let i = 0; i < short.length; i++) {
            bits = bits << 6 | base64.indexOf(short[i]);
            count += 6;
            if (count >= 8)
                parts.push(String.fromCharCode(bits >> (count -= 8) & 255));
        }
        return parts.join('');
    },
});

class Blob {
    constructor(parts = [], { type = '', endings = 'transparent' } = {}) {
        if (typeof parts !== 'object' || parts === null || typeof parts[Symbol.iterator] !== 'function')
            throw new TypeError("Failed to construct 'Blob': The provided value cannot be converted to a sequence.");
        const all = [...parts].map(part => part instanceof Blob ? store(part).bytes : isBuffer(part) || isView(part) ? bytesIn(part).slice() : native.bytes(endings === 'native' ? `${part}`.replace(/\r\n?/g, '\n') : `${part}`));
        assign(store(this), { bytes: joinBytes(all), type: /[^\x20-\x7e]/.test(type) ? '' : `${type}`.toLowerCase() });
    }
    get size() { return store(this).bytes.length; }
    get type() { return store(this).type; }
    slice(from = 0, to = this.size, type = '') { return blobOf(store(this).bytes.slice(from, to), `${type}`); }
    arrayBuffer() { return Promise.resolve(store(this).bytes.slice().buffer); }
    bytes() { return Promise.resolve(store(this).bytes.slice()); }
    text() { return Promise.resolve(textFrom(store(this).bytes)); }
    stream() { return streamOf(store(this).bytes); }
}
const blobOf = (bytes, type) => {
    const blob = new Blob([], { type });
    store(blob).bytes = bytes;
    return blob;
};
class File extends Blob {
    constructor(parts, name, options = {}) {
        need(arguments.length, 2, 'File');
        super(parts, options);
        assign(store(this), { name: `${name}`, lastModified: options.lastModified === undefined ? Date.now() : +options.lastModified });
    }
    get name() { return store(this).name; }
    get lastModified() { return store(this).lastModified; }
    get lastModifiedDate() { return new Date(this.lastModified); }
    get webkitRelativePath() { return ''; }
}
class FileReader extends EventTarget {
    get readyState() { return store(this).state ?? 0; }
    get result() { return store(this).result ?? null; }
    get error() { return null; }
    readAsArrayBuffer(blob) { readFile(this, blob, bytes => bytes.slice().buffer); }
    readAsText(blob, encoding = 'utf-8') { readFile(this, blob, bytes => new TextDecoder(encoding).decode(bytes)); }
    readAsDataURL(blob) { readFile(this, blob, bytes => `data:${blob.type || 'application/octet-stream'};base64,${toBase64(bytes)}`); }
    readAsBinaryString(blob) { readFile(this, blob, bytes => Array.from(bytes, byte => String.fromCharCode(byte)).join('')); }
    abort() { assign(store(this), { state: 2, result: null, turn: null }); }
}
function readFile(reader, blob, make) {
    if (!(blob instanceof Blob))
        throw new TypeError("parameter 1 is not of type 'Blob'.");
    const data = store(reader), turn = data.turn = {}, total = blob.size;
    if (data.state === 1)
        fail('InvalidStateError', 'The object is already busy reading Blobs.');
    data.state = 1;
    later(() => {
        if (data.turn !== turn)
            return;
        fire(reader, 'loadstart', { lengthComputable: true, total }, ProgressEvent);
        assign(data, { result: make(store(blob).bytes), state: 2 });
        for (const type of ['progress', 'load', 'loadend'])
            fire(reader, type, { lengthComputable: true, loaded: total, total }, ProgressEvent);
    });
}
named(FileReader, 'EMPTY LOADING DONE');
giveHandlers(FileReader.prototype, ['loadstart', 'progress', 'load', 'abort', 'error', 'loadend']);
share({ Blob, File, FileReader });

// blob:https://... is an address for something that a script has made.
const blobs = new Map();
function keepBlob(blob) {
    if (!(blob instanceof Blob))
        throw new TypeError("Failed to execute 'createObjectURL' on 'URL': Overload resolution failed.");
    const address = `blob:${location.origin}/${window.crypto.randomUUID()}`;
    blobs.set(address, blob);
    native.keepFile(address, store(blob).bytes);
    return address;
}
function dropBlob(address) {
    if (blobs.delete(`${address}`))
        native.keepFile(address);
}

// What a form sends, or what a script wants to send like that.
class FormData {
    constructor(form, submitter = null) {
        const list = store(this).list = [];
        if (form === undefined)
            return;
        if (!(form instanceof HTMLFormElement))
            throw new TypeError("Failed to construct 'FormData': parameter 1 is not of type 'HTMLFormElement'.");
        for (const field of ofForm(form, 'elements')) {
            const { internals } = store(field), made = internals && !native.isOff(field) ? store(internals).value : null;
            if (made instanceof FormData)
                list.push(...store(made).list);
            else if (made !== null && made !== undefined && getAttribute(field, 'name'))
                list.push([getAttribute(field, 'name'), formValue(made)]);
            if (store(field).custom?.isField)
                continue;
            const { name, type } = field;
            if (!name || native.isOff(field) || field.closest('datalist') || (/^(submit|image|reset|button)$/.test(type) && field !== submitter) || (/^(checkbox|radio)$/.test(type) && !field.checked)
                || /^(fieldset|output)$/.test(type) || field instanceof HTMLObjectElement)
                continue;
            if (field instanceof HTMLSelectElement) {
                for (const option of field.options)
                    if (native.checked(option) && !native.isOff(option))
                        list.push([name, option.value]);
            } else {
                list.push([name, type === 'file' ? new File([], '', { type: 'application/octet-stream' }) : field.value]);
            }
        }
        fire(form, 'formdata', { bubbles: true, formData: this }, window.FormDataEvent);
    }
    append(name, value, file) { store(this).list.push([`${name}`, formValue(value, file)]); }
    delete(name) { store(this).list = store(this).list.filter(pair => pair[0] !== `${name}`); }
    get(name) { return store(this).list.find(pair => pair[0] === `${name}`)?.[1] ?? null; }
    getAll(name) { return store(this).list.filter(pair => pair[0] === `${name}`).map(pair => pair[1]); }
    has(name) { return store(this).list.some(pair => pair[0] === `${name}`); }
    set(name, value, file) {
        const { list } = store(this), first = list.findIndex(pair => pair[0] === `${name}`);
        if (first < 0) {
            this.append(name, value, file);
            return;
        }
        list[first] = [`${name}`, formValue(value, file)];
        store(this).list = list.filter((pair, i) => i <= first || pair[0] !== `${name}`);
    }
    forEach(callback, self) {
        for (const [name, value] of store(this).list)
            Reflect.apply(callback, self, [value, name, this]);
    }
    *entries() {
        for (const [name, value] of store(this).list)
            yield [name, value];
    }
    *keys() {
        for (const pair of store(this).list)
            yield pair[0];
    }
    *values() {
        for (const pair of store(this).list)
            yield pair[1];
    }
}
FormData.prototype[Symbol.iterator] = FormData.prototype.entries;
const formValue = (value, name) => !(value instanceof Blob) ? `${value}` : value instanceof File && name === undefined ? value : new File([value], name ?? 'blob', { type: value.type });
const writeFormData = form => {  // as multipart/form-data
    const boundary = `----WebKitFormBoundary${window.crypto.randomUUID().replaceAll('-', '').slice(0, 16)}`, clean = text => text.replace(/\r\n?|\n/g, '%0D%0A').replaceAll('"', '%22');
    const parts = store(form).list.map(([name, value]) => typeof value === 'string'
        ? native.bytes(`--${boundary}\r\nContent-Disposition: form-data; name="${clean(name)}"\r\n\r\n${value.replace(/\r\n?|\n/g, '\r\n')}\r\n`)
        : joinBytes([native.bytes(`--${boundary}\r\nContent-Disposition: form-data; name="${clean(name)}"; filename="${clean(value.name)}"\r\nContent-Type: ${value.type || 'application/octet-stream'}\r\n\r\n`), store(value).bytes, native.bytes('\r\n')]));
    return { bytes: joinBytes([...parts, native.bytes(`--${boundary}--\r\n`)]), type: `multipart/form-data; boundary=${boundary}` };
};
share({ FormData });

// Copies of values, as deep as they go.
const errorKinds = { Error, EvalError, RangeError, ReferenceError, SyntaxError, TypeError, URIError };
function copyValue(value, known, moved) {
    if (typeof value === 'function' || typeof value === 'symbol')
        fail('DataCloneError', `${String(value)} could not be cloned.`);
    if (typeof value !== 'object' || value === null)
        return value;
    if (known.has(value))
        return known.get(value);
    const keep = copy => {
        known.set(value, copy);
        return copy;
    };
    if (moved.has(value)) {
        const buffer = value.slice(0);
        value.transfer?.();
        return keep(buffer);
    }
    const kind = Object.prototype.toString.call(value).slice(8, -1);
    if (value instanceof Date)
        return keep(new Date(value.getTime()));
    if (value instanceof RegExp)
        return keep(new RegExp(value.source, value.flags));
    if (isBuffer(value))
        return keep(value.slice(0));
    if (isView(value)) {
        const buffer = copyValue(value.buffer, known, moved);
        return keep(value instanceof DataView ? new DataView(buffer, value.byteOffset, value.byteLength) : new value.constructor(buffer, value.byteOffset, value.length));
    }
    if (value instanceof File)
        return keep(new File([value], value.name, { type: value.type, lastModified: value.lastModified }));
    if (value instanceof Blob)
        return keep(new Blob([value], { type: value.type }));
    if (value instanceof Map || value instanceof Set) {
        const copy = keep(value instanceof Map ? new Map() : new Set());
        for (const one of [...value])
            if (value instanceof Map)
                copy.set(copyValue(one[0], known, moved), copyValue(one[1], known, moved));
            else
                copy.add(copyValue(one, known, moved));
        return copy;
    }
    if (value instanceof DOMException)
        return keep(new DOMException(value.message, value.name));
    if (value instanceof Error) {
        const copy = keep(create((errorKinds[value.name] ?? Error).prototype));
        for (const name of ['message', 'stack', 'cause'])
            if (hasOwn(value, name))
                defineProperty(copy, name, { value: name === 'cause' ? copyValue(value[name], known, moved) : `${value[name]}`, writable: true, configurable: true });
        return copy;
    }
    if (value instanceof DOMRectReadOnly || value instanceof DOMMatrixReadOnly)
        return keep(value instanceof DOMRectReadOnly ? new value.constructor(value.x, value.y, value.width, value.height) : value.constructor.fromMatrix(value));
    if (['Number', 'String', 'Boolean', 'BigInt'].includes(kind) && !Array.isArray(value))
        return keep(Object(value.valueOf()));
    if (nodeKind(value) || (kind !== 'Object' && kind !== 'Array' && kind !== 'Arguments' && Store.has(value)) || value instanceof Promise || value instanceof WeakMap || value instanceof WeakSet || value === window)
        fail('DataCloneError', `${kind} object could not be cloned.`);
    const copy = keep(Array.isArray(value) ? new Array(value.length) : {});
    for (const key of keys(value))
        defineProperty(copy, key, { value: copyValue(value[key], known, moved), writable: true, enumerable: true, configurable: true });
    return copy;
}
const structuredClone = (value, options) => copyValue(value, new Map(), new Set(options?.transfer ?? []));
defineProperty(window, 'structuredClone', { value: { structuredClone(value, options) { need(arguments.length, 1, 'structuredClone'); return structuredClone(value, options); } }.structuredClone, writable: true, enumerable: true, configurable: true });

// Something that takes long can be stopped with one of these.
class AbortSignal extends EventTarget {
    constructor() { super(); illegal(); }
    get aborted() { return !!store(this).isAborted; }
    get reason() { return store(this).reason; }
    throwIfAborted() {
        if (this.aborted)
            throw this.reason;
    }
    static abort(reason = new DOMException('signal is aborted without reason', 'AbortError')) { return abort(create(AbortSignal.prototype), reason); }
    static timeout(delay) {
        const signal = create(AbortSignal.prototype);
        later(() => abort(signal, new DOMException('signal timed out', 'TimeoutError')), delay);
        return signal;
    }
    static any(signals) {
        const all = [...signals], signal = create(AbortSignal.prototype), first = all.find(one => one.aborted);
        if (first)
            return abort(signal, first.reason);
        for (const one of all)
            one.addEventListener('abort', () => abort(signal, one.reason), { once: true });
        return signal;
    }
}
giveHandlers(AbortSignal.prototype, ['abort']);
function abort(signal, reason) {
    if (!signal.aborted) {
        assign(store(signal), { isAborted: true, reason });
        fire(signal, 'abort');
    }
    return signal;
}
class AbortController {
    constructor() { store(this).signal = create(AbortSignal.prototype); }
    get signal() { return store(this).signal; }
    abort(reason = new DOMException('signal is aborted without reason', 'AbortError')) { abort(this.signal, reason); }
}
share({ AbortSignal, AbortController });

// Data that comes bit by bit.
class ReadableStreamDefaultController {
    get desiredSize() { const { state, room, queue } = store(this).stream; return state === 'errored' ? null : state === 'closed' ? 0 : room - queue.length; }
    get byobRequest() { return null; }
    enqueue(chunk) {
        const { stream } = store(this);
        if (stream.state !== 'readable' || stream.isClosing)
            throw new TypeError('The stream is not in a state that permits enqueue');
        if (stream.reads.length)
            stream.reads.shift().resolve({ value: chunk, done: false });
        else
            stream.queue.push(chunk);
        pull(stream);
    }
    close() {
        const { stream } = store(this);
        if (stream.state !== 'readable' || stream.isClosing)
            throw new TypeError('The stream is not in a state that permits close');
        stream.isClosing = true;
        if (!stream.queue.length)
            endStream(stream);
    }
    error(error) { breakStream(store(this).stream, error); }
}
class ReadableByteStreamController extends ReadableStreamDefaultController {}
const endStream = stream => {
    stream.state = 'closed';
    for (const read of stream.reads.splice(0))
        read.resolve({ value: undefined, done: true });
    stream.ended.resolve();
};
const breakStream = (stream, error) => {
    if (stream.state !== 'readable')
        return;
    assign(stream, { state: 'errored', error, queue: [] });
    for (const read of stream.reads.splice(0))
        read.reject(error);
    stream.ended.promise.catch(nothing);
    stream.ended.reject(error);
};
function pull(stream) {
    if (stream.state !== 'readable' || stream.isClosing || !stream.isStarted || !stream.source.pull || (stream.queue.length >= stream.room && !stream.reads.length))
        return;
    if (stream.isPulling) {
        stream.pullsAgain = true;
        return;
    }
    stream.isPulling = true;
    const done = () => {
        stream.isPulling = false;
        if (stream.pullsAgain) {
            stream.pullsAgain = false;
            pull(stream);
        }
    };
    try {
        Promise.resolve(stream.source.pull(stream.controller)).then(done, error => breakStream(stream, error));
    } catch (error) {
        breakStream(stream, error);
    }
}
class ReadableStream {
    constructor(source = {}, { highWaterMark = source?.type === 'bytes' ? 0 : 1 } = {}) {
        source ??= {};
        const stream = assign(store(this), { source, queue: [], reads: [], state: 'readable', room: highWaterMark, isClosing: false, isStarted: false, isPulling: false, pullsAgain: false,
                                             reader: null, ended: Promise.withResolvers(), controller: create((source.type === 'bytes' ? ReadableByteStreamController : ReadableStreamDefaultController).prototype) });
        store(stream.controller).stream = stream;
        const started = source.start?.(stream.controller);
        Promise.resolve(started).then(() => {
            stream.isStarted = true;
            pull(stream);
        }, error => breakStream(stream, error));
    }
    static from(iterable) {
        const all = iterable[Symbol.asyncIterator]?.() ?? iterable[Symbol.iterator]();
        return new ReadableStream({
            async pull(controller) {
                const { value, done } = await all.next();
                if (done)
                    controller.close();
                else
                    controller.enqueue(await value);
            },
            async cancel(reason) { await all.return?.(reason); },
        }, { highWaterMark: 0 });
    }
    get locked() { return !!store(this).reader; }
    getReader() { return new ReadableStreamDefaultReader(this); }
    cancel(reason) {
        if (this.locked)
            return Promise.reject(new TypeError('Cannot cancel a locked stream'));
        return cancelStream(store(this), reason);
    }
    pipeThrough({ writable, readable }, options) {
        this.pipeTo(writable, options).catch(nothing);
        return readable;
    }
    async pipeTo(target, { preventClose, preventAbort, preventCancel, signal } = {}) {
        const reader = this.getReader(), writer = target.getWriter();
        try {
            for (;;) {
                signal?.throwIfAborted();
                await writer.ready;
                const { value, done } = await reader.read();
                if (done)
                    break;
                writer.write(value).catch(nothing);
            }
            if (!preventClose)
                await writer.close();
        } catch (error) {
            if (!preventAbort)
                await writer.abort(error).catch(nothing);
            if (!preventCancel)
                await reader.cancel(error).catch(nothing);
            throw error;
        } finally {
            reader.releaseLock();
            writer.releaseLock();
        }
    }
    tee() {
        const reader = this.getReader(), controllers = [];
        let isReading = false;
        const next = async () => {
            if (isReading)
                return;
            isReading = true;
            const { value, done } = await reader.read().catch(error => { controllers.forEach(one => one.error(error)); return { done: undefined }; });
            isReading = false;
            for (const controller of done === undefined ? [] : controllers)
                if (done)
                    controller.close();
                else
                    controller.enqueue(value);
        };
        return [0, 1].map(() => new ReadableStream({ start(controller) { controllers.push(controller); }, pull: next }));
    }
    async *values({ preventCancel = false } = {}) {
        const reader = this.getReader();
        let isDone = false;
        try {
            for (;;) {
                const { value, done } = await reader.read();
                if (done) {
                    isDone = true;
                    return;
                }
                yield value;
            }
        } finally {
            if (!isDone && !preventCancel)
                await reader.cancel();
            reader.releaseLock();
        }
    }
}
ReadableStream.prototype[Symbol.asyncIterator] = ReadableStream.prototype.values;
const cancelStream = (stream, reason) => {
    stream.isTouched = true;
    if (stream.state === 'errored')
        return Promise.reject(stream.error);
    if (stream.state === 'closed')
        return Promise.resolve();
    stream.queue = [];
    endStream(stream);
    try {
        return Promise.resolve(stream.source.cancel?.(reason)).then(() => undefined);
    } catch (error) {
        return Promise.reject(error);
    }
};
class ReadableStreamDefaultReader {
    constructor(stream) {
        const data = store(stream);
        if (data.reader)
            throw new TypeError('ReadableStreamDefaultReader constructor can only accept readable streams that are not yet locked to a reader');
        data.reader = this;
        store(this).stream = data;
    }
    get closed() { return store(this).stream?.ended.promise ?? Promise.reject(new TypeError('This readable stream reader has been released')); }
    read() {
        const { stream } = store(this);
        if (!stream)
            return Promise.reject(new TypeError('This readable stream reader has been released and cannot be used to read from its previous owner stream'));
        stream.isTouched = true;
        if (stream.queue.length) {
            const value = stream.queue.shift();
            if (stream.isClosing && !stream.queue.length)
                endStream(stream);
            else
                pull(stream);
            return Promise.resolve({ value, done: false });
        }
        if (stream.state !== 'readable')
            return stream.state === 'closed' ? Promise.resolve({ value: undefined, done: true }) : Promise.reject(stream.error);
        const read = Promise.withResolvers();
        stream.reads.push(read);
        pull(stream);
        return read.promise;
    }
    cancel(reason) { return store(this).stream ? cancelStream(store(this).stream, reason) : Promise.reject(new TypeError('This readable stream reader has been released')); }
    releaseLock() {
        const data = store(this);
        if (data.stream)
            data.stream.reader = null;
        data.stream = null;
    }
}
const streamOf = bytes => new ReadableStream({
    start(controller) {
        if (bytes.length)
            controller.enqueue(bytes);
        controller.close();
    },
});

class WritableStreamDefaultController {
    get signal() { return store(this).stream.aborts.signal; }
    error(error) { breakWriting(store(this).stream, error); }
}
const breakWriting = (stream, error) => {
    if (stream.state === 'writable') {
        assign(stream, { state: 'errored', error });
        stream.ended.promise.catch(nothing);
        stream.ended.reject(error);
    }
};
class WritableStream {
    constructor(sink = {}) {
        const stream = assign(store(this), { sink, state: 'writable', writer: null, ended: Promise.withResolvers(), aborts: new AbortController(), controller: create(WritableStreamDefaultController.prototype) });
        store(stream.controller).stream = stream;
        stream.last = Promise.resolve(sink.start?.(stream.controller));   // each one waits for those before it
        stream.last.catch(error => breakWriting(stream, error));
    }
    get locked() { return !!store(this).writer; }
    getWriter() { return new WritableStreamDefaultWriter(this); }
    abort(reason) { return abortWriting(store(this), reason); }
    close() { return closeWriting(store(this)); }
}
const abortWriting = (stream, reason) => {
    if (stream.state !== 'writable')
        return Promise.resolve();
    stream.aborts.abort(reason);
    breakWriting(stream, reason);
    return Promise.resolve(stream.sink.abort?.(reason)).then(() => undefined);
};
const closeWriting = stream => {
    if (stream.state !== 'writable' || stream.isClosing)
        return Promise.reject(new TypeError('Cannot close a stream that is closed or closing'));
    stream.isClosing = true;
    return stream.last = stream.last.then(async () => {
        await stream.sink.close?.(stream.controller);
        stream.state = 'closed';
        stream.ended.resolve();
    }).catch(error => { breakWriting(stream, error); throw error; });
};
class WritableStreamDefaultWriter {
    constructor(stream) {
        const data = store(stream);
        if (data.writer)
            throw new TypeError('Cannot create writer when WritableStream is locked');
        data.writer = this;
        store(this).stream = data;
    }
    get closed() { return store(this).stream.ended.promise; }
    get ready() { return store(this).stream.last.catch(nothing).then(() => undefined); }
    get desiredSize() { return 1; }
    write(chunk) {
        const { stream } = store(this);
        if (stream.state !== 'writable' || stream.isClosing)
            return Promise.reject(stream.error ?? new TypeError('Cannot write to a stream that is closed'));
        const done = stream.last = stream.last.then(() => { if (stream.state === 'errored') throw stream.error; return stream.sink.write?.(chunk, stream.controller); });
        done.catch(error => breakWriting(stream, error));
        return done.then(() => undefined);
    }
    close() { return closeWriting(store(this).stream); }
    abort(reason) { return abortWriting(store(this).stream, reason); }
    releaseLock() { store(this).stream.writer = null; }
}
class TransformStream {
    constructor(transformer = {}) {
        let output;
        const readable = new ReadableStream({ start(controller) { output = controller; } }, { highWaterMark: Infinity });
        const control = { enqueue: chunk => output.enqueue(chunk), error: error => output.error(error), terminate: () => output.close(), get desiredSize() { return output.desiredSize; } };
        const writable = new WritableStream({
            start: () => transformer.start?.(control),
            write: chunk => transformer.transform ? transformer.transform(chunk, control) : output.enqueue(chunk),
            async close() {
                await transformer.flush?.(control);
                output.close();
            },
            abort: reason => output.error(reason),
        });
        assign(store(this), { readable, writable });
    }
    get readable() { return store(this).readable; }
    get writable() { return store(this).writable; }
}
class TextDecoderStream extends TransformStream {
    constructor(label, options) {
        const decoder = new TextDecoder(label, options);
        super({
            transform(chunk, control) { const text = decoder.decode(chunk, { stream: true }); if (text) control.enqueue(text); },
            flush(control) { const text = decoder.decode(); if (text) control.enqueue(text); },
        });
    }
    get encoding() { return 'utf-8'; }
}
class TextEncoderStream extends TransformStream {
    constructor() { super({ transform(chunk, control) { control.enqueue(native.bytes(`${chunk}`)); } }); }
    get encoding() { return 'utf-8'; }
}
class CountQueuingStrategy {
    constructor({ highWaterMark }) { this.highWaterMark = highWaterMark; }
    size() { return 1; }
}
class ByteLengthQueuingStrategy {
    constructor({ highWaterMark }) { this.highWaterMark = highWaterMark; }
    size(chunk) { return chunk.byteLength; }
}
share({ ReadableStream, ReadableStreamDefaultReader, ReadableStreamDefaultController, ReadableByteStreamController, WritableStream, WritableStreamDefaultWriter, WritableStreamDefaultController,
    TransformStream, TextDecoderStream, TextEncoderStream, CountQueuingStrategy, ByteLengthQueuingStrategy });
