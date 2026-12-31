
// Fields and forms.
const typesOfInput = ('hidden text search tel url email password date month week time datetime-local number range color checkbox radio file submit image reset button').split(' ');
const withDefault = new Set(['hidden', 'submit', 'image', 'reset', 'button']);
const withMarks = new Set(['text', 'search', 'tel', 'url', 'password']);    // someone can select a part of it
const numberFormat = /^-?(\d+(\.\d+)?|\.\d+)([eE][-+]?\d+)?$/;
const dateFormats = { date: /^\d{4,}-(0[1-9]|1[0-2])-(0[1-9]|[12]\d|3[01])$/, month: /^\d{4,}-(0[1-9]|1[0-2])$/, week: /^\d{4,}-W(0[1-9]|[1-4]\d|5[0-3])$/,
    time: /^([01]\d|2[0-3]):[0-5]\d(:[0-5]\d(\.\d{1,3})?)?$/, 'datetime-local': /^\d{4,}-\d\d-\d\d[T ]\d\d:\d\d(:\d\d(\.\d{1,3})?)?$/ };

function cleanValue(field, type, text) {
    if (type === 'number')
        return numberFormat.test(text) ? text : '';
    if (dateFormats[type])
        return dateFormats[type].test(text) ? text : '';
    if (type === 'color')
        return /^#[0-9a-f]{6}$/i.test(text) ? text.toLowerCase() : '#000000';
    if (type === 'range') {
        const least = numberOr(field.min, 0), most = Math.max(least, numberOr(field.max, 100));
        return `${Math.min(most, Math.max(least, numberFormat.test(text) ? +text : least + (most - least) / 2))}`;
    }
    text = text.replace(/[\r\n]+/g, '');
    return type === 'email' || type === 'url' ? text.trim() : text;
}
const numberOr = (text, usual) => numberFormat.test(text) ? +text : usual;

const { HTMLInputElement, HTMLTextAreaElement, HTMLSelectElement, HTMLOptionElement, HTMLButtonElement, HTMLFormElement, HTMLLabelElement, HTMLFieldSetElement,
        HTMLOutputElement, HTMLProgressElement, HTMLMeterElement, HTMLLegendElement, HTMLObjectElement } = html;

show(HTMLInputElement.prototype, {
    get type() {
        const type = (getAttribute(this, 'type') ?? 'text').toLowerCase();
        return typesOfInput.includes(type) ? type : 'text';
    },
    set type(value) { setAttribute(this, 'type', value); },
    get value() {
        const type = this.type;
        if (withDefault.has(type))
            return getAttribute(this, 'value') ?? '';
        if (type === 'checkbox' || type === 'radio')
            return getAttribute(this, 'value') ?? 'on';
        return type === 'file' ? '' : cleanValue(this, type, native.text(this));
    },
    set value(value) {
        const type = this.type, text = value === null ? '' : `${value}`;
        if (withDefault.has(type) || type === 'checkbox' || type === 'radio')
            setAttribute(this, 'value', text);
        else if (type !== 'file')
            native.setText(this, cleanValue(this, type, text));
        else if (text)
            fail('InvalidStateError', 'This input element accepts a filename, which may only be programmatically set to the empty string.');
    },
    get checked() { return native.checked(this); },
    set checked(value) { native.checked(this, !!value); },
    get indeterminate() { return !!store(this).indeterminate; },
    set indeterminate(value) { store(this).indeterminate = !!value; },
    get files() { return this.type === 'file' ? store(this).files ||= create(FileList.prototype) : null; },
    set files(files) {},
    get size() { return parseInt(getAttribute(this, 'size'), 10) || 20; },
    set size(value) { setAttribute(this, 'size', value >>> 0); },
    get valueAsNumber() {
        const { type, value } = this;
        return type === 'number' || type === 'range' ? value === '' ? NaN : +value : type === 'time' && value ? Date.parse(`1970-01-01T${value}Z`)
            : type === 'date' || type === 'datetime-local' ? Date.parse(type === 'date' ? value : `${value}Z`) : NaN;
    },
    set valueAsNumber(value) {
        const type = this.type;
        this.value = Number.isNaN(+value) ? '' : type === 'date' ? new Date(value).toISOString().slice(0, 10) : type === 'time' ? new Date(value).toISOString().slice(11, 16) : `${+value}`;
    },
    get valueAsDate() { return /^(date|month|week|time)$/.test(this.type) && this.value ? new Date(this.valueAsNumber) : null; },
    set valueAsDate(value) { this.valueAsNumber = value ? value.getTime() : NaN; },
    stepUp(count = 1) { step(this, count); },
    stepDown(count = 1) { step(this, -count); },
    showPicker() {},
    get list() { return hasAttribute(this, 'list') ? document.getElementById(getAttribute(this, 'list')) : null; },
    get width() { return this.type === 'image' ? this.offsetWidth : 0; },
    get height() { return this.type === 'image' ? this.offsetHeight : 0; },
    get webkitEntries() { return []; },
});
function step(field, count) {
    const by = numberOr(field.step, 1), least = numberOr(field.min, -Infinity), most = numberOr(field.max, Infinity), base = least === -Infinity ? 0 : least;
    const steps = (numberOr(field.value, 0) - base) / by, next = base + (count > 0 ? Math.floor(steps + 1e-9) : Math.ceil(steps - 1e-9)) * by + count * by;
    field.value = `${+Math.min(most, Math.max(least, next)).toFixed(10)}`;
}
class FileList {
    get length() { return 0; }
    item() { return null; }
    [Symbol.iterator]() { return [][Symbol.iterator](); }
}
share({ FileList });

