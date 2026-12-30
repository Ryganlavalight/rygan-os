
// Who wants to know when the page changes, and elements that a page has made itself.
class MutationRecord {}
for (const [name, usual] of [['type', ''], ['target', null], ['addedNodes', null], ['removedNodes', null], ['previousSibling', null], ['nextSibling', null], ['attributeName', null],
                             ['attributeNamespace', null], ['oldValue', null]])
    defineProperty(MutationRecord.prototype, name, { get() { return store(this)[name] ?? (name.endsWith('Nodes') ? store(this)[name] = native.noNodes() : usual); }, enumerable: true, configurable: true });

const waiting = new Set();       // observers that have something to tell
let watchCount = 0;
class MutationObserver {
    constructor(callback) {
        if (typeof callback !== 'function')
            throw new TypeError("Failed to construct 'MutationObserver': parameter 1 is not of type 'Function'.");
        assign(store(this), { callback, records: [], nodes: new Set() });
    }
    observe(node, options = {}) {
        if (!nodeKind(node))
            throw new TypeError("Failed to execute 'observe' on 'MutationObserver': parameter 1 is not of type 'Node'.");
        const { childList, subtree, attributeOldValue, attributeFilter, characterDataOldValue } = options;
        const attributes = options.attributes ?? !!(attributeOldValue || attributeFilter), characterData = options.characterData ?? !!characterDataOldValue;
        if (!childList && !attributes && !characterData)
            throw new TypeError("Failed to execute 'observe' on 'MutationObserver': The options object must set at least one of 'attributes', 'characterData', or 'childList' to true.");
        const wants = { observer: this, childList: !!childList, attributes, characterData, subtree: !!subtree, attributeOldValue, characterDataOldValue,
                        attributeFilter: attributeFilter ? [...attributeFilter] : null };
        const known = store(node), before = (known.watchers ??= []).findIndex(one => one.observer === this);
        if (before >= 0) {
            known.watchers[before] = wants;
            return;
        }
        known.watchers.push(wants);
        store(this).nodes.add(node);
        native.watch(++watchCount);
    }
    disconnect() {
        const data = store(this);
        for (const node of data.nodes) {
            store(node).watchers = store(node).watchers.filter(one => one.observer !== this);
            native.watch(--watchCount);
        }
        data.nodes.clear();
        data.records = [];
    }
    takeRecords() { return store(this).records.splice(0); }
}
share({ MutationObserver, MutationRecord });
defineProperty(window, 'WebKitMutationObserver', { value: MutationObserver, writable: true, configurable: true });

function changed(type, target, a, b, previousSibling, nextSibling) {
    const told = new Map();      // each of them gets it once
    for (let node = target; node; node = parentOf(node)) {
        const watchers = Store.has(node) ? store(node).watchers : undefined;
        for (let i = 0; watchers && i < watchers.length; i++) {
            const wants = watchers[i];
            if (!wants[type] || (node !== target && !wants.subtree) || (type === 'attributes' && wants.attributeFilter && !wants.attributeFilter.includes(a)))
                continue;
            const needsOld = wants[type === 'attributes' ? 'attributeOldValue' : 'characterDataOldValue'];
            told.set(wants.observer, told.get(wants.observer) || needsOld);
        }
    }
    for (const [observer, needsOld] of told) {
        const record = new MutationRecord();
        assign(store(record), type === 'childList' ? { type, target, addedNodes: a, removedNodes: b, previousSibling, nextSibling }
            : { type, target, attributeName: type === 'attributes' ? a : null, oldValue: needsOld ? b : null });
        store(observer).records.push(record);
        if (!waiting.size)
            Promise.resolve().then(tellObservers);
        waiting.add(observer);
    }
}
function tellObservers() {
    const all = [...waiting];
    waiting.clear();
    for (const observer of all) {
        const records = observer.takeRecords();
        if (records.length)
            call(store(observer).callback, observer, [records, observer]);
    }
}

