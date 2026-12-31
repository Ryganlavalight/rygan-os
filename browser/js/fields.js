
// Fields and forms.
const typesOfInput = ('hidden text search tel url email password date month week time datetime-local number range color checkbox radio file submit image reset button').split(' ');
const withDefault = new Set(['hidden', 'submit', 'image', 'reset', 'button']);
const withMarks = new Set(['text', 'search', 'tel', 'url', 'password']);    // someone can select a part of it
const numberFormat = /^-?(\d+(\.\d+)?|\.\d+)([eE][-+]?\d+)?$/;

// Dates and times as numbers: how many months since 1970, or thousandths of a second. NaN if the text isn't one.
const DAY = 864e5, dayNumber = (year, month, day) => new Date(0).setUTCFullYear(year, month - 1, day), mondayBefore = time => time - (new Date(time).getUTCDay() + 6) % 7 * DAY;
const firstWeek = year => mondayBefore(dayNumber(year, 1, 4));  // it's the one with January 4
const dateNumbers = {
    month(text) {
        const [, year, month] = /^(\d{4,6})-(\d\d)$/.exec(text) ?? [];
        return year > 0 && month > 0 && month < 13 ? (year - 1970) * 12 + +month - 1 : NaN;
    },
    date(text) {
        const [, year, month, day] = /^(\d{4,6})-(\d\d)-(\d\d)$/.exec(text) ?? [], time = year > 0 ? dayNumber(year, month, day) : NaN, date = new Date(time);
        return date.getUTCMonth() === month - 1 && date.getUTCDate() === +day ? time : NaN;
    },
    week(text) {
        const [, year, week] = /^(\d{4,6})-W(\d\d)$/.exec(text) ?? [], time = firstWeek(+year) + (week - 1) * 7 * DAY;
        return year > 0 && week > 0 && time < firstWeek(+year + 1) ? time : NaN;
    },
    time(text) {
        const [, hour, minute, second = 0, rest = ''] = /^(\d\d):(\d\d)(?::(\d\d)(?:\.(\d{1,3}))?)?$/.exec(text) ?? [];
        return hour < 24 && minute < 60 && second < 60 ? ((hour * 60 + +minute) * 60 + +second) * 1000 + +rest.padEnd(3, '0') : NaN;
    },
    'datetime-local': text => dateNumbers.date(text.split(/[T ]/)[0]) + dateNumbers.time(text.split(/[T ]/)[1] ?? ''),
};
const digits = (number, count = 2) => `${number}`.padStart(count, '0');
const dateTexts = {              // and back
    month: number => `${digits(1970 + Math.floor(number / 12), 4)}-${digits((number % 12 + 12) % 12 + 1)}`,
    date(number) {
        const date = new Date(number);
        return `${digits(date.getUTCFullYear(), 4)}-${digits(date.getUTCMonth() + 1)}-${digits(date.getUTCDate())}`;
    },
    week(number) {
        const monday = mondayBefore(Math.floor(number / DAY) * DAY), year = new Date(monday + 3 * DAY).getUTCFullYear();
        return `${digits(year, 4)}-W${digits((monday - firstWeek(year)) / DAY / 7 + 1)}`;
    },
    time(number) {
        const time = (number % DAY + DAY) % DAY, seconds = Math.floor(time / 1000), rest = time % 1000;
        return `${digits(Math.floor(seconds / 3600))}:${digits(Math.floor(seconds / 60) % 60)}${seconds % 60 || rest ? `:${digits(seconds % 60)}` : ''}${rest ? `.${digits(rest, 3)}` : ''}`;
    },
    'datetime-local': number => `${dateTexts.date(number)}T${dateTexts.time(number).replace(/(\.\d*?)0+$/, '$1')}`,
};
const numberIn = (type, text) => dateNumbers[type] ? dateNumbers[type](text) : numberFormat.test(text) && Number.isFinite(+text) ? +text : NaN;
const textOfNumber = (type, number) => dateTexts[type] ? dateTexts[type](number) : `${+number.toFixed(10)}`;

