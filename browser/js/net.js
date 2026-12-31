// What scripts get from the web, and what they keep. The rules between websites aren't here, they're in net.c.
const isToken = text => /^[!#$%&'*+\-.^_`|~0-9A-Za-z]+$/.test(text), isForbiddenMethod = method => /^(connect|trace|track)$/i.test(method);
const usualMethod = method => /^(delete|get|head|options|post|put)$/i.test(method) ? method.toUpperCase() : method;
const hiddenValues = (proto, names) => {  // what's in the object's store, for everyone to see
    for (const name of names)
        defineProperty(proto, name, { get() { return store(this)[name]; }, enumerable: true, configurable: true });
};

// The lines at the start of a question or an answer, each as [name in small letters, value, name as it was written].
class Headers {
    constructor(lines = undefined) {
        assign(store(this), { list: [], guard: 'none' });
        addLines(this, lines, "Failed to construct 'Headers'");
    }
    append(name, value) { addLine(this, name, value, "Failed to execute 'append' on 'Headers'"); }
    set(name, value) {
        const line = checkLine(this, name, value, "Failed to execute 'set' on 'Headers'");
        if (line)
            store(this).list = [...store(this).list.filter(one => one[0] !== line[0]), line];
    }
    delete(name) {
        const line = checkLine(this, name, '', "Failed to execute 'delete' on 'Headers'");
        if (line)
            store(this).list = store(this).list.filter(one => one[0] !== line[0]);
    }
    get(name) { return lineOf(this, checkName(name, 'get')); }
    has(name) { return lineOf(this, checkName(name, 'has')) !== null; }
    getSetCookie() { return store(this).list.filter(line => line[0] === 'set-cookie').map(line => line[1]); }
    forEach(callback, self) {
        for (const [name, value] of sortedLines(this))
            Reflect.apply(callback, self, [value, name, this]);
    }
    *entries() { yield* sortedLines(this); }
    *keys() {
        for (const [name] of sortedLines(this))
            yield name;
    }
    *values() {
        for (const [, value] of sortedLines(this))
            yield value;
    }
}
Headers.prototype[Symbol.iterator] = Headers.prototype.entries;
const checkName = (name, where) => isToken(`${name}`) ? `${name}`.toLowerCase() : (() => { throw new TypeError(`Failed to execute '${where}' on 'Headers': Invalid name`); })();
function checkLine(headers, name, value, where) {  // returns nothing if a page can't write it
    const { guard } = store(headers);
    name = `${name}`, value = `${value}`.replace(/^[\t\n\r ]+|[\t\n\r ]+$/g, '');
    if (!isToken(name) || /[\0\r\n]|[^\0-\xff]/.test(value))
        throw new TypeError(`${where}: Invalid ${isToken(name) ? 'value' : 'name'}`);
    if (guard === 'immutable')
        throw new TypeError(`${where}: Headers are immutable`);
    const small = name.toLowerCase(), rate = guard.startsWith('request') ? native.rateLine(small, value) : 2;
    return !rate || (guard === 'request-no-cors' && rate < 2) || (guard === 'response' && /^set-cookie2?$/.test(small)) ? null : [small, value, name];
}
function addLine(headers, name, value, where) {
    const line = checkLine(headers, name, value, where);
    if (line)
        store(headers).list.push(line);
}
function addLines(headers, lines, where) {
    if (lines === undefined)
        return;
    if (typeof lines !== 'object' || lines === null)
        throw new TypeError(`${where}: The provided value is not of type '(record<ByteString, ByteString> or sequence<sequence<ByteString>>)'.`);
    for (const pair of typeof lines[Symbol.iterator] === 'function' ? [...lines].map(pair => [...pair]) : keys(lines).map(name => [name, lines[name]])) {
        if (pair.length !== 2)
            throw new TypeError(`${where}: Invalid value`);
        addLine(headers, pair[0], pair[1], where);
    }
}
const lineOf = (headers, name) => {
    const found = store(headers).list.filter(line => line[0] === name);
    return found.length ? found.map(line => line[1]).join(', ') : null;
};
const sortedLines = headers => {
    const names = [...new Set(store(headers).list.map(line => line[0]))].sort();
    return names.flatMap(name => name === 'set-cookie' ? headers.getSetCookie().map(value => [name, value]) : [[name, lineOf(headers, name)]]);
};
const newHeaders = (guard, lines, where) => {
    const headers = new Headers();
    store(headers).guard = guard;
    addLines(headers, lines, where);
    return headers;
};
const headersOf = text => {      // of an answer, where net.c has already taken out what a page doesn't get to see
    const headers = new Headers();
    store(headers).list = text.split('\n').filter(Boolean).map(line => {
        const at = line.indexOf(':'), name = line.slice(0, at);
        return [name.toLowerCase(), line.slice(at + 1), name];
    });
    store(headers).guard = 'immutable';
    return headers;
};

// What someone sends or gets: { bytes, stream, type, isUsed, rest }. A stream is only made of the bytes if a page wants one. The rest
// is what's still missing of an answer: { parts, size, isOver, isLost, error, wake, stop }, with the parts that nobody has read yet.
const mostWaiting = 32 << 20;
function bodyOf(value) {
    if (value instanceof ReadableStream) {
        if (value.locked || store(value).isTouched)
            throw new TypeError('ReadableStream object that is locked or disturbed can\'t be a body');
        return { stream: value };
    }
    if (value instanceof Blob)
        return { bytes: store(value).bytes, type: value.type };
    if (isBuffer(value) || isView(value))
        return { bytes: bytesIn(value).slice() };
    if (value instanceof FormData)
        return writeFormData(value);
    return { bytes: native.bytes(`${value}`), type: value instanceof URLSearchParams ? 'application/x-www-form-urlencoded;charset=UTF-8' : 'text/plain;charset=UTF-8' };
}
const isUsed = body => !!body && (!!body.isUsed || (!!body.stream && !!store(body.stream).isTouched));
function giveBody(object, value) {
    const data = store(object);
    data.body = bodyOf(value);
    if (data.body.type && lineOf(data.headers, 'content-type') === null)
        addLine(data.headers, 'content-type', data.body.type);
}
function copyBody(body, where) {
    if (isUsed(body) || body?.stream?.locked)
        throw new TypeError(`${where} body is already used`);
    if (!body?.stream && !body?.rest)
        return body && { ...body };
    const [mine, other] = streamFor(body).tee();
    body.stream = mine;
    return { ...body, stream: other };
}
async function readBody(object, where) {
    const { body } = store(object), wrong = isUsed(body) ? 'body stream already read' : body?.stream?.locked ? 'body stream is locked' : null;
    if (wrong)
        throw new TypeError(`Failed to execute '${where}' on '${object instanceof Response ? 'Response' : 'Request'}': ${wrong}`);
    if (!body?.stream) {
        if (body)
            body.isUsed = true;
        while (body?.rest && !body.rest.isOver)
            await newsOf(body.rest);
        if (body?.rest?.error)
            throw body.rest.isLost ? new TypeError('Failed to fetch') : body.rest.error;
        return body?.rest ? takeParts(body.rest) : body?.bytes ?? new Uint8Array();
    }
    const reader = body.stream.getReader(), parts = [];
    for (;;) {
        const { value, done } = await reader.read();
        if (done)
            return joinBytes(parts);
        if (!(value instanceof Uint8Array))
            throw new TypeError('Received non-Uint8Array chunk');
        parts.push(value.slice());
    }
}
function takeParts(rest) {
    rest.size = 0;
    return joinBytes(rest.parts.splice(0));
}
const newsOf = rest => new Promise(resolve => { rest.wake = resolve; });
const streamOfRest = rest => new ReadableStream({
    type: 'bytes',
    async pull(controller) {
        while (!rest.parts.length && !rest.isOver)
            await newsOf(rest);
        if (rest.parts.length)
            controller.enqueue(takeParts(rest));
        else if (rest.error)
            controller.error(rest.error);
        else
            controller.close();
    },
    cancel() { rest.stop(); },
});
function streamFor(body) {
    if (!body.stream) {
        body.stream = body.rest && !body.isUsed ? streamOfRest(body.rest) : streamOf(body.isUsed ? new Uint8Array() : body.bytes);
        store(body.stream).isTouched = !!body.isUsed;
    }
    return body.stream;
}
function endRest(rest, error = null) {
    if (!rest.isOver)
        assign(rest, { isOver: true, error }).wake();
}
function loseRest(rest) {
    rest.isLost = true;
    endRest(rest, new TypeError('network error'));
}
const bodyParts = {
    get body() {
        const { body } = store(this);
        return body && streamFor(body);
    },
    get bodyUsed() { return isUsed(store(this).body); },
    async arrayBuffer() { return (await readBody(this, 'arrayBuffer')).slice().buffer; },
    async blob() { return blobOf(await readBody(this, 'blob'), lineOf(this.headers, 'content-type') ?? ''); },
    async bytes() { return (await readBody(this, 'bytes')).slice(); },
    async formData() {           // shortcut: only what's written like an address, because answers with files in them are rare
        const bytes = await readBody(this, 'formData'), form = new FormData();
        if (!/^application\/x-www-form-urlencoded/i.test(lineOf(this.headers, 'content-type')))
            throw new TypeError('Failed to fetch');
        store(form).list = readForm(textFrom(bytes));
        return form;
    },
    async json() { return JSON.parse(withoutMark(textFrom(await readBody(this, 'json')))); },
    async text() { return withoutMark(textFrom(await readBody(this, 'text'))); },
};

const hasNoBody = status => status === 101 || status === 103 || status === 204 || status === 205 || status === 304;
class Response {
    constructor(body = null, options) {
        const { status = 200, statusText = '', headers } = options ?? {}, code = status & 0xffff, where = "Failed to construct 'Response'";
        if (code < 200 || code > 599)
            throw new RangeError(`${where}: The status provided (${code}) is outside the range [200, 599].`);
        if (/[^\t\x20-\x7e\x80-\xff]/.test(statusText))
            throw new TypeError(`${where}: Invalid statusText`);
        assign(store(this), { type: 'default', url: '', redirected: false, status: code, statusText: `${statusText}`, headers: newHeaders('response', headers, where), body: null });
        if (body === null)
            return;
        if (hasNoBody(code))
            throw new TypeError(`${where}: Response with null body status cannot have body`);
        giveBody(this, body);
    }
    get ok() { return this.status >= 200 && this.status < 300; }
    clone() {
        const copy = create(Response.prototype), data = store(this);
        assign(store(copy), data, { body: copyBody(data.body, "Failed to execute 'clone' on 'Response': Response"), headers: newHeaders('none') });
        assign(store(store(copy).headers), store(data.headers));
        return copy;
    }
    static error() { return responseOf(['error', 0, '', '', '', false, null]); }
    static redirect(address, status = 302) {
        const url = readURL(`${address}`, readURL(document.baseURI));
        if (!url)
            throw new TypeError(`Failed to execute 'redirect' on 'Response': Failed to parse URL from ${address}`);
        if (![301, 302, 303, 307, 308].includes(status))
            throw new RangeError("Failed to execute 'redirect' on 'Response': Invalid status code");
        const response = new Response(null, { status, headers: { Location: writeURL(url) } });
        store(response.headers).guard = 'immutable';
        return response;
    }
    static json(value, options) {
        const text = JSON.stringify(value);
        if (text === undefined)
            throw new TypeError("Failed to execute 'json' on 'Response': The data is not JSON serializable");
        const response = new Response(text, options);
        if (lineOf(new Headers(options?.headers), 'content-type') === null)
            response.headers.set('content-type', 'application/json');
        return response;
    }
}
hiddenValues(Response.prototype, ['type', 'url', 'redirected', 'status', 'statusText', 'headers']);
show(Response.prototype, bodyParts);
function responseOf([type, status, statusText, lines, url, redirected, bytes], hasBody = true) {
    const response = create(Response.prototype);
    assign(store(response), { type, url: url.replace(/#.*/s, ''), redirected, status, statusText, headers: headersOf(lines), body: bytes && hasBody && !hasNoBody(status) ? { bytes } : null });
    return response;
}

const choices = { mode: ['same-origin', 'cors', 'no-cors', 'navigate'], credentials: ['omit', 'same-origin', 'include'], redirect: ['follow', 'error', 'manual'],
    cache: ['default', 'no-store', 'reload', 'no-cache', 'force-cache', 'only-if-cached'], priority: ['high', 'low', 'auto'],
    referrerPolicy: ['', 'no-referrer', 'no-referrer-when-downgrade', 'same-origin', 'origin', 'strict-origin', 'origin-when-cross-origin', 'strict-origin-when-cross-origin', 'unsafe-url'] };
class Request {
    constructor(input, options) {
        const wrong = message => { throw new TypeError(`Failed to construct 'Request': ${message}`); };
        if (!arguments.length)
            wrong('1 argument required, but only 0 present.');
        const from = input instanceof Request ? store(input) : null, url = from ? null : readURL(`${input}`, readURL(document.baseURI)), wants = options ?? {};
        if (!from && !url)
            wrong(`Failed to parse URL from ${input}`);
        if (url && (url.user || url.password))
            wrong(`Request cannot be constructed from a URL that includes credentials: ${input}`);
        const data = assign(store(this), from ?? { url: writeURL(url), method: 'GET', mode: 'cors', credentials: 'same-origin', redirect: 'follow', cache: 'default', priority: 'auto',
                                                   referrer: 'about:client', referrerPolicy: '', integrity: '', keepalive: false, destination: '', isHistoryNavigation: false }, { body: null });
        for (const name in choices)
            if (wants[name] !== undefined) {
                data[name] = `${wants[name]}`;
                if (!choices[name].includes(data[name]))
                    wrong(`Failed to read the '${name}' property from 'RequestInit': The provided value '${data[name]}' is not a valid enum value of type Request${name[0].toUpperCase()}${name.slice(1)}.`);
            }
        if (wants.mode === 'navigate')
            wrong("Cannot construct a Request with a RequestInit whose mode member is set as 'navigate'.");
        if (wants.method !== undefined) {
            const method = `${wants.method}`;
            if (!isToken(method) || isForbiddenMethod(method))
                wrong(`'${method}' ${isToken(method) ? 'HTTP method is unsupported' : 'is not a valid HTTP method'}.`);
            data.method = usualMethod(method);
        }
        if (data.mode === 'no-cors' && !/^(GET|HEAD|POST)$/.test(data.method))
            wrong(`'${data.method}' is unsupported in no-cors mode.`);
        if (wants.signal && !(wants.signal instanceof AbortSignal))
            wrong("Failed to read the 'signal' property from 'RequestInit': Failed to convert value to 'AbortSignal'.");
        assign(data, { integrity: `${wants.integrity ?? data.integrity}`, keepalive: !!(wants.keepalive ?? data.keepalive), referrer: `${wants.referrer ?? data.referrer}`, signal: null,
                       stoppedBy: wants.signal === undefined ? from?.signal ?? from?.stoppedBy : wants.signal,
                       headers: newHeaders(data.mode === 'no-cors' ? 'request-no-cors' : 'request', wants.headers ?? (from ? store(from.headers).list.map(line => [line[2], line[1]]) : undefined),
                                           "Failed to construct 'Request'") });
        const body = wants.body ?? null;
        if ((body !== null || (from?.body && !isUsed(from.body))) && /^(GET|HEAD)$/.test(data.method))
            wrong('Request with GET/HEAD method cannot have body.');
        if (body !== null) {
            giveBody(this, body);
        } else if (from?.body) {
            if (isUsed(from.body))
                wrong('Cannot construct a Request with a Request object that has already been used.');
            data.body = from.body;
            from.body = { bytes: new Uint8Array(), isUsed: true };
        }
    }
    get signal() {               // only made if someone wants it, because most of the time, nobody does
        const data = store(this);
        return data.signal ??= AbortSignal.any([data.stoppedBy].filter(Boolean));
    }
    get duplex() { return 'half'; }
    clone() {
        const data = store(this), body = copyBody(data.body, "Failed to execute 'clone' on 'Request': Request"), copy = create(Request.prototype);
        assign(store(copy), data, { body, signal: null, stoppedBy: this.signal, headers: newHeaders('none') });
        assign(store(store(copy).headers), store(data.headers));
        return copy;
    }
}
hiddenValues(Request.prototype, ['url', 'method', 'mode', 'credentials', 'redirect', 'cache', 'referrer', 'referrerPolicy', 'integrity', 'keepalive', 'destination', 'isHistoryNavigation', 'headers']);
show(Request.prototype, bodyParts);
share({ Headers, Request, Response });

// Asks for something. `tell` gets the answer later, as net.c makes it, or null.
const asked = new Map();
function askWeb({ url, method, headers, body, mode, credentials, redirect }, tell, waits = false) {
    if (/^(data|blob):/.test(url)) {
        const answer = answerFromHere(url);
        return waits ? answer : later(() => tell(answer, true));
    }
    const written = new Map(store(headers).list.map(line => [line[0], `${line[2]}: ${lineOf(headers, line[0])}\r\n`])), lines = [...written.values()].join('');
    const result = native.request(url.replace(/#.*/s, ''), method, lines, body?.bytes ?? null, choices.mode.indexOf(mode), choices.credentials.indexOf(credentials), choices.redirect.indexOf(redirect), waits);
    if (!waits)
        asked.set(result, tell);
    return result;
}
function dropQuestion(number) {
    if (asked.delete(number))
        native.dropRequest(number);
}
// First the start of an answer comes, with a part of the rest, and then all other parts. `tell` gets the start, whether that's all, and whether
// something is lost. It returns what gets the other parts, in the same way.
function answered(number, answer, bytes, isAll, isLost) {
    const tell = asked.get(number);
    if (isAll)
        asked.delete(number);
    if (answer === undefined) {
        tell?.(bytes, isAll, isLost);
        return;
    }
    const next = tell?.(answer, isAll, isLost);
    if (!isAll && asked.has(number))
        asked.set(number, next ?? nothing);
}

// Some addresses are the data itself, or lead to something that a script has made.
function answerFromHere(address) {
    const plain = address.replace(/#.*/s, ''), blob = blobs.get(plain);
    if (blob)
        return ['basic', 200, 'OK', `content-length:${blob.size}\ncontent-type:${blob.type}\n`, plain, false, store(blob).bytes];
    const comma = plain.indexOf(',');
    if (!plain.startsWith('data:') || comma < 0)
        return null;
    const head = plain.slice(5, comma).trim(), isBase64 = /; *base64$/i.test(head), type = head.replace(/; *base64$/i, ''), data = plain.slice(comma + 1);
    let bytes = native.unescape(data, true);
    try {
        bytes = isBase64 ? Uint8Array.from(window.atob(textFrom(bytes)), letter => letter.charCodeAt(0)) : bytes;
    } catch {
        return null;
    }
    return ['basic', 200, 'OK', `content-type:${!type ? 'text/plain;charset=US-ASCII' : type[0] === ';' ? `text/plain${type}` : type}\n`, plain, false, bytes];
}

show(window, {
    fetch(input) {
        const args = arguments;
        return new Promise((resolve, reject) => {
            const request = new Request(...args), data = store(request), { stoppedBy } = data;
            let number = 0, isOver = false;
            let rest = null;
            const stop = () => {
                isOver = true;
                dropQuestion(number);
                if (rest)
                    endRest(rest, stoppedBy.reason);
                reject(stoppedBy.reason);
            };
            if (stoppedBy?.aborted) {
                stop();
                return;
            }
            stoppedBy?.addEventListener('abort', stop, { once: true });
            const tell = (answer, isAll, isLost) => {
                const end = () => stoppedBy?.removeEventListener('abort', stop);
                if (isAll)
                    end();
                if (!answer) {
                    reject(new TypeError('Failed to fetch'));
                    return undefined;
                }
                const response = responseOf(answer, data.method !== 'HEAD'), { body } = store(response);
                if (body && (!isAll || isLost))
                    body.rest = rest = { parts: [body.bytes].filter(bytes => bytes.length), size: body.bytes.length, isOver: false, error: null, wake: nothing, stop() { end(); dropQuestion(number); } };
                if (isLost)
                    loseRest(rest);
                resolve(response);
                return (bytes, isLast, isLost) => {
                    if (rest && bytes.length) {
                        rest.parts.push(bytes);
                        rest.size += bytes.length;
                    }
                    if (rest?.size > mostWaiting) {
                        rest.stop();
                        loseRest(rest);
                    } else if (isLast) {
                        end();
                        if (rest)
                            (isLost ? loseRest : endRest)(rest);
                    } else if (bytes.length) {
                        rest?.wake();
                    }
                };
            };
            if (!data.body?.stream) {
                number = askWeb(data, tell);
                return;
            }
            readBody(request, 'fetch').then(bytes => {
                if (!isOver)
                    number = askWeb({ ...data, body: { bytes } }, tell);
            }, reject);
        });
    },
});

// The same in an older way.
class XMLHttpRequestEventTarget extends EventTarget {}
class XMLHttpRequestUpload extends XMLHttpRequestEventTarget {}
giveHandlers(XMLHttpRequestEventTarget.prototype, ['loadstart', 'progress', 'abort', 'error', 'load', 'timeout', 'loadend']);
const answerKinds = ['', 'arraybuffer', 'blob', 'document', 'json', 'text'];
class XMLHttpRequest extends XMLHttpRequestEventTarget {
    constructor() {
        super();
        assign(store(this), { readyState: 0, upload: create(XMLHttpRequestUpload.prototype), timeout: 0, withCredentials: false, kind: '', answer: null, isSent: false, isUploading: false,
                              isAsync: true, headers: null, number: 0, timer: 0, turn: 0, forced: null, made: undefined });
    }
    get timeout() { return store(this).timeout; }
    set timeout(value) {
        const data = store(this);
        if (!data.isAsync)
            fail('InvalidAccessError', "Failed to set the 'timeout' property on 'XMLHttpRequest': Timeouts cannot be set for synchronous requests made from a document.");
        data.timeout = +value || 0;
        if (data.isSent)
            startTimeout(this);
    }
    get withCredentials() { return store(this).withCredentials; }
    set withCredentials(value) {
        const data = store(this);
        if (data.readyState > 1 || data.isSent)
            fail('InvalidStateError', "Failed to set the 'withCredentials' property on 'XMLHttpRequest': The value may only be set if the object's state is UNSENT or OPENED.");
        data.withCredentials = !!value;
    }
    get responseType() { return store(this).kind; }
    set responseType(value) {
        const data = store(this);
        if (!answerKinds.includes(`${value}`))
            return;
        if (!data.isAsync)
            fail('InvalidAccessError', "Failed to set the 'responseType' property on 'XMLHttpRequest': The response type cannot be changed for synchronous requests made from a document.");
        if (data.readyState > 2)
            fail('InvalidStateError', "Failed to set the 'responseType' property on 'XMLHttpRequest': The response type cannot be set if the object's state is LOADING or DONE.");
        data.kind = `${value}`;
    }
    open(method, address, isAsync = true) {
        const data = store(this), where = "Failed to execute 'open' on 'XMLHttpRequest'", url = readURL(`${address}`, readURL(document.baseURI));
        method = `${method}`;
        if (!isToken(method))
            fail('SyntaxError', `${where}: '${method}' is not a valid HTTP method.`);
        if (isForbiddenMethod(method))
            fail('SecurityError', `${where}: '${method}' HTTP method is unsupported.`);
        if (!url)
            fail('SyntaxError', `${where}: Invalid URL`);
        if (!isAsync && (data.timeout || data.kind))
            fail('InvalidAccessError', `${where}: Synchronous requests from a document must not set a ${data.timeout ? 'timeout' : 'response type'}.`);
        stopXHR(data);
        assign(data, { url: writeURL(url), method: usualMethod(method), isAsync: !!isAsync, isSent: false, headers: newHeaders('request'), answer: null, made: undefined, xml: undefined });
        if (data.readyState !== 1)
            setXHR(this, 1);
    }
    setRequestHeader(name, value) {
        const data = store(this), where = "Failed to execute 'setRequestHeader' on 'XMLHttpRequest'";
        if (data.readyState !== 1 || data.isSent)
            fail('InvalidStateError', `${where}: The object's state must be OPENED.`);
        const clean = `${value}`.replace(/^[\t\n\r ]+|[\t\n\r ]+$/g, '');
        if (!isToken(`${name}`) || /[\0\r\n]/.test(clean))
            fail('SyntaxError', `${where}: '${isToken(`${name}`) ? clean : name}' is not a valid HTTP header field ${isToken(`${name}`) ? 'value' : 'name'}.`);
        addLine(data.headers, name, clean, where);
    }
    send(body = null) {
        const data = store(this);
        if (data.readyState !== 1 || data.isSent)
            fail('InvalidStateError', "Failed to execute 'send' on 'XMLHttpRequest': The object's state must be OPENED.");
        const made = body === null || /^(GET|HEAD)$/.test(data.method) ? null : nodeKind(body) === 9
            ? { bytes: native.bytes(new XMLSerializer().serializeToString(body)), type: `${body.contentType === 'text/html' ? 'text/html' : 'application/xml'};charset=UTF-8` } : bodyOf(body);
        const type = lineOf(data.headers, 'content-type');
        if (made?.type && type === null)
            addLine(data.headers, 'Content-Type', made.type);
        else if (type !== null && typeof body === 'string' && /charset=/i.test(type) && !/charset="?utf-8/i.test(type))
            data.headers.set('Content-Type', type.replace(/charset=[^;]*/i, 'charset=UTF-8'));
        const question = { ...data, body: made, mode: 'cors', credentials: data.withCredentials ? 'include' : 'same-origin', redirect: 'follow' };
        data.isSent = true;
        if (!data.isAsync) {
            data.answer = askWeb(question, null, true);
            data.isSent = false;
            if (!data.answer) {
                data.readyState = 4;
                fail('NetworkError', `Failed to execute 'send' on 'XMLHttpRequest': Failed to load '${data.url}'.`);
            }
            startReading(data);
            setXHR(this, 4);
            tellProgress(this, 'load', 'loadend');
            return;
        }
        const turn = data.turn;
        data.isUploading = !!made?.bytes.length;
        fire(this, 'loadstart', { loaded: 0, total: 0 }, ProgressEvent);
        if (data.isUploading)
            fire(data.upload, 'loadstart', { lengthComputable: true, loaded: 0, total: made.bytes.length }, ProgressEvent);
        if (data.turn !== turn || !data.isSent)
            return;
        data.sentSize = made?.bytes.length;
        data.number = askWeb(question, (answer, isAll, isLost) => tellXHR(this, answer, isAll, isLost));
        startTimeout(this);
    }
    abort() {
        const data = store(this), wasBusy = data.isSent;
        stopXHR(data);
        if (wasBusy)
            endXHR(this, 'abort');
        if (data.readyState === 4)
            assign(data, { readyState: 0, answer: null, made: undefined, xml: undefined });
    }
    get status() { return store(this).answer?.[1] ?? 0; }
    get statusText() { return store(this).answer?.[2] ?? ''; }
    get responseURL() { return store(this).answer?.[4].replace(/#.*/s, '') ?? ''; }
    getResponseHeader(name) { return store(this).answer ? lineOf(headersOf(store(this).answer[3]), `${name}`.toLowerCase()) : null; }
    getAllResponseHeaders() { return store(this).answer ? sortedLines(headersOf(store(this).answer[3])).map(([name, value]) => `${name}: ${value}\r\n`).join('') : ''; }
    overrideMimeType(type) {
        if (store(this).readyState > 2)
            fail('InvalidStateError', "Failed to execute 'overrideMimeType' on 'XMLHttpRequest': MimeType cannot be overridden when the state is LOADING or DONE.");
        store(this).forced = `${type}`;
    }
    get response() {
        const data = store(this);
        if (data.kind === '' || data.kind === 'text')
            return this.responseText;
        return data.readyState === 4 && data.answer ? data.made ??= makeAnswer(data) : null;
    }
    get responseText() {
        const data = store(this);
        if (data.kind !== '' && data.kind !== 'text')
            fail('InvalidStateError', `Failed to read the 'responseText' property from 'XMLHttpRequest': The value is only accessible if the object's 'responseType' is '' or 'text' (was '${data.kind}').`);
        return data.readyState > 2 && data.answer ? readText(data) : '';
    }
    get responseXML() {
        const data = store(this);
        if (data.kind !== '' && data.kind !== 'document')
            fail('InvalidStateError', `Failed to read the 'responseXML' property from 'XMLHttpRequest': The value is only accessible if the object's 'responseType' is '' or 'document' (was '${data.kind}').`);
        if (data.kind === 'document')
            return this.response;
        return data.readyState === 4 && data.answer ? data.xml ??= documentOf(data) : null;
    }
}
hiddenValues(XMLHttpRequest.prototype, ['readyState', 'upload']);
giveHandlers(XMLHttpRequest.prototype, ['readystatechange']);
['UNSENT', 'OPENED', 'HEADERS_RECEIVED', 'LOADING', 'DONE'].forEach((name, value) => {
    for (const place of [XMLHttpRequest, XMLHttpRequest.prototype])
        defineProperty(place, name, { value, enumerable: true });
});
const typeOfAnswer = data => data.forced ?? lineOf(headersOf(data.answer[3]), 'content-type') ?? '';
const startReading = data => assign(data, { parts: data.answer[6] ? [data.answer[6]] : [], loaded: data.answer[6]?.length ?? 0, text: '', read: 0, isRead: false, decoder: null, toldAt: 0 });
const bytesOfAnswer = data => (data.parts = [joinBytes(data.parts)])[0];
function readText(data) {        // of what's here so far. Each part is only read once
    const [, name] = /charset="?([^";]+)/i.exec(typeOfAnswer(data)) ?? [];
    try {
        data.decoder ??= new TextDecoder(name);
    } catch {
        data.decoder = new TextDecoder();
    }
    while (data.read < data.parts.length)
        data.text += data.decoder.decode(data.parts[data.read++], { stream: true });
    if (data.readyState === 4 && !data.isRead) {
        data.isRead = true;
        data.text += data.decoder.decode();
    }
    return data.text;
}
function documentOf(data) {      // only if that's what came
    const type = typeOfAnswer(data).split(';')[0].trim().toLowerCase(), isHTML = type === 'text/html';
    if (!data.loaded || (isHTML ? data.kind !== 'document' : type && !/^(text|application)\/xml$|\+xml$/.test(type)))
        return null;
    const made = isHTML ? native.document(readText(data)) : readXML(readText(data));
    store(made).contentType = type || 'text/xml';
    return isHTML || !made.querySelector('parsererror') ? made : null;
}
function makeAnswer(data) {
    if (data.kind === 'arraybuffer')
        return bytesOfAnswer(data).slice().buffer;
    if (data.kind === 'blob')
        return blobOf(bytesOfAnswer(data), typeOfAnswer(data));
    if (data.kind === 'document')
        return documentOf(data);
    try {
        return JSON.parse(withoutMark(textFrom(bytesOfAnswer(data))));
    } catch {
        return null;
    }
}
function stopXHR(data) {
    data.turn++;
    dropQuestion(data.number);
    dropTimer(data.timer);
}
function startTimeout(xhr) {
    const data = store(xhr);
    dropTimer(data.timer);
    if (data.timeout)
        data.timer = later(() => {
            if (!data.isSent)
                return;
            stopXHR(data);
            endXHR(xhr, 'timeout');
        }, data.timeout);
}
function setXHR(xhr, state) {
    store(xhr).readyState = state;
    fire(xhr, 'readystatechange');
}
function endXHR(xhr, how) {      // without an answer
    const data = store(xhr);
    assign(data, { isSent: false, answer: null, made: undefined, xml: undefined });
    setXHR(xhr, 4);
    for (const target of data.isUploading ? [data.upload, xhr] : [xhr])
        for (const type of [how, 'loadend'])
            fire(target, type, {}, ProgressEvent);
    data.isUploading = false;
}
function tellProgress(xhr, ...types) {
    const { answer, loaded } = store(xhr), headers = headersOf(answer[3]), total = lineOf(headers, 'content-encoding') === null ? +lineOf(headers, 'content-length') : 0;
    for (const type of types)
        fire(xhr, type, { lengthComputable: total > 0, loaded, total }, ProgressEvent);
}
function tellXHR(xhr, answer, isAll, isLost) {
    const data = store(xhr), turn = data.turn, goesOn = () => data.turn === turn;  // a page can start over at any time
    const breakOff = () => {
        dropTimer(data.timer);
        endXHR(xhr, 'error');
    };
    if (!answer || isLost) {
        breakOff();
        return undefined;
    }
    if (data.isUploading) {
        data.isUploading = false;
        for (const type of ['progress', 'load', 'loadend'])
            fire(data.upload, type, { lengthComputable: true, loaded: data.sentSize, total: data.sentSize }, ProgressEvent);
    }
    data.answer = answer;
    startReading(data);
    setXHR(xhr, 2);
    const goOn = (isLast, isMore) => {
        const time = native.clock();
        if (goesOn() && isMore && (isLast || time > data.toldAt + 50)) {  // that's often enough
            data.toldAt = time;
            setXHR(xhr, 3);
            if (goesOn())
                tellProgress(xhr, 'progress');
        }
        if (!isLast || !goesOn())
            return;
        dropTimer(data.timer);
        data.isSent = false;
        setXHR(xhr, 4);
        for (const type of ['load', 'loadend'])
            if (goesOn())
                tellProgress(xhr, type);
    };
    goOn(isAll, data.loaded > 0);
    return (bytes, isLast, isBroken) => {
        if (!goesOn())
            return;
        if (isBroken || data.loaded > mostWaiting) {
            dropQuestion(data.number);
            breakOff();
            return;
        }
        if (bytes.length)
            data.parts.push(bytes);
        data.loaded += bytes.length;
        goOn(isLast, data.loaded > 0);
    };
}
share({ XMLHttpRequestEventTarget, XMLHttpRequestUpload, XMLHttpRequest });

function sendBeacon(address, value = null) {  // shortcut: what a page sends while it's left doesn't arrive, keep such orders in RYGAN if someone needs that
    const url = readURL(`${address}`, readURL(document.baseURI)), body = value === null ? null : bodyOf(value), headers = newHeaders('request');
    if (!url || !/^https?:$/.test(url.scheme))
        throw new TypeError(`Failed to execute 'sendBeacon' on 'Navigator': ${url ? 'Beacons are only supported over HTTP(S).' : 'The URL argument is ill-formed or unsupported.'}`);
    if (body?.bytes.length > 65536)
        return false;
    if (body?.type)
        addLine(headers, 'Content-Type', body.type);
    askWeb({ url: writeURL(url), method: 'POST', headers, body, mode: !body?.type || native.rateLine('content-type', body.type) === 2 ? 'no-cors' : 'cors', credentials: 'include', redirect: 'follow' }, nothing);
    return true;
}

// News from a server, one after the other. If the connection breaks, it asks again, and says which one was the last.
class EventSource extends EventTarget {
    constructor(address, { withCredentials = false } = {}) {
        super();
        const url = readURL(`${address}`, readURL(document.baseURI));
        if (!url)
            fail('SyntaxError', `Failed to construct 'EventSource': Cannot open an EventSource to '${address}'. The URL is invalid.`);
        assign(store(this), { url: writeURL(url), withCredentials: !!withCredentials, readyState: 0, number: 0, timer: 0, pause: 3000, lastId: '' });
        askForNews(this);
    }
    close() {
        const data = store(this);
        data.readyState = 2;
        dropTimer(data.timer);
        dropQuestion(data.number);
    }
}
hiddenValues(EventSource.prototype, ['url', 'withCredentials', 'readyState']);
giveHandlers(EventSource.prototype, ['open', 'message', 'error']);
function askForNews(source) {
    const data = store(source), headers = newHeaders('none', { Accept: 'text/event-stream', 'Cache-Control': 'no-cache' });
    if (data.lastId)
        store(headers).list.push(['last-event-id', data.lastId, 'Last-Event-ID']);
    data.number = askWeb({ url: data.url, method: 'GET', headers, body: null, mode: 'cors', credentials: data.withCredentials ? 'include' : 'same-origin', redirect: 'follow' }, (answer, isAll, isLost) => {
        if (!answer || answer[1] !== 200 || !/^text\/event-stream *(; *charset="?utf-?8"? *)?;?$/i.test(lineOf(headersOf(answer[3]), 'content-type') ?? '')) {
            const goesOn = !answer && !isLost;  // it's only over for good if that isn't what the page wants, or if it isn't allowed
            data.readyState = goesOn ? 0 : 2;
            dropQuestion(data.number);
            fire(source, 'error');
            if (goesOn && data.readyState === 0)
                askAgain(source);
            return undefined;
        }
        const decoder = new TextDecoder(), origin = originOf(readURL(answer[4])), news = { text: '', type: '', id: data.lastId, data: [] };
        data.readyState = 1;
        fire(source, 'open');
        const read = (bytes, isOver) => {  // lost or not, it asks again
            news.text += decoder.decode(bytes, { stream: true });
            for (let end; data.readyState === 1 && (end = /\r\n|\n|\r(?!$)/.exec(news.text));) {
                const line = news.text.slice(0, end.index);
                news.text = news.text.slice(end.index + end[0].length);
                readNews(source, news, line, origin);
            }
            if (!isOver || data.readyState !== 1)
                return;
            data.readyState = 0;
            fire(source, 'error');
            if (data.readyState === 0)
                askAgain(source);
        };
        read(answer[6], isAll);
        return read;
    });
}
function askAgain(source) {
    const data = store(source);
    data.timer = later(() => askForNews(source), data.pause);
}
function readNews(source, news, line, origin) {
    const data = store(source), [, name, value = ''] = /^([^:]*)(?:: ?(.*))?$/s.exec(line);
    if (name === 'data')
        news.data.push(value);
    else if (name === 'event')
        news.type = value;
    else if (name === 'id' && !value.includes('\0'))
        news.id = value;
    else if (name === 'retry' && /^\d+$/.test(value))
        data.pause = +value;
    if (line)
        return;
    const { type, data: lines } = news;  // an empty line means that this one is complete
    data.lastId = news.id;
    assign(news, { type: '', data: [] });
    if (lines.length)
        fire(source, type || 'message', { data: lines.join('\n'), origin, lastEventId: data.lastId }, MessageEvent);
}

// A line to a server that stays open in both directions. The rules for it are in net.c, and what's sent on it is in sockets.c.
const sockets = new Map();
class WebSocket extends EventTarget {
    constructor(address, protocols = []) {
        super();
        const url = readURL(`${address}`, readURL(document.baseURI)), where = "Failed to construct 'WebSocket'";
        if (!arguments.length)
            throw new TypeError(`${where}: 1 argument required, but only 0 present.`);
        if (!url)
            fail('SyntaxError', `${where}: The URL '${address}' is invalid.`);
        url.scheme = { 'http:': 'ws:', 'https:': 'wss:' }[url.scheme] ?? url.scheme;
        if (!/^wss?:$/.test(url.scheme) || url.hash !== null)
            fail('SyntaxError', url.hash === null ? `${where}: The URL's scheme must be either 'http', 'https', 'ws', or 'wss'. '${url.scheme.slice(0, -1)}' is not allowed.`
                : `${where}: The URL contains a fragment identifier ('${url.hash}'). Fragment identifiers are not allowed in WebSocket URLs.`);
        if (url.scheme === 'ws:' && location.protocol === 'https:')
            fail('SecurityError', `${where}: An insecure WebSocket connection may not be initiated from a page loaded over HTTPS.`);
        const list = typeof protocols === 'object' && protocols?.[Symbol.iterator] ? [...protocols].map(String) : [`${protocols}`], wrong = list.find(name => !isToken(name));
        if (wrong !== undefined)
            fail('SyntaxError', `${where}: The subprotocol '${wrong}' is invalid.`);
        const twice = list.find((name, i) => list.indexOf(name) < i);
        if (twice !== undefined)
            fail('SyntaxError', `${where}: The subprotocol '${twice}' is duplicated.`);
        const data = assign(store(this), { url: writeURL(url), readyState: 0, extensions: '', protocol: '', kind: 'blob', lost: 0 });
        data.number = native.socket(data.url.replace('ws', 'http'), list.join(', '));
        sockets.set(data.number, this);
    }
    get binaryType() { return store(this).kind; }
    set binaryType(value) {
        if (value === 'blob' || value === 'arraybuffer')
            store(this).kind = value;
    }
    get bufferedAmount() { return native.restOfSocket(store(this).number) + store(this).lost; }
    send(value) {
        need(arguments.length, 1, "send' on 'WebSocket");
        const data = store(this), isText = !(value instanceof Blob || isBuffer(value) || isView(value));
        if (data.readyState === 0)
            fail('InvalidStateError', "Failed to execute 'send' on 'WebSocket': Still in CONNECTING state.");
        const bytes = isText ? native.bytes(`${value}`) : value instanceof Blob ? store(value).bytes : bytesIn(value);
        if (data.readyState === 1)
            native.sendSocket(data.number, bytes, isText);
        else
            data.lost += bytes.length;
    }
    close(code = undefined, reason = '') {
        const data = store(this), where = "Failed to execute 'close' on 'WebSocket'";
        if (code !== undefined && (code = Math.min(Math.max(Math.trunc(code) || 0, 0), 65535)) !== 1000 && (code < 3000 || code > 4999))
            fail('InvalidAccessError', `${where}: The close code must be either 1000, or between 3000 and 4999. ${code} is neither.`);
        if (native.bytes(`${reason}`).length > 123)
            fail('SyntaxError', `${where}: The close reason must not be greater than 123 UTF-8 bytes.`);
        if (data.readyState > 1)
            return;
        native.closeSocket(data.number, data.readyState ? code ?? 1005 : 0, `${reason}`);
        data.readyState = 2;
    }
}
hiddenValues(WebSocket.prototype, ['url', 'readyState', 'extensions', 'protocol']);
giveHandlers(WebSocket.prototype, ['open', 'message', 'error', 'close']);
const socketNews = {
    open(socket, data, protocol) {
        assign(data, { readyState: 1, protocol });
        fire(socket, 'open');
    },
    message(socket, data, value) {
        const message = typeof value === 'string' ? value : data.kind === 'blob' ? blobOf(value, '') : value.buffer;
        fire(socket, 'message', { data: message, origin: originOf(readURL(data.url)) }, MessageEvent);
    },
    closing(socket, data) { data.readyState = 2; },
    close(socket, data, code, reason, wasClean, hasFailed) {
        data.readyState = 3;
        sockets.delete(data.number);
        if (hasFailed)
            fire(socket, 'error');
        fire(socket, 'close', { code, reason, wasClean }, window.CloseEvent);
    },
};
function tellSocket(number, what, ...args) {
    const socket = sockets.get(number), data = store(socket);
    if (what[0] === 'c' || data.readyState === (what === 'open' ? 0 : 1))  // once it closes, nothing else counts
        socketNews[what](socket, data, ...args);
}
for (const [kind, names] of [[EventSource, ['CONNECTING', 'OPEN', 'CLOSED']], [WebSocket, ['CONNECTING', 'OPEN', 'CLOSING', 'CLOSED']]])
    names.forEach((name, value) => {
        for (const place of [kind, kind.prototype])
            defineProperty(place, name, { value, enumerable: true });
    });
share({ EventSource, WebSocket });

defineProperty(Document.prototype, 'cookie', { enumerable: true, configurable: true,
    get() { return this === document ? native.cookies() : ''; },
    set(text) {
        if (this === document)
            native.setCookie(`${text}`);
    } });

// What a website keeps by itself: localStorage, and sessionStorage for as long as this window is open. In RYGAN's file, there's one
// line for each name and one for its value.
class Storage {
    constructor() { illegal(); }
    get length() { return store(this).values.size; }
    key(number) { return [...store(this).values.keys()][number] ?? null; }
    getItem(name) {
        need(arguments.length, 1, "getItem' on 'Storage");
        return store(this).values.get(`${name}`) ?? null;
    }
    setItem(name, value) {
        need(arguments.length, 2, "setItem' on 'Storage");
        keepValue(store(this), `${name}`, `${value}`);
    }
    removeItem(name) { keepValue(store(this), `${name}`, null); }
    clear() {
        const data = store(this);
        assign(data, { values: new Map(), changes: new Map(), isCleared: true, size: 0 });
        planSaving(data);
    }
}
share({ Storage });
const MOST_KEPT = 2 << 20;       // bytes for each website, see KEPT_ROOM in calls.h
const lineFor = text => `${JSON.stringify(text)}\n`, sizeFor = text => native.bytes(lineFor(text)).length;
function readKept(isSession) {
    const values = new Map();
    try {
        const list = JSON.parse(`[${native.kept(isSession).trim().replaceAll('\n', ',')}]`);
        for (let i = 0; i + 1 < list.length; i += 2)
            values.set(`${list[i]}`, `${list[i + 1]}`);
    } catch {}                   // someone has changed the file by hand
    return values;
}
function keepValue(data, name, value) {  // null takes it away
    const old = data.values.get(name);
    if (old === (value ?? undefined))
        return;
    const size = data.size + (value === null ? 0 : sizeFor(name) + sizeFor(value)) - (old === undefined ? 0 : sizeFor(name) + sizeFor(old));
    if (size > MOST_KEPT && value !== null)
        fail('QuotaExceededError', `Failed to execute 'setItem' on 'Storage': Setting the value of '${name}' exceeded the quota.`);
    data.size = size;
    data.changes.set(name, value);
    if (value === null)
        data.values.delete(name);
    else
        data.values.set(name, value);
    planSaving(data);
}
function planSaving(data) {      // some pages change things all the time, but once a second is enough
    if (!data.timer)
        data.timer = later(() => saveKept(data), Math.max(0, data.savedAt + 1000 - native.clock()));
}
function saveKept(data) {        // another window may have changed something else meanwhile
    if (!data.timer)
        return;
    dropTimer(data.timer);
    const values = data.isCleared ? new Map() : readKept(data.isSession);
    for (const [name, value] of data.changes)
        if (value === null)
            values.delete(name);
        else
            values.set(name, value);
    native.keep([...values].map(([name, value]) => lineFor(name) + lineFor(value)).join(''), data.isSession);
    assign(data, { changes: new Map(), isCleared: false, timer: 0, savedAt: native.clock() });
}
const storages = {};
for (const [place, isSession] of [['localStorage', false], ['sessionStorage', true]])
    defineProperty(window, place, { enumerable: true, configurable: true, get() { return storages[place] ??= makeStorage(isSession); } });
function makeStorage(isSession) {
    const isOurs = (target, name) => typeof name === 'symbol' || name in target;  // like getItem
    const proxy = new Proxy(create(Storage.prototype), {
        get: (target, name, self) => isOurs(target, name) ? Reflect.get(target, name, self) : data.values.get(name),
        set(target, name, value) {
            if (typeof name === 'symbol')
                return Reflect.set(target, name, value);
            if (name !== 'length')
                keepValue(data, name, `${value}`);
            return true;
        },
        has: (target, name) => data.values.has(name) || name in target,
        deleteProperty(target, name) {
            if (typeof name === 'symbol')
                return Reflect.deleteProperty(target, name);
            keepValue(data, name, null);
            return true;
        },
        ownKeys: target => [...data.values.keys(), ...Object.getOwnPropertySymbols(target)],
        getOwnPropertyDescriptor: (target, name) => data.values.has(name) ? { value: data.values.get(name), writable: true, enumerable: true, configurable: true }
            : Object.getOwnPropertyDescriptor(target, name),
        defineProperty(target, name, { value }) {
            keepValue(data, name, `${value}`);
            return true;
        },
    });
    const data = assign(store(proxy), { values: readKept(isSession), changes: new Map(), isCleared: false, isSession, timer: 0, savedAt: -1000, size: 0 });
    for (const [name, value] of data.values)
        data.size += sizeFor(name) + sizeFor(value);
    return proxy;
}

// Another page comes now. What this one does then still counts, but it can't stop that.
let isLeft = false;
function leave() {
    fire(window, 'beforeunload', { cancelable: true }, BeforeUnloadEvent);
    fire(window, 'pagehide', { persisted: false }, window.PageTransitionEvent);
    isLeft = true;
    fire(document, 'visibilitychange', { bubbles: true });
    fire(window, 'unload');
    for (const place in storages)
        saveKept(store(storages[place]));
}