show(HTMLTextAreaElement.prototype, {
    get type() { return 'textarea'; },
    get value() { return native.text(this).replace(/\r\n?/g, '\n'); },
    set value(value) { native.setText(this, value === null ? '' : `${value}`.replace(/\r\n?/g, '\n')); },
    get defaultValue() { return this.textContent; },
    set defaultValue(value) { this.textContent = value; },
    get textLength() { return this.value.length; },
    get cols() { return parseInt(getAttribute(this, 'cols'), 10) || 20; },
    set cols(value) { setAttribute(this, 'cols', value >>> 0); },
    get rows() { return parseInt(getAttribute(this, 'rows'), 10) || 2; },
    set rows(value) { setAttribute(this, 'rows', value >>> 0); },
});
const canMark = field => field.localName === 'textarea' || withMarks.has(field.type);
const setMark = (field, from, to, way) => {
    if (!canMark(field))
        fail('InvalidStateError', `The input element's type ('${field.type}') does not support selection.`);
    from = Math.min(from >>> 0, to >>> 0);
    native.mark(field, from, to >>> 0, way === 'backward');
    later(() => fire(field, 'selectionchange', { bubbles: true }));
};
for (const kind of [HTMLInputElement, HTMLTextAreaElement])
    show(kind.prototype, {
        get selectionStart() { return canMark(this) ? native.marked(this)[0] : null; },
        set selectionStart(value) { setMark(this, value, Math.max(value, native.marked(this)[1]), this.selectionDirection); },
        get selectionEnd() { return canMark(this) ? native.marked(this)[1] : null; },
        set selectionEnd(value) { setMark(this, native.marked(this)[0], value, this.selectionDirection); },
        get selectionDirection() { return canMark(this) ? native.marked(this)[2] ? 'backward' : 'forward' : null; },
        set selectionDirection(value) { setMark(this, native.marked(this)[0], native.marked(this)[1], value); },
        setSelectionRange(from, to, way) { setMark(this, from, to, way); },
        setRangeText(text, from, to, mode = 'preserve') {
            const [start, end] = native.marked(this), value = this.value;
            from ??= start, to ??= end;
            this.value = value.slice(0, from) + text + value.slice(to);
            const last = from + `${text}`.length;
            native.mark(this, mode === 'select' ? from : mode === 'start' ? from : mode === 'end' ? last : Math.min(start, last), mode === 'start' ? from : mode === 'preserve' ? Math.min(end, last) : last, false);
        },
        select() {
            if (canMark(this) || this.type === 'email' || this.type === 'number')
                native.mark(this, 0, 0xffffffff, false);
            later(() => fire(this, 'select', { bubbles: true }));
        },
    });