// Which numbers a field takes: how far one step goes, where they start, and the first and the last one. A step is 0 if all of them are fine.
const steps = { number: [1, 1], range: [1, 1], month: [1, 1], date: [DAY, 1], week: [7 * DAY, 1], time: [1000, 60], 'datetime-local': [1000, 60] };
function stepsOf(field, type) {
    const [unit, usual] = steps[type], { step } = field, by = step.toLowerCase() === 'any' ? 0 : unit * (numberOr(step, 0) > 0 ? +step : usual);
    const given = numberIn(type, field.min), own = numberIn(type, getAttribute(field, 'value') ?? ''), end = numberIn(type, field.max);
    const base = !Number.isNaN(given) ? given : !Number.isNaN(own) ? own : type === 'week' ? -3 * DAY : 0, least = Number.isNaN(given) ? type === 'range' ? 0 : -Infinity : given;
    const most = Number.isNaN(end) ? type === 'range' ? Math.max(least, 100) : Infinity : type === 'range' ? Math.max(least, end) : end;
    return { by, base, least: by ? base + Math.ceil((least - base) / by - 1e-7) * by : least, most: by ? base + Math.floor((most - base) / by + 1e-7) * by : most };
}
const isStep = ({ by, base }, number) => !by || Math.abs((number - base) / by - Math.round((number - base) / by)) < 1e-7;

function cleanValue(field, type, text) {
    if (type === 'number')
        return Number.isNaN(numberIn(type, text)) ? '' : text;
    if (dateNumbers[type])
        return Number.isNaN(numberIn(type, text)) ? '' : type === 'datetime-local' ? textOfNumber(type, numberIn(type, text)) : text;
    if (type === 'color')
        return /^#[0-9a-f]{6}$/i.test(text) ? text.toLowerCase() : '#000000';
    if (type === 'range') {
        const known = stepsOf(field, type), { by, base, least, most } = known, given = numberIn(type, text), number = Number.isNaN(given) ? least + (most - least) / 2 : given;
        const next = isStep(known, number) ? number : base + Math.round((number - base) / by) * by;
        return textOfNumber(type, Math.max(least, Math.min(most, next)));
    }
    text = text.replace(/[\r\n]+/g, '');
    return type === 'email' && field.multiple ? text.split(',').map(one => one.trim()).join(',') : type === 'email' || type === 'url' ? text.trim() : text;
}
const numberOr = (text, usual) => numberFormat.test(text) ? +text : usual;

const { HTMLInputElement, HTMLTextAreaElement, HTMLSelectElement, HTMLOptionElement, HTMLButtonElement, HTMLFormElement, HTMLLabelElement, HTMLFieldSetElement,
        HTMLOutputElement, HTMLProgressElement, HTMLMeterElement, HTMLLegendElement, HTMLObjectElement } = html;