// Elements like <my-menu>. The browser says when one of them comes, goes or changes, see changes.c.
const definitions = new Map(), awaited = new Map();
const goodName = /^[a-z][^\0-,/:-@[-^`{-\x7f]*-[^\0-,/:-@[-^`{-\x7f]*$/;
class CustomElementRegistry {
    constructor() { illegal(); }
    define(name, constructor, options = {}) {
        if (typeof constructor !== 'function')
            throw new TypeError("Failed to execute 'define' on 'CustomElementRegistry': parameter 2 is not of type 'Function'.");
        name = `${name}`;
        if (!goodName.test(name))
            fail('SyntaxError', `Failed to execute 'define' on 'CustomElementRegistry': "${name}" is not a valid custom element name`);
        if (definitions.has(name))
            fail('NotSupportedError', `Failed to execute 'define' on 'CustomElementRegistry': the name "${name}" has already been used with this registry`);
        if (madeBy.has(constructor))
            fail('NotSupportedError', "Failed to execute 'define' on 'CustomElementRegistry': this constructor has already been used with this registry");
        const { prototype } = constructor;
        if (typeof prototype !== 'object' || prototype === null)
            throw new TypeError("Failed to execute 'define' on 'CustomElementRegistry': constructor prototype is not an object");
        const definition = { name, constructor, tag: options.extends ? `${options.extends}`.toLowerCase() : name, making: [] };
        for (const callback of ['connectedCallback', 'disconnectedCallback', 'adoptedCallback', 'attributeChangedCallback'])
            definition[callback] = prototype[callback];
        definition.observed = definition.attributeChangedCallback ? [...constructor.observedAttributes ?? []].map(attribute => `${attribute}`.toLowerCase()) : [];
        definitions.set(name, definition);
        madeBy.set(constructor, definition);
        native.define(definition.tag);
        for (const element of document.querySelectorAll(definition.tag === name ? name : `${definition.tag}[is="${name}"]`))
            upgrade(element);
        awaited.get(name)?.done(constructor);
        awaited.delete(name);
    }
    get(name) { return definitions.get(name)?.constructor; }
    getName(constructor) { return madeBy.get(constructor)?.name ?? null; }
    whenDefined(name) {
        name = `${name}`;
        if (definitions.has(name))
            return Promise.resolve(definitions.get(name).constructor);
        if (!goodName.test(name))
            return Promise.reject(new DOMException(`'${name}' is not a valid custom element name`, 'SyntaxError'));
        if (!awaited.has(name)) {
            let done;
            awaited.set(name, { promise: new Promise(resolve => { done = resolve; }), done });
        }
        return awaited.get(name).promise;
    }
    upgrade(root) {
        if (nodeKind(root) === 1)
            upgrade(root);
        root.querySelectorAll?.('*').forEach(upgrade);
    }
}
const customElements = create(CustomElementRegistry.prototype);
share({ CustomElementRegistry });
show(window, { get customElements() { return customElements; } });

const definitionOf = element => definitions.get(element.localName) ?? (hasAttribute(element, 'is') ? definitions.get(getAttribute(element, 'is')) : undefined);
function upgrade(element) {
    const definition = definitionOf(element), known = store(element);
    if (!definition || known.custom !== undefined || definition.tag !== element.localName)
        return;
    known.custom = definition;
    native.custom(element);
    definition.making.push(element);
    try {
        if (new definition.constructor() !== element)
            throw new TypeError('The custom element constructor did not produce the element being upgraded.');
    } catch (error) {
        known.custom = null;
        report(error);
        return;
    } finally {
        definition.making.pop();
    }
    for (const name of definition.observed)
        if (hasAttribute(element, name))
            tellElement(element, 'attributeChangedCallback', name, null, getAttribute(element, name), null);
    if (element.isConnected)
        tellElement(element, 'connectedCallback');
}
function tellElement(element, callback, ...args) {
    const definition = store(element).custom;
    if (!definition || !definition[callback] || (callback === 'attributeChangedCallback' && !definition.observed.includes(args[0])))
        return;
    call(definition[callback], element, args);
}