const selectOf = list => store(list).select;
const optionText = option => option.textContent.replace(/[ \t\n\r\f]+/g, ' ').trim();
show(HTMLOptionElement.prototype, {
    get value() { return getAttribute(this, 'value') ?? optionText(this); },
    set value(value) { setAttribute(this, 'value', value); },
    get text() { return optionText(this); },
    set text(text) { this.textContent = text; },
    get label() { return getAttribute(this, 'label') || optionText(this); },
    set label(label) { setAttribute(this, 'label', label); },
    get selected() { return native.checked(this); },
    set selected(value) { native.checked(this, !!value); },
    get index() { return listIndex(this.closest('select')?.options, this); },
    get form() { return this.closest('select')?.form ?? null; },
});
const optionsOf = Object.getOwnPropertyDescriptor(HTMLSelectElement.prototype, 'options').get;
show(HTMLSelectElement.prototype, {
    get type() { return this.multiple ? 'select-multiple' : 'select-one'; },
    get options() {
        const list = Reflect.apply(optionsOf, this, []);
        store(list).select = this;
        return list;
    },
    get length() { return this.options.length; },
    set length(value) { this.options.length = value; },
    get selectedIndex() {
        const options = this.options;
        for (let i = 0; i < options.length; i++)
            if (native.checked(options[i]))
                return i;
        return -1;
    },
    set selectedIndex(index) { chooseOnly(this, this.options[index]); },
    get value() {
        const chosen = this.options[this.selectedIndex];
        return chosen ? chosen.value : '';
    },
    set value(value) {
        value = value === null ? '' : `${value}`;
        chooseOnly(this, Array.prototype.find.call(this.options, option => option.value === value));
    },
    item(index) { return this.options.item(index); },
    namedItem(name) { return this.options.namedItem(name); },
    add(option, before = null) {
        const next = typeof before === 'number' ? this.options[before] ?? null : before;
        (next ? parentOf(next) : this).insertBefore(option, next);
    },
    remove(index) {
        if (arguments.length)
            this.options[index]?.remove();
        else
            Reflect.apply(removePart, this, []);
    },
    showPicker() {},
    [Symbol.iterator]() { return this.options[Symbol.iterator](); },
});
const removePart = Element.prototype.remove;
function chooseOnly(select, option) {
    if (select.multiple || !option)
        for (const other of select.options)
            native.checked(other, false);
    if (option)
        native.checked(option, true);
    else
        for (const other of select.options)  // even the one that always takes its place
            native.clear(other);
}

show(HTMLButtonElement.prototype, {
    get type() {
        const type = (getAttribute(this, 'type') ?? '').toLowerCase();
        return type === 'button' || type === 'reset' ? type : 'submit';
    },
    set type(value) { setAttribute(this, 'type', value); },
});
show(HTMLFieldSetElement.prototype, { get type() { return 'fieldset'; } });
show(HTMLOutputElement.prototype, {
    get type() { return 'output'; },
    get value() { return this.textContent; }, set value(value) { this.textContent = value; },
    get defaultValue() { return this.textContent; }, set defaultValue(value) { this.textContent = value; },
    get htmlFor() { return store(this).htmlFor ||= (getAttribute(this, 'for') ?? '').split(/\s+/).filter(Boolean); },
});
const numberOf = (element, name, usual) => numberOr((getAttribute(element, name) ?? '').trim(), usual);
show(HTMLProgressElement.prototype, {
    get max() { const max = numberOf(this, 'max', 1); return max > 0 ? max : 1; }, set max(value) { setAttribute(this, 'max', +value); },
    get value() { return Math.min(this.max, Math.max(0, numberOf(this, 'value', 0))); }, set value(value) { setAttribute(this, 'value', +value); },
    get position() { return hasAttribute(this, 'value') ? this.value / this.max : -1; },
});
const meter = {};
for (const [name, usual] of [['min', () => 0], ['max', () => 1], ['value', () => 0], ['low', m => m.min], ['high', m => m.max], ['optimum', m => (m.min + m.max) / 2]])
    defineProperty(meter, name, { get() { return numberOf(this, name, usual(this)); }, set(value) { setAttribute(this, name, +value); }, enumerable: true, configurable: true });
show(HTMLMeterElement.prototype, meter);

const labelable = 'button, input:not([type="hidden"]), meter, output, progress, select, textarea';
show(HTMLLabelElement.prototype, {
    get control() {
        const id = getAttribute(this, 'for');
        const field = id === null ? this.querySelector(labelable) : id && this.getRootNode().getElementById?.(id);
        return field && (field.matches(labelable) || store(field).custom?.isField) ? field : null;
    },
    get form() { return this.control?.form ?? null; },
});
show(HTMLLegendElement.prototype, { get form() { return this.parentElement?.localName === 'fieldset' ? this.parentElement.form : null; } });
const labelsOf = field => Array.prototype.filter.call(native.root(field).querySelectorAll?.('label') ?? [], label => label.control === field);
for (const kind of [HTMLInputElement, HTMLTextAreaElement, HTMLSelectElement, HTMLButtonElement, HTMLOutputElement, HTMLProgressElement, HTMLMeterElement])
    show(kind.prototype, { get labels() { return labelsOf(this); } });

