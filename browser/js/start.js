// What the scripts of a page find in the browser. Whatever has to be quick is written in C, and in `native`. All files in here
// are one big function, from this one to end.js, so pages can't reach what's in it.
(function (native, window) {
'use strict';

const { create, defineProperty, getOwnPropertyDescriptors, keys, assign, freeze } = Object;
const hasOwn = Object.hasOwn;
const nothing = () => {};
const isObject = value => value !== null && (typeof value === 'object' || typeof value === 'function');  // like browsers ask for options. Lit hands them functions

// Gives any object a hidden place for what the browser has to remember about it.
class Store extends function (object) { return object; } {
    #things = create(null);
    static of(object) { return #things in object ? object.#things : new Store(object).#things; }
    static has(object) { return #things in object; }
}
const store = Store.of;

// Puts classes where pages find them, with the functions that are written in C.
function share(classes) {
    for (const name in classes) {
        const made = classes[name];
        defineProperty(window, name, { value: made, writable: true, configurable: true });
        if (made.prototype) {
            native.install(name, made.prototype);
            if (!hasOwn(made.prototype, Symbol.toStringTag))  // SVGRect is only another name for DOMRect
                defineProperty(made.prototype, Symbol.toStringTag, { value: name, configurable: true });
        }
    }
}

// Lets everyone see functions and values of an object, like browsers do.
function show(object, ...parts) {
    for (const part of parts) {
        const all = getOwnPropertyDescriptors(part);
        for (const name of Reflect.ownKeys(all))
            defineProperty(object, name, all[name]);
    }
    return object;
}

// Numbers with a name, which are the same for the class and for all of its objects, like Node.TEXT_NODE.
function named(kind, names, first = 0) {
    names.split(' ').forEach((name, i) => {
        for (const place of [kind, kind.prototype])
            defineProperty(place, name, { value: first + i, enumerable: true });
    });
}

const illegal = () => { throw new TypeError('Illegal constructor'); };
const need = (count, least, where) => {
    if (count < least)
        throw new TypeError(`Failed to execute '${where}': ${least} argument${least > 1 ? 's' : ''} required, but only ${count} present.`);
};

const errorCodes = { IndexSizeError: 1, HierarchyRequestError: 3, WrongDocumentError: 4, InvalidCharacterError: 5, NoModificationAllowedError: 7,
    NotFoundError: 8, NotSupportedError: 9, InUseAttributeError: 10, InvalidStateError: 11, SyntaxError: 12, InvalidModificationError: 13,
    NamespaceError: 14, InvalidAccessError: 15, TypeMismatchError: 17, SecurityError: 18, NetworkError: 19, AbortError: 20, URLMismatchError: 21, QuotaExceededError: 22,
    TimeoutError: 23, InvalidNodeTypeError: 24, DataCloneError: 25 };

class DOMException extends Error {
    constructor(message = '', name = 'Error') {
        super(message);
        defineProperty(this, 'name', { value: `${typeof name === 'object' && name ? name.name || 'Error' : name}`, configurable: true });
        if (name && name.cause !== undefined)
            defineProperty(this, 'cause', { value: name.cause, configurable: true, writable: true });
    }
    get code() { return errorCodes[this.name] || 0; }
}
named(DOMException, 'INDEX_SIZE_ERR DOMSTRING_SIZE_ERR HIERARCHY_REQUEST_ERR WRONG_DOCUMENT_ERR INVALID_CHARACTER_ERR NO_DATA_ALLOWED_ERR NO_MODIFICATION_ALLOWED_ERR NOT_FOUND_ERR '
    + 'NOT_SUPPORTED_ERR INUSE_ATTRIBUTE_ERR INVALID_STATE_ERR SYNTAX_ERR INVALID_MODIFICATION_ERR NAMESPACE_ERR INVALID_ACCESS_ERR VALIDATION_ERR TYPE_MISMATCH_ERR SECURITY_ERR NETWORK_ERR '
    + 'ABORT_ERR URL_MISMATCH_ERR QUOTA_EXCEEDED_ERR TIMEOUT_ERR INVALID_NODE_TYPE_ERR DATA_CLONE_ERR', 1);
share({ DOMException });
const fail = (name, message) => { throw new DOMException(message, name); };

// Someone may have a look at all errors that nobody caught. They're also what a developer would see.
let isReporting = false;
function report(error, type = 'error', promise = undefined) {
    const isError = error !== null && typeof error === 'object' && 'stack' in error;
    const message = isError ? `${error.name}: ${error.message}` : `${typeof error === 'symbol' ? String(error) : error}`;
    if (isReporting) {
        native.say(message);
        return;
    }
    isReporting = true;
    try {
        const place = isError && /(?:\(|at )([^\s()]+):(\d+):(\d+)\)?/.exec(error.stack) || [];
        const event = type === 'error'
            ? new ErrorEvent('error', { message: `Uncaught ${message}`, filename: place[1] || location.href, lineno: +place[2] || 0, colno: +place[3] || 0, error, cancelable: true })
            : new PromiseRejectionEvent(type, { promise, reason: error, cancelable: true });
        if (dispatch(window, event, true) && type !== 'rejectionhandled')
            native.say(`Uncaught ${type === 'error' ? '' : '(in promise) '}${message}${isError ? '\n' + error.stack : ''}`);
    } finally {
        isReporting = false;
    }
}

// Calls a function of the page. Nothing that goes wrong in there gets out.
let running = 0;                 // how many of them are waiting for each other
function call(callback, self, args) {
    running++;
    try {
        return Reflect.apply(callback, self, args);
    } catch (error) {
        report(error);
    } finally {
        running--;
    }
}