show(HTMLInputElement.prototype, {
    get type() { return knownWord(getAttribute(this, 'type'), typesOfInput, 'text'); },
    set type(value) { setAttribute(this, 'type', value); },
    get value() {
        const type = this.type;
        if (withDefault.has(type))
            return getAttribute(this, 'value') ?? '';
        if (type === 'checkbox' || type === 'radio')
            return getAttribute(this, 'value') ?? 'on';
        return type === 'file' ? filesOf(this).length ? `C:\\fakepath\\${filesOf(this)[0].name}` : '' : cleanValue(this, type, native.text(this));
    },
    set value(value) {
        const type = this.type, text = value === null ? '' : `${value}`;
        if (withDefault.has(type) || type === 'checkbox' || type === 'radio')
            setAttribute(this, 'value', text);
        else if (type !== 'file')
            native.setText(this, cleanValue(this, type, text));
        else if (text)
            fail('InvalidStateError', "Failed to set the 'value' property on 'HTMLInputElement': This input element accepts a filename, which may only be programmatically set to the empty string.");
        else
            native.setUploads(this);
    },
    get checked() { return native.checked(this); },
    set checked(value) { native.checked(this, !!value); },
    get indeterminate() { return native.mixed(this); },
    set indeterminate(value) { native.mixed(this, !!value); },
    get files() { return this.type === 'file' ? filesOf(this) : null; },
    set files(files) {
        if (!(files instanceof FileList) || this.type !== 'file')
            return;
        native.setUploads(this, ...[...files].flatMap(file => [file.name, store(file).bytes]));
        assign(store(this), { files, uploads: native.uploadNumber(this) });
    },
    get valueAsNumber() {
        const { type } = this;
        return steps[type] ? numberIn(type, this.value) : NaN;
    },
    set valueAsNumber(value) {
        const { type } = this;
        if (!Number.isFinite(value = +value) && !Number.isNaN(value))
            throw new TypeError("Failed to set the 'valueAsNumber' property on 'HTMLInputElement': The value provided is infinite.");
        if (!steps[type])
            fail('InvalidStateError', "This input element does not support Number values.");
        this.value = Number.isNaN(value) ? '' : dateTexts[type] ? dateTexts[type](value) : `${value}`;
    },
    get valueAsDate() {
        const { type, value } = this;
        return !withDates.test(type) || !value ? null : new Date(type === 'month' ? Date.UTC(1970, numberIn(type, value)) : numberIn(type, value));
    },
    set valueAsDate(value) {
        if (!withDates.test(this.type))
            fail('InvalidStateError', 'This input element does not support Date values.');
        if (value !== null && value !== undefined && !(value instanceof Date))
            throw new TypeError("Failed to set the 'valueAsDate' property on 'HTMLInputElement': The provided value is not a Date.");
        this.valueAsNumber = !value ? NaN : this.type === 'month' ? (value.getUTCFullYear() - 1970) * 12 + value.getUTCMonth() : value.getTime();
    },
    stepUp(count = 1) { step(this, count); },
    stepDown(count = 1) { step(this, -count); },
    showPicker() { if (this.type === 'file') chooseFile(this); },
    get list() {
        const id = getAttribute(this, 'list'), found = id ? native.root(this).querySelector?.(`#${escapeName(id)}`) : null;
        return found instanceof html.HTMLDataListElement ? found : null;
    },
    get width() { return this.type === 'image' ? this.offsetWidth : 0; },
    get height() { return this.type === 'image' ? this.offsetHeight : 0; },
    get webkitEntries() { return []; },
});
const withDates = /^(date|month|week|time)$/;
function step(field, count) {
    const { type } = field, known = steps[type] ? stepsOf(field, type) : { by: 0 }, { by, base, least, most } = known, before = numberIn(type, field.value) || 0;
    if (!by)
        fail('InvalidStateError', 'This form element does not have an allowed value step.');
    let next = before;
    if (!isStep(known, before) && count) {  // the way to the next one counts, too
        next = base + (count > 0 ? Math.ceil((before - base) / by) : Math.floor((before - base) / by)) * by;
        count -= Math.sign(count);
    }
    const goesUp = count > 0 || next > before;
    next = Math.min(most, Math.max(least, next + count * by));
    if (least <= most && (goesUp ? next > before : next < before))
        field.value = textOfNumber(type, next);
}
class FileList {
    get length() { return store(this).files.length; }
    item(place) { return store(this).files[place >>> 0] ?? null; }
    [Symbol.iterator]() { return store(this).files[Symbol.iterator](); }
}
share({ FileList });
function fileList(files) {
    const list = assign(create(FileList.prototype), files);
    store(list).files = files;
    return list;
}
let choosing;                    // the field that someone chooses a file for. It isn't always on the page, so this keeps it
function chooseFile(field) {
    choosing = field;
    native.chooseFile(field);
}
function filesOf(field) {        // it's the same list until someone chooses other files
    const data = store(field), uploads = native.uploadNumber(field);
    if (!data.files || data.uploads !== uploads)
        assign(data, { uploads, files: fileList(native.uploads(field).map(([name, type, bytes]) => fileOf(new Uint8Array(bytes), name, type))) });
    return data.files;
}

