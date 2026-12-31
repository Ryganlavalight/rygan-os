// Parts with an inside of their own, like <my-button>, and what the page puts into the slots in there. See slots.c.
class ShadowRoot extends DocumentFragment {
    constructor() { illegal(); }
    get mode() { return native.shadowWays(this) & 1 ? 'closed' : 'open'; }
    get host() { return native.host(this); }
    get delegatesFocus() { return !!(native.shadowWays(this) & 2); }
    get slotAssignment() { return 'named'; }  // shortcut: slots only go by their names, add "manual" and slot.assign() if a page needs them
    get clonable() { return false; }
    get serializable() { return false; }
    get activeElement() {
        const found = native.seenFrom(native.focused(), this);
        return found && native.root(found) === this ? found : null;
    }
    get fullscreenElement() { return null; }
    get pointerLockElement() { return null; }
    get pictureInPictureElement() { return null; }
    elementFromPoint(x, y) { return native.seenFrom(native.at(x, y), this); }
    elementsFromPoint(x, y) { return seenAt(this, x, y); }
    getAnimations() { return []; }
    getSelection() { return window.getSelection(); }
}
const seenAt = (root, x, y) => [...new Set(Array.prototype.map.call(native.allAt(x, y), node => native.seenFrom(node, root)))];
share({ ShadowRoot });
show(ShadowRoot.prototype, withSheets);
giveHandlers(ShadowRoot.prototype, ['slotchange']);
native.looks('fragment', '#', ShadowRoot.prototype);

const withInsides = {            // of texts that can bring insides along
    setHTMLUnsafe(text) { this.replaceChildren(native.fragment(native.host(this) ?? this, text, true)); },
    getHTML() { return this.innerHTML; },  // shortcut: never with insides, only pages that check themselves ask for those
};
for (const kind of [Element, ShadowRoot])
    show(kind.prototype, withInsides);
show(Element.prototype, {
    attachShadow(init) {
        const fails = why => fail('NotSupportedError', `Failed to execute 'attachShadow' on 'Element': ${why}`);
        if (!/^(open|closed)$/.test(init?.mode))
            throw new TypeError(`Failed to execute 'attachShadow' on 'Element': Failed to read the 'mode' property from 'ShadowRootInit': ${init?.mode === undefined
                ? 'Required member is undefined.' : `The provided value '${init.mode}' is not a valid enum value of type ShadowRootMode.`}`);
        const known = native.shadow(this);
        if (known && native.shadowWays(known) & 4 && known.mode === init.mode) {  // that one was written into the page, and a script takes it over once
            native.takeOver(known);
            known.replaceChildren();
            return known;
        }
        if (known)
            fails('Shadow root cannot be created on a host which already hosts a shadow tree.');
        return native.attachShadow(this, init.mode === 'closed', !!init.delegatesFocus) ?? fails('This element does not support attachShadow');
    },
    get shadowRoot() {
        const found = native.shadow(this);
        return found && !(native.shadowWays(found) & 1) ? found : null;
    },
});
for (const kind of [Element, Text])
    show(kind.prototype, { get assignedSlot() {
        const slot = native.slotOf(this);
        return slot && !(native.shadowWays(native.root(slot)) & 1) ? slot : null;
    } });

const isInside = slot => !!native.host(native.root(slot));
function assignedTo(slot, isFlat) {  // flat means that slots which are shown in this one stand for what they show themselves
    const found = Array.from(native.assigned(slot));
    if (!isFlat || !isInside(slot))
        return found;
    return (found.length ? found : Array.from(slot.childNodes).filter(node => nodeKind(node) === 1 || nodeKind(node) === 3))
        .flatMap(node => node instanceof html.HTMLSlotElement && isInside(node) ? assignedTo(node, true) : [node]);
}
show(html.HTMLSlotElement.prototype, {
    assignedNodes({ flatten = false } = {}) { return assignedTo(this, flatten); },
    assignedElements({ flatten = false } = {}) { return assignedTo(this, flatten).filter(node => nodeKind(node) === 1); },
    assign() {},
});

// What an element that a page has made itself can tell the browser about itself, like what it's worth in a form.
class CustomStateSet {           // for :state()
    constructor() { illegal(); }
    get size() { return store(this).all.size; }
    has(name) { return store(this).all.has(`${name}`); }
    add(name) {
        store(this).all.add(`${name}`);
        tellStates(this);
        return this;
    }
    delete(name) {
        const had = store(this).all.delete(`${name}`);
        tellStates(this);
        return had;
    }
    clear() {
        store(this).all.clear();
        tellStates(this);
    }
    forEach(callback, self) { store(this).all.forEach(name => Reflect.apply(callback, self, [name, name, this])); }
    entries() { return store(this).all.entries(); }
    values() { return store(this).all.values(); }
}
for (const name of ['keys', Symbol.iterator])
    defineProperty(CustomStateSet.prototype, name, { value: CustomStateSet.prototype.values, writable: true, configurable: true });
const tellStates = states => { const { all, element } = store(states); native.hide(element, 'STATES', all.size ? [...all].join(' ') : null); };
class ElementInternals {
    constructor() { illegal(); }
    get states() {
        if (!store(this).states)
            assign(store(store(this).states = create(CustomStateSet.prototype)), { all: new Set(), element: store(this).element });
        return store(this).states;
    }
    get shadowRoot() { return native.shadow(store(this).element); }
    get form() { return native.form(fieldOf(this)); }
    get labels() { return labelsOf(fieldOf(this)); }
    get willValidate() { return !native.isOff(fieldOf(this)) && !fieldOf(this).closest('datalist'); }
    get validity() {
        const known = store(this);
        fieldOf(this);
        if (!known.validity)
            store(known.validity = create(ValidityState.prototype)).flags = {};
        return known.validity;
    }
    get validationMessage() { return store(this).message ?? ''; }
    setFormValue(value) {
        fieldOf(this);
        store(this).value = value === null || value === undefined || value instanceof FormData || value instanceof Blob ? value ?? null : `${value}`;
    }
    setValidity(flags = {}, message = '', anchor) {
        const isWrong = keys(flags).some(name => flags[name]);
        if (isWrong && !message)
            throw new TypeError("Failed to execute 'setValidity' on 'ElementInternals': The second argument should not be empty if one or more flags in the first argument are true.");
        store(this.validity).flags = { ...flags };
        assign(store(this), { message: isWrong ? `${message}` : '', anchor });
        native.setWrong(fieldOf(this), isWrong);
    }
    checkValidity() { return !this.willValidate || this.validity.valid || (fire(fieldOf(this), 'invalid', { cancelable: true }), false); }
    reportValidity() {
        const isRight = this.checkValidity();
        if (!isRight)
            (store(this).anchor ?? fieldOf(this)).focus();
        return isRight;
    }
}
const fieldOf = internals => {
    const { element } = store(internals);
    return store(element).custom?.isField ? element : fail('NotSupportedError', 'The target element is not a form-associated custom element.');
};
share({ ElementInternals, CustomStateSet });
show(HTMLElement.prototype, {
    attachInternals() {
        const known = store(this), fails = why => fail('NotSupportedError', `Failed to execute 'attachInternals' on 'HTMLElement': ${why}`);
        if (!known.custom)
            fails('Unable to attach ElementInternals to non-custom elements.');
        if (known.internals)
            fails('ElementInternals for the specified element was already attached.');
        known.internals = create(ElementInternals.prototype);
        store(known.internals).element = this;
        return known.internals;
    },
});