// Whether what's in a field is allowed.
class ValidityState {}
const problems = {
    valueMissing: [(f, type) => f.required && !f.disabled && !f.readOnly && (type === 'checkbox' ? !f.checked : type === 'radio' ? !radiosOf(f).some(one => one.checked) : !f.value),
        (f, type) => type === 'checkbox' ? 'Please check this box if you want to proceed.' : type === 'radio' ? 'Please select one of these options.'
            : type.startsWith('select') ? 'Please select an item in the list.' : 'Please fill out this field.'],
    typeMismatch: [(f, type) => f.value !== '' && (type === 'email' ? !(f.multiple ? f.value.split(',') : [f.value]).every(one => mailFormat.test(one.trim())) : type === 'url' && !URL.canParse(f.value)),
        (f, type) => type === 'email' ? `Please include an '@' in the email address. '${f.value}' is missing an '@'.` : 'Please enter a URL.'],
    patternMismatch: [f => {
        try {
            return !!f.pattern && f.value !== '' && !new RegExp(`^(?:${f.pattern})$`, 'v').test(f.value);
        } catch {
            return false;
        }
    }, () => 'Please match the requested format.'],
    tooLong: [f => !!store(f).isTyped && f.maxLength >= 0 && f.value.length > f.maxLength, f => `Please shorten this text to ${f.maxLength} characters or less.`],
    tooShort: [f => !!store(f).isTyped && f.minLength > 0 && f.value !== '' && f.value.length < f.minLength, f => `Please lengthen this text to ${f.minLength} characters or more.`],
    rangeUnderflow: [(f, type) => outOf(f, type, 'min') < 0, f => `Value must be greater than or equal to ${f.min}.`],
    rangeOverflow: [(f, type) => outOf(f, type, 'max') > 0, f => `Value must be less than or equal to ${f.max}.`],
    stepMismatch: [(f, type) => {
        if (type !== 'number' || f.value === '' || f.step === 'any')
            return false;
        const steps = (+f.value - numberOr(f.min, 0)) / numberOr(f.step, 1);
        return Math.abs(steps - Math.round(steps)) > 1e-9;
    }, () => 'Please enter a valid value.'],
    badInput: [(f, type) => type === 'number' && native.text(f) !== '' && f.value === '', () => 'Please enter a number.'],
};
const mailFormat = /^[a-zA-Z0-9.!#$%&'*+/=?^_`{|}~-]+@[a-zA-Z0-9](?:[a-zA-Z0-9-]{0,61}[a-zA-Z0-9])?(?:\.[a-zA-Z0-9](?:[a-zA-Z0-9-]{0,61}[a-zA-Z0-9])?)*$/;
const outOf = (field, type, limit) => {
    const edge = field[limit], value = field.value;
    if (!edge || value === '')
        return 0;
    return type === 'number' || type === 'range' ? +value - +edge || 0 : dateFormats[type] ? value < edge ? -1 : value > edge ? 1 : 0 : 0;
};
const radiosOf = field => field.name ? Array.prototype.filter.call(field.getRootNode().querySelectorAll('input[type="radio" i]'), one => one.name === field.name && one.form === field.form) : [field];
const problemOf = field => store(field).problem || (field.willValidate ? keys(problems).find(name => problems[name][0](field, field.type)) : undefined);
for (const name in problems)
    defineProperty(ValidityState.prototype, name, { get() { const { field, flags } = store(this); return flags ? !!flags[name] : problems[name][0](field, field.type); }, enumerable: true, configurable: true });
show(ValidityState.prototype, {  // only elements that a page has made itself have flags, see shadow.js
    get customError() { const { field, flags } = store(this); return !!(flags ? flags.customError : store(field).problem); },
    get valid() { const { field, flags } = store(this); return flags ? !keys(flags).some(name => flags[name]) : !problemOf(field); },
});
share({ ValidityState });
const validation = {
    get willValidate() { return !/^(hidden|reset|button|output|fieldset)$/.test(this.type) && !this.readOnly && !native.isOff(this) && !this.closest('datalist'); },
    get validity() {
        const known = store(this);
        if (!known.validity)
            store(known.validity = create(ValidityState.prototype)).field = this;
        return known.validity;
    },
    get validationMessage() {
        const problem = this.willValidate ? problemOf(this) : undefined;
        return problem === undefined ? '' : problems[problem] ? problems[problem][1](this, this.type) : problem;
    },
    checkValidity() { return !this.willValidate || problemOf(this) === undefined || (fire(this, 'invalid', { cancelable: true }), false); },
    reportValidity() {
        const isRight = this.checkValidity();
        if (!isRight)
            this.focus();
        return isRight;
    },
    setCustomValidity(message) {
        store(this).problem = `${message}` || undefined;
        native.setWrong(this, !!store(this).problem);
    },
};
for (const kind of [HTMLInputElement, HTMLTextAreaElement, HTMLSelectElement, HTMLButtonElement, HTMLOutputElement, HTMLFieldSetElement, HTMLObjectElement])
    show(kind.prototype, validation, { get form() { return native.form(this); } });

// Forms. An address of a form goes by the page if it doesn't say anything.
const actionOf = (element, name) => {
    const link = getAttribute(element, name);
    return link ? native.whole(link, document.baseURI) ?? link : document.URL;
};
const oneOf = (element, name, words) => {
    const value = (getAttribute(element, name) ?? '').toLowerCase();
    return words.includes(value) ? value : words[0];
};
const ofForm = (form, name) => Reflect.get(HTMLFormElement.prototype, name, form);  // even if one of its fields has this name
const wrongIn = form => Array.prototype.filter.call(ofForm(form, 'elements'), field => !((store(field).custom?.isField ? store(field).internals : field)?.checkValidity() ?? true));
const ways = ['get', 'post', 'dialog'], encodings = ['application/x-www-form-urlencoded', 'multipart/form-data', 'text/plain'];
show(HTMLFormElement.prototype, {
    get action() { return actionOf(this, 'action'); }, set action(value) { setAttribute(this, 'action', value); },
    get method() { return oneOf(this, 'method', ways); }, set method(value) { setAttribute(this, 'method', value); },
    get enctype() { return oneOf(this, 'enctype', encodings); }, set enctype(value) { setAttribute(this, 'enctype', value); },
    get encoding() { return ofForm(this, 'enctype'); }, set encoding(value) { setAttribute(this, 'enctype', value); },
    get length() { return ofForm(this, 'elements').length; },
    submit() { native.send(this, null); },
    requestSubmit(button = null) {
        if (button && !(/^(submit|image)$/.test(button.type) && button.form === this))
            throw new TypeError('The specified element is not a submit button.');
        submit(this, button, true);
    },
    reset() {
        if (fire(this, 'reset', { bubbles: true, cancelable: true }))
            for (const field of ofForm(this, 'elements'))
                if (store(field).custom)
                    Promise.resolve().then(() => tellElement(field, 'formResetCallback'));
                else
                    native.reset(field);
    },
    checkValidity() { return !wrongIn(this).length; },
    reportValidity() {
        const wrong = wrongIn(this);
        wrong[0]?.focus();
        return !wrong.length;
    },
    [Symbol.iterator]() { return ofForm(this, 'elements')[Symbol.iterator](); },
});
for (const kind of [HTMLInputElement, HTMLButtonElement])
    show(kind.prototype, { get formAction() { return actionOf(this, 'formaction'); }, set formAction(value) { setAttribute(this, 'formaction', value); } });

// Sends a form, if nobody has anything against it.
function submit(form, button, isTrusted) {
    if (!ofForm(form, 'isConnected'))
        return;
    const isChecked = !ofForm(form, 'noValidate') && !(button && button.formNoValidate);
    if (isChecked && !HTMLFormElement.prototype.reportValidity.call(form))
        return;
    if (!dispatch(form, new window.SubmitEvent('submit', { bubbles: true, cancelable: true, submitter: button }), isTrusted))
        return;
    if ((button && hasAttribute(button, 'formmethod') ? button.formMethod : ofForm(form, 'method')) === 'dialog')
        ofForm(form, 'closest').call(form, 'dialog')?.close(button ? button.value : undefined);
    else
        native.send(form, button);
}

// new Option("Text", "value"), new Image(20, 10) and new Audio("file") are other ways to make a part.
const makers = {
    Option(text = '', value, isDefault = false, isSelected = false) {
        const option = document.createElement('option');
        if (text !== '')
            option.append(`${text}`);
        if (value !== undefined)
            option.value = value;
        option.defaultSelected = isDefault;
        native.checked(option, !!isSelected);
        return option;
    },
    Image(width, height) {
        const image = document.createElement('img');
        if (width !== undefined)
            image.width = width;
        if (height !== undefined)
            image.height = height;
        return image;
    },
    Audio(address) {
        const audio = document.createElement('audio');
        setAttribute(audio, 'preload', 'auto');
        if (address !== undefined)
            setAttribute(audio, 'src', address);
        return audio;
    },
};
for (const [name, proto] of [['Option', HTMLOptionElement.prototype], ['Image', html.HTMLImageElement.prototype], ['Audio', html.HTMLAudioElement.prototype]]) {
    const make = { [name]: function (...args) { return makers[name](...args); } }[name];
    make.prototype = proto;
    defineProperty(window, name, { value: make, writable: true, configurable: true });
}