show(HTMLTextAreaElement.prototype, {
    get type() { return 'textarea'; },
    get value() { return native.text(this).replace(/\r\n?/g, '\n'); },
    set value(value) { native.setText(this, value === null ? '' : `${value}`.replace(/\r\n?/g, '\n')); },
    get defaultValue() { return Array.prototype.filter.call(this.childNodes, isText).map(part => part.data).join(''); },
    set defaultValue(value) { this.textContent = value; },
    get textLength() { return this.value.length; },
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
            if (!canMark(this))
                fail('InvalidStateError', `The input element's type ('${this.type}') does not support selection.`);
            const [start, end] = native.marked(this), { value } = this, { length } = value;
            from = Math.min(from === undefined ? start : from >>> 0, length), to = to === undefined ? end : to >>> 0;
            if (arguments.length > 1 && arguments[1] >>> 0 > to)
                fail('IndexSizeError', 'The provided start value is larger than the provided end value.');
            to = Math.min(to, length);
            this.value = value.slice(0, from) + text + value.slice(to);
            const last = from + `${text}`.length, moved = last - to;
            const kept = (at, inside) => at <= from ? at : at > to ? at + moved : inside;  // what was marked behind the new text goes along
            setMark(this, ...mode === 'select' ? [from, last] : mode === 'start' ? [from, from] : mode === 'end' ? [last, last] : [kept(start, start > to ? start : from), kept(end, last)]);
        },
        select() {
            if (canMark(this) || this.type === 'email' || this.type === 'number')
                native.mark(this, 0, 0xffffffff, false);
            later(() => fire(this, 'select', { bubbles: true }));
        },
    });

const selectOf = list => store(list).select;
const textIn = part => part.nodeType === 3 ? part.data : /^(script|style)$/.test(part.localName) || part.nodeType === 8 ? '' : Array.prototype.map.call(part.childNodes, textIn).join('');
const optionText = option => textIn(option).replace(/[ \t\n\r\f]+/g, ' ').replace(/^ | $/g, '');
show(HTMLOptionElement.prototype, {
    get value() { return getAttribute(this, 'value') ?? optionText(this); },
    set value(value) { setAttribute(this, 'value', value); },
    get text() { return optionText(this); },
    set text(text) { this.textContent = text; },
    get label() { return getAttribute(this, 'label') ?? optionText(this); },
    set label(label) { setAttribute(this, 'label', label); },
    get selected() { return native.checked(this); },
    set selected(value) { native.checked(this, !!value); },
    get index() { return this.closest('select') ? listIndex(this.closest('select').options, this) : 0; },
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
    get type() {                 // if it does something else already, it doesn't send its form by itself
        return knownWord(getAttribute(this, 'type'), ['button', 'reset', 'submit'], hasAttribute(this, 'commandfor') || hasAttribute(this, 'command') ? 'button' : 'submit');
    },
    set type(value) { setAttribute(this, 'type', value); },
});
show(HTMLFieldSetElement.prototype, { get type() { return 'fieldset'; } });
show(HTMLOutputElement.prototype, {
    get type() { return 'output'; },
    get value() { return this.textContent; },
    set value(value) {
        store(this).usual ??= this.textContent;
        this.textContent = value;
    },
    get defaultValue() { return store(this).usual ?? this.textContent; },
    set defaultValue(value) {
        if (store(this).usual === undefined)
            this.textContent = value;
        else
            store(this).usual = `${value}`;
    },
});
const numberOf = (element, name, usual) => numberOr((getAttribute(element, name) ?? '').trim(), usual);
show(HTMLProgressElement.prototype, {
    get max() { const max = numberOf(this, 'max', 1); return max > 0 ? max : 1; }, set max(value) { if (value > 0) setAttribute(this, 'max', +value); },
    get value() { return Math.min(this.max, Math.max(0, numberOf(this, 'value', 0))); }, set value(value) { setAttribute(this, 'value', +value); },
    get position() { return hasAttribute(this, 'value') ? this.value / this.max : -1; },
});
const meter = {}, between = (value, least, most) => Math.max(least, Math.min(most, value));
for (const [name, valueOf] of [['min', m => numberOf(m, 'min', 0)], ['max', m => Math.max(m.min, numberOf(m, 'max', 1))], ['value', m => between(numberOf(m, 'value', 0), m.min, m.max)],
    ['low', m => between(numberOf(m, 'low', m.min), m.min, m.max)], ['high', m => between(numberOf(m, 'high', m.max), m.low, m.max)],
    ['optimum', m => between(numberOf(m, 'optimum', (m.min + m.max) / 2), m.min, m.max)]])
    defineProperty(meter, name, { get() { return valueOf(this); }, set(value) { setAttribute(this, name, +value); }, enumerable: true, configurable: true });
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
    show(kind.prototype, { get labels() { return this.type === 'hidden' ? null : native.nodes(labelsOf(this)); } });

// Whether what's in a field is allowed.
class ValidityState {}
const problems = {
    valueMissing: [(f, type) => type === 'radio' ? radiosOf(f).some(one => one.required) && !radiosOf(f).some(one => one.checked)
            : f.required && (type === 'checkbox' ? !f.checked : !f.disabled && !f.readOnly && (type.startsWith('select') ? hasNoChoice(f) : !f.value)),
        (f, type) => type === 'checkbox' ? 'Please check this box if you want to proceed.' : type === 'radio' ? 'Please select one of these options.'
            : type.startsWith('select') ? 'Please select an item in the list.' : 'Please fill out this field.'],
    typeMismatch: [(f, type) => f.value !== '' && (type === 'email' ? !(f.multiple ? f.value.split(',') : [f.value]).every(one => mailFormat.test(one.trim())) : type === 'url' && !URL.canParse(f.value)),
        (f, type) => type === 'email' ? `Please include an '@' in the email address. '${f.value}' is missing an '@'.` : 'Please enter a URL.'],
    patternMismatch: [(f, type) => {
        if (!f.pattern || f.value === '' || !(withMarks.has(type) || type === 'email'))
            return false;
        try {
            new RegExp(f.pattern, 'v');  // "a)(b" would only be right with more around it
            const pattern = new RegExp(`^(?:${f.pattern})$`, 'v');
            return !(type === 'email' && f.multiple ? f.value.split(',') : [f.value]).every(one => pattern.test(one));
        } catch {
            return false;
        }
    }, () => 'Please match the requested format.'],
    tooLong: [f => !!store(f).isTyped && f.maxLength >= 0 && f.value.length > f.maxLength, f => `Please shorten this text to ${f.maxLength} characters or less.`],
    tooShort: [f => !!store(f).isTyped && f.minLength > 0 && f.value !== '' && f.value.length < f.minLength, f => `Please lengthen this text to ${f.minLength} characters or more.`],
    rangeUnderflow: [(f, type) => outOf(f, type, 'min') < 0, f => `Value must be greater than or equal to ${f.min}.`],
    rangeOverflow: [(f, type) => outOf(f, type, 'max') > 0, f => `Value must be less than or equal to ${f.max}.`],
    stepMismatch: [(f, type) => !!steps[type] && f.value !== '' && !isStep(stepsOf(f, type), numberIn(type, f.value)), () => 'Please enter a valid value.'],
    badInput: [(f, type) => type === 'number' && native.text(f) !== '' && f.value === '', () => 'Please enter a number.'],
};
const mailFormat = /^[a-zA-Z0-9.!#$%&'*+/=?^_`{|}~-]+@[a-zA-Z0-9](?:[a-zA-Z0-9-]{0,61}[a-zA-Z0-9])?(?:\.[a-zA-Z0-9](?:[a-zA-Z0-9-]{0,61}[a-zA-Z0-9])?)*$/;
const outOf = (field, type, limit) => {
    return steps[type] ? numberIn(type, field.value) - numberIn(type, field[limit]) || 0 : 0;
};
const hasNoChoice = select => {  // the first option can be a hint like "Please choose"
    const first = select.options[0], hint = first && !select.multiple && !(select.size > 1) && first.value === '' && parentOf(first) === select ? first : null;
    return !Array.prototype.some.call(select.options, option => option.selected && option !== hint);
};
const radiosOf = field => !field.name ? [] : !field.parentNode ? [field] : Array.prototype.filter.call(field.getRootNode().querySelectorAll('input[type="radio" i]'), one => one.name === field.name && one.form === field.form);
const problemOf = field => store(field).problem || (field.willValidate ? keys(problems).find(name => problems[name][0](field, field.type ?? '')) : undefined);
for (const name in problems)
    defineProperty(ValidityState.prototype, name, { get() { const { field, flags } = store(this); return flags ? !!flags[name] : !!problems[name][0](field, field.type ?? ''); }, enumerable: true, configurable: true });
show(ValidityState.prototype, {  // only elements that a page has made itself have flags, see shadow.js
    get customError() { const { field, flags } = store(this); return !!(flags ? flags.customError : store(field).problem); },
    get valid() { const { field, flags } = store(this); return flags ? !keys(flags).some(name => flags[name]) : !problemOf(field); },
});
share({ ValidityState });
const validation = {
    get willValidate() { return !/^(hidden|reset|button|output|fieldset)$/.test(this.type) && this.localName !== 'object' && !this.readOnly && !native.isOff(this) && !this.closest('datalist'); },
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
        store(this).problem = `${message}`.replace(/\r\n?/g, '\n') || undefined;
        native.setWrong(this, !!store(this).problem);
    },
};
for (const kind of [HTMLInputElement, HTMLTextAreaElement, HTMLSelectElement, HTMLButtonElement, HTMLOutputElement, HTMLFieldSetElement, HTMLObjectElement])
    show(kind.prototype, validation, { get form() { return native.form(this); } });

// Forms. An address of a form goes by the page if it doesn't say anything.
const actionOf = (element, name) => getAttribute(element, name) ? linkOf(element, name) : document.URL;
const oneOf = (element, name, words) => knownWord(getAttribute(element, name), words, words[0]);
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
        if (button && !/^(submit|image)$/.test(button.type))
            throw new TypeError('The specified element is not a submit button.');
        if (button && button.form !== this)
            fail('NotFoundError', 'The specified element is not owned by this form element.');
        submit(this, button, true);
    },
    reset() {
        if (fire(this, 'reset', { bubbles: true, cancelable: true }))
            for (const field of ofForm(this, 'elements'))
                if (native.setUsed(field, false), store(field).custom)
                    Promise.resolve().then(() => tellElement(field, 'formResetCallback'));
                else if (field instanceof HTMLOutputElement)
                    field.textContent = field.defaultValue, delete store(field).usual;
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
    if (!form || !ofForm(form, 'isConnected') || store(form).isAsking)  // it can be sent by someone who listens to just that
        return;
    store(form).isAsking = true;
    const isWanted = asksToSend(form, button, isTrusted);
    store(form).isAsking = false;
    if (!isWanted)
        return;
    if ((button && hasAttribute(button, 'formmethod') ? button.formMethod : ofForm(form, 'method')) === 'dialog')
        ofForm(form, 'closest').call(form, 'dialog')?.close(button ? button.value : undefined);
    else
        native.send(form, button);
}
function asksToSend(form, button, isTrusted) {
    const isChecked = !ofForm(form, 'noValidate') && !(button && button.formNoValidate);
    for (const field of isChecked ? ofForm(form, 'elements') : [])
        native.setUsed(field, true);
    return (!isChecked || HTMLFormElement.prototype.reportValidity.call(form))
        && dispatch(form, new window.SubmitEvent('submit', { bubbles: true, cancelable: true, submitter: button }), isTrusted);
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
        native.checked(option, !!isSelected, true);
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
