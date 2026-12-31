
// Styles: what's in the attribute "style", what a part looks like in the end, and the rules of a page.
const usualWords = /^(inherit|initial|unset|revert|revert-layer)$/;
const pieces = text => text.match(/(?:"[^"]*"|\((?:[^()"]|"[^"]*"|\((?:[^()]|\([^()]*\))*\))*\)|[^\s"(])+/g) ?? [];
const knownParts = new Map();    // margin stands for margin-top and three others. Old names lead to the new one
const partsOf = name => {
    if (!knownParts.has(name))
        knownParts.set(name, name.startsWith('--') ? [name] : native.styleParts(name));
    return knownParts.get(name);
};
// These have one value for each side, so they're kept as four, or as two. All others stay the way they were written.
const sides = {};
for (const name of ['margin', 'padding', 'scroll-margin', 'scroll-padding', 'inset', 'border-width', 'border-style', 'border-color', 'border-radius', 'gap', 'overflow'])
    sides[name] = partsOf(name);
const sideOf = create(null);
for (const name in sides)
    for (const part of sides[name])
        sideOf[part] = name;
const spread = (values, count) => count === 2 ? [values[0], values[1] ?? values[0]] : [values[0], values[1] ?? values[0], values[2] ?? values[0], values[3] ?? values[1] ?? values[0]];
const together = values => {
    const [a, b, c, d] = values;
    return values.length === 2 ? a === b ? a : `${a} ${b}` : b !== d ? values.join(' ') : a !== c ? `${a} ${b} ${c}` : a !== b ? `${a} ${b}` : a;
};

// A list of declarations has { name, value, important }.
function addDeclaration(list, name, value, important) {
    const parts = partsOf(name);
    if (!parts)
        return;
    if (sides[name] && !value.includes('/') && !value.includes('var(')) {
        const values = spread(pieces(value), parts.length);
        parts.forEach((part, i) => putDeclaration(list, part, values[i], important));
        return;
    }
    for (let i = list.length - 1; i >= 0; i--)
        if (list[i].name !== name && parts.includes(list[i].name) && (important || !list[i].important))
            list.splice(i, 1);
    putDeclaration(list, parts.length === 1 ? parts[0] : name, value, important);
}
function putDeclaration(list, name, value, important) {
    const old = list.find(one => one.name === name);
    if (old)
        old.value = value, old.important = important;
    else
        list.push({ name, value, important });
}
function readDeclarations(text) {
    const found = native.declarations(text), list = [];
    for (let i = 0; i < found.length; i += 3) {
        const at = list.findIndex(one => one.name === found[i]);
        if (at >= 0 && list[at].important && !found[i + 2])
            continue;
        if (at >= 0)
            list.splice(at, 1);
        addDeclaration(list, found[i], found[i + 1], found[i + 2]);
    }
    return list;
}
function writeDeclarations(list) {
    const done = new Set(), texts = [];
    for (const { name, value, important } of list) {
        if (done.has(name))
            continue;
        const all = sideOf[name], parts = all ? sides[all].map(part => list.find(one => one.name === part)) : [];
        const fits = all && parts.every(part => part && part.important === important && !usualWords.test(part.value));
        if (fits)
            parts.forEach(part => done.add(part.name));
        texts.push(`${fits ? all : name}: ${fits ? together(parts.map(part => part.value)) : value}${important ? ' !important' : ''};`);
    }
    return texts.join(' ');
}

// What one of these says about a property, or undefined if that's nothing.
const byKind = /^(border(-(top|right|bottom|left|block|inline))?|outline|column-rule|background|list-style|text-decoration|flex-flow)$/;
function partValue(name, value, part) {  // what "border: 1px solid red" says about border-top-color
    if (value.includes('var('))
        return '';
    if (usualWords.test(value))
        return value;
    return byKind.test(name) && pieces(value).find(piece => native.cleanStyle(part, piece) !== undefined) || native.partValue(name, value, part);
}
function findDeclaration(list, name) {
    for (let i = list.length - 1; i >= 0; i--)
        if (list[i].name === name)
            return list[i];
        else if (list[i].name[0] !== '-' && partsOf(list[i].name).length > 1 && partsOf(list[i].name).includes(name))
            return { value: partValue(list[i].name, list[i].value, name), important: list[i].important };
    return undefined;
}
function findValue(list, name) {
    const own = list.find(one => one.name === name), parts = partsOf(name);
    if (own || !parts)
        return own;
    if (parts.length === 1)
        return findDeclaration(list, parts[0]);
    const all = parts.map(part => findDeclaration(list, part));
    if (all.some(one => !one || one.important !== all[0].important))
        return undefined;
    const values = all.map(one => one.value), first = values[0];
    if (values.every(value => value === first) && usualWords.test(first))
        return all[0];
    if (name === 'border')       // the width, the style and the color, if they're the same on all sides
        return [0, 4, 8].every(at => values.slice(at, at + 4).every(value => value === values[at])) ? { value: [values[0], values[4], values[8]].join(' '), important: all[0].important } : undefined;
    if (name === 'font-variant')
        return { value: values.filter(value => value !== 'normal').join(' ') || 'normal', important: all[0].important };
    return { value: sides[name] || /^(margin|padding|scroll-margin|scroll-padding|inset|border)-(block|inline)/.test(name) ? together(values) : values.join(' '), important: all[0].important };
}

// All of these are CSSStyleDeclaration: of a part (owner), of a rule (rule), or what a part looks like in the end (node).
function declarationsOf(style) {
    const data = store(style);
    if (data.owner) {
        const text = getAttribute(data.owner, 'style') ?? '';
        if (data.text !== text) {
            data.text = text;
            data.list = text === '' ? [] : readDeclarations(text);
        }
    }
    return data.list;
}
function changeDeclarations(style) {
    const data = store(style);
    data.text = writeDeclarations(data.list);
    if (data.owner)
        setAttribute(data.owner, 'style', data.text);
    else
        ruleChanged(data.rule);
}
function getStyle(style, name) {
    const { node, pseudo } = store(style);
    return node ? native.look(node, pseudo, name) : findValue(declarationsOf(style), name)?.value ?? '';
}
function setStyle(style, name, value, important = false) {
    const data = store(style);
    if (data.node)
        fail('NoModificationAllowedError', `These styles are computed, and therefore the '${name}' property is read-only.`);
    if (value === '') {
        removeStyle(style, name);
        return;
    }
    const clean = native.cleanStyle(name, value);
    if (clean === undefined)
        return;
    const list = declarationsOf(style), before = list.find(one => one.name === name);
    if (before && before.value === clean && before.important === important)
        return;
    addDeclaration(list, name, clean, important);
    changeDeclarations(style);
}
function removeStyle(style, name) {
    const list = declarationsOf(style), parts = partsOf(name) ?? [], before = findValue(list, name)?.value ?? '';
    const isGone = one => one.name === name || parts.includes(one.name);
    for (let i = list.length - 1; i >= 0; i--) {
        const { name: other, value, important } = list[i], covered = partsOf(other);
        if (!isGone(list[i]) && covered.length > 1 && parts.some(part => covered.includes(part)))  // like "border" when only border-top goes
            list.splice(i, 1, ...covered.map(part => ({ name: part, value: partValue(other, value, part), important })));
    }
    const kept = list.filter(one => !isGone(one));
    if (kept.length === list.length)
        return '';
    list.splice(0, list.length, ...kept);
    changeDeclarations(style);
    return before;
}

let longhands = null, indexCount = 0;
class CSSStyleDeclaration {
    constructor() { illegal(); }
    get cssText() { return store(this).node ? '' : writeDeclarations(declarationsOf(this)); }
    set cssText(text) {
        const data = store(this);
        if (data.node)
            fail('NoModificationAllowedError', 'These styles are computed, and therefore read-only.');
        data.list = readDeclarations(`${text ?? ''}`);
        changeDeclarations(this);
    }
    get length() {
        const { length } = namesIn(this);
        for (; indexCount < length; indexCount++) {  // so that style[0] works. Everyone who wants that asks for the length first
            const index = indexCount;
            defineProperty(CSSStyleDeclaration.prototype, index, { get() { return this.item(index) || undefined; }, configurable: true });
        }
        return length;
    }
    item(index) { return namesIn(this)[index] ?? ''; }
    getPropertyValue(name) { return getStyle(this, cleanName(name)); }
    getPropertyPriority(name) { return !store(this).node && findValue(declarationsOf(this), cleanName(name))?.important ? 'important' : ''; }
    setProperty(name, value, priority = '') {
        priority = `${priority ?? ''}`.toLowerCase();
        if (priority === '' || priority === 'important')
            setStyle(this, cleanName(name), value === null ? '' : `${value}`, priority !== '');
    }
    removeProperty(name) {
        if (store(this).node)
            fail('NoModificationAllowedError', 'These styles are computed, and therefore read-only.');
        return removeStyle(this, cleanName(name));
    }
    get parentRule() { return store(this).rule ?? null; }
    [Symbol.iterator]() { return namesIn(this)[Symbol.iterator](); }
}
const cleanName = name => `${name}`.startsWith('--') ? `${name}` : `${name}`.toLowerCase();
const namesIn = style => store(style).node ? longhands ??= native.properties().filter(name => partsOf(name)?.length === 1 && partsOf(name)[0] === name).sort()
    : declarationsOf(style).flatMap(one => partsOf(one.name));
share({ CSSStyleDeclaration });
{
    const all = {};
    for (const name of native.properties()) {
        const camel = name.replace(/^-/, '').replace(/-./g, letter => letter[1].toUpperCase());
        const property = { get() { return getStyle(this, name); }, set(value) { setStyle(this, name, value === null ? '' : `${value}`); }, enumerable: true, configurable: true };
        all[camel] = all[name] = property;
        if (name[0] === '-')
            all[camel[0].toUpperCase() + camel.slice(1)] = property;
    }
    all.cssFloat = all.float;
    Object.defineProperties(CSSStyleDeclaration.prototype, all);
}
const newStyle = data => {
    const style = create(CSSStyleDeclaration.prototype);
    assign(store(style), data);
    return style;
};
for (const kind of [HTMLElement, SVGElement, MathMLElement])
    show(kind.prototype, {
        get style() { return store(this).style ||= newStyle({ owner: this, text: null, list: [] }); },
        set style(text) { this.style.cssText = text; },
    });
show(window, {
    getComputedStyle(element, pseudo) {
        if (nodeKind(element) !== 1)
            throw new TypeError("Failed to execute 'getComputedStyle' on 'Window': parameter 1 is not of type 'Element'.");
        const of = pseudo ? `${pseudo}` : '', known = store(element).looks ||= create(null);
        return known[of] ||= newStyle({ node: element, pseudo: of });
    },
});

// A list whose items are worked out when someone looks at it.
const listOf = (proto, items) => new Proxy(create(proto), {
    get(target, key, self) {
        if (key === 'length')
            return items().length;
        return typeof key === 'string' && isIndex(key) ? items()[key] : Reflect.get(target, key, self);
    },
    has: (target, key) => typeof key === 'string' && isIndex(key) ? +key < items().length : Reflect.has(target, key),
    ownKeys: target => [...keys(items()), ...Reflect.ownKeys(target)],
    getOwnPropertyDescriptor: (target, key) => typeof key === 'string' && isIndex(key) && +key < items().length
        ? { value: items()[key], writable: false, enumerable: true, configurable: true } : Reflect.getOwnPropertyDescriptor(target, key),
});
const isIndex = key => key >= '0' && key < ':' && `${+key}` === key;

// The rules of a style sheet. Each has { text, body } from its source, and an object once someone looks at it. A rule like @import has no body.
class CSSRule {
    constructor() { illegal(); }
    get type() { return store(this).kind[1]; }
    get cssText() { return textOfRule(this); }
    set cssText(text) {}
    get parentRule() { return store(this).around instanceof CSSRule ? store(this).around : null; }
    get parentStyleSheet() { return sheetAround(this); }
}
class CSSStyleRule extends CSSRule {
    get selectorText() { return store(this).text; }
    set selectorText(text) {
        const found = native.rules(`${text}{}`, false);  // nothing if it makes no sense
        if (found.length === 2 && found[0][0] !== '@')
            store(this).text = found[0], ruleChanged(this);
    }
    get styleMap() { return undefined; }
}
class CSSGroupingRule extends CSSRule {
    get cssRules() { return rulesOf(this); }
    insertRule(text, index = 0) { return putRule(this, text, index); }
    deleteRule(index) { dropRule(this, index); }
}
const afterName = rule => store(rule).text.replace(/^@[\w-]+\s*/, '');
class CSSConditionRule extends CSSGroupingRule { get conditionText() { return afterName(this); } }
class CSSMediaRule extends CSSConditionRule { get media() { return mediaOf(this, () => this.conditionText); } }
class CSSSupportsRule extends CSSConditionRule {}
class CSSContainerRule extends CSSConditionRule {
    get containerName() { return /^(?!not\b)[^\s(]*(?=\s|$)/i.exec(this.conditionText)?.[0] ?? ''; }
    get containerQuery() { return this.conditionText.slice(this.containerName.length).trim(); }
}
class CSSLayerBlockRule extends CSSGroupingRule { get name() { return afterName(this); } }
class CSSLayerStatementRule extends CSSRule { get nameList() { return afterName(this).split(/\s*,\s*/); } }
class CSSImportRule extends CSSRule {
    get href() { return /^@import\s+(?:url\()?\s*["']?([^"')\s]*)/i.exec(store(this).text)?.[1] ?? ''; }
    get styleSheet() { return null; }
}
class CSSFontFaceRule extends CSSRule {}
class CSSPageRule extends CSSRule {}
class CSSKeyframesRule extends CSSGroupingRule {
    get name() { return afterName(this); }
    appendRule(text) { putRule(this, text, itemsOf(this).length); }
    findRule(key) { return Array.prototype.find.call(this.cssRules, rule => rule.keyText === cleanKey(`${key}`)) ?? null; }
}
class CSSKeyframeRule extends CSSRule {
    get keyText() { return store(this).text; }
    set keyText(text) {
        const clean = cleanKey(`${text}`);
        if (!clean.split(', ').every(part => /^[\d.]+%$/.test(part) && parseFloat(part) <= 100))
            fail('SyntaxError', `The key '${text}' is invalid and cannot be parsed.`);
        store(this).text = clean, ruleChanged(this);
    }
}
class CSSNamespaceRule extends CSSRule {}
class CSSPropertyRule extends CSSRule { get name() { return afterName(this); } }
class CSSCounterStyleRule extends CSSRule {}
for (const kind of [CSSStyleRule, CSSFontFaceRule, CSSPageRule, CSSKeyframeRule])
    show(kind.prototype, {
        get style() { return store(this).style ||= newStyle({ rule: this, list: readDeclarations(store(this).body ?? '') }); },
        set style(text) { this.style.cssText = text; },
    });
const ruleKinds = { media: [CSSMediaRule, 4], supports: [CSSSupportsRule, 12], container: [CSSContainerRule, 0], layer: [CSSLayerBlockRule, 0], import: [CSSImportRule, 3],
    'font-face': [CSSFontFaceRule, 5], page: [CSSPageRule, 6], keyframes: [CSSKeyframesRule, 7], '-webkit-keyframes': [CSSKeyframesRule, 7], namespace: [CSSNamespaceRule, 10],
    property: [CSSPropertyRule, 0], 'counter-style': [CSSCounterStyleRule, 11], 'starting-style': [CSSGroupingRule, 0], scope: [CSSGroupingRule, 0], 'position-try': [CSSRule, 0],
    'view-transition': [CSSRule, 0], 'font-feature-values': [CSSRule, 14], 'font-palette-values': [CSSRule, 0] };
[['STYLE_RULE', 1], ['CHARSET_RULE', 2], ['IMPORT_RULE', 3], ['MEDIA_RULE', 4], ['FONT_FACE_RULE', 5], ['PAGE_RULE', 6], ['KEYFRAMES_RULE', 7], ['KEYFRAME_RULE', 8],
 ['NAMESPACE_RULE', 10], ['COUNTER_STYLE_RULE', 11], ['SUPPORTS_RULE', 12]].forEach(([name, value]) => {
    for (const place of [CSSRule, CSSRule.prototype])
        defineProperty(place, name, { value, enumerable: true });
});

const atName = text => /^@([\w-]+)/.exec(text)?.[1].toLowerCase();
function objectOfRule(entry, around) {
    if (entry.object)
        return entry.object;
    const at = atName(entry.text);
    const kind = isFrames(around) ? [CSSKeyframeRule, 8] : !at ? [CSSStyleRule, 1] : at === 'layer' && entry.body === undefined ? [CSSLayerStatementRule, 0] : ruleKinds[at] ?? [CSSRule, 0];
    entry.object = create(kind[0].prototype);
    assign(entry, { kind, around });
    ruleData(entry.object, entry);
    return entry.object;
}
const ruleData = (object, entry) => { assign(store(object), entry); store(object).entry = entry; };
// Browsers write a question about the screen their own way: "all and (min-width:5px),(aspect-ratio:1/2" is "(min-width: 5px), (aspect-ratio: 1 / 2)".
const cleanMedia = text => (text.trim() + ')'.repeat(Math.max(text.split('(').length - text.split(')').length, 0))).replace(/\s+/g, ' ')
    .replace(/ ?, ?/g, ', ').replace(/ ?: ?/g, ': ').replace(/(\d) ?\/ ?(\d)/g, '$1 / $2').replace(/ ?([<>]=?|(?<![<>])=) ?/g, ' $1 ').replace(/\( /g, '(').replace(/ \)/g, ')').replace(/(^|, |^@media )all and /gi, '$1');
const cleanKey = text => text.split(',').map(part => ({ from: '0%', to: '100%' })[part = part.trim().toLowerCase()]
    ?? part.replace(/^\+?([\d.]+(?:e[+-]?\d+)?)%$/, (all, number) => `${+number}%`)).join(', ');
const cleanRule = text => (/^@(media|container)\b/i.test(text) ? cleanMedia(text) : /^@layer\b/i.test(text) ? text.replace(/ ?, ?/g, ', ') : text).replace(/^(@\w+)\(/, '$1 (');
const readRules = (text, isInFrames) => {
    const found = native.rules(text, isInFrames), list = [];
    for (let i = 0; i < found.length; i += 2)
        if (found[i][0] !== '@' || ruleKinds[atName(found[i])])
            list.push({ text: isInFrames ? cleanKey(found[i]) : cleanRule(found[i]), body: found[i + 1] });
    return list;
};
const isFrames = owner => store(owner).kind?.[1] === 7;
const itemsOf = owner => store(owner).items ||= readRules(store(owner).body ?? '', isFrames(owner));
class CSSRuleList {
    constructor() { illegal(); }
    item(index) { return this[index] ?? null; }
}
defineProperty(CSSRuleList.prototype, Symbol.iterator, { value: listValues, writable: true, configurable: true });
const rulesOf = owner => store(owner).list ||= listOf(CSSRuleList.prototype, () => {
    const data = store(owner), items = itemsOf(owner);
    if (data.rulesFor !== items || data.rules.length !== items.length)
        data.rules = items.map(entry => objectOfRule(entry, owner)), data.rulesFor = items;
    return data.rules;
});
function textOfRule(rule) {       // for scripts, so without what makes no sense
    const data = store(rule);
    if (rule instanceof CSSGroupingRule)
        return `${data.text} {\n${itemsOf(rule).map(entry => `  ${textOfRule(objectOfRule(entry, rule))}\n`).join('')}}`;
    if (!data.style && data.body === undefined)
        return `${data.text};`;
    const body = data.style ? writeDeclarations(store(data.style).list) : data.kind[1] === 1 || data.kind[1] === 8 ? writeDeclarations(readDeclarations(data.body)) : data.body.trim();
    return body ? `${data.text} { ${body} }` : `${data.text} { }`;
}
const sourceOf = entry => {       // for the browser
    const data = entry.object ? store(entry.object) : {};
    if (!data.isChanged)
        return entry.body === undefined ? `${entry.text};` : `${entry.text} {${entry.body}}`;
    return entry.object instanceof CSSGroupingRule ? `${data.text} {${itemsOf(entry.object).map(sourceOf).join('\n')}}` : textOfRule(entry.object);
};
const sheetAround = rule => {
    let owner = rule;
    while (owner instanceof CSSRule)
        owner = store(owner).around;
    return owner ?? null;
};
function ruleChanged(rule) {
    let owner = rule;
    for (; owner instanceof CSSRule; owner = store(owner).around)
        store(owner).isChanged = true;
    if (owner)
        sheetChanged(owner);
}
function putRule(owner, text, index) {
    const list = itemsOf(owner), found = readRules(`${text}`, isFrames(owner));
    if (found.length !== 1 || (found[0].body === undefined && found[0].text[0] !== '@'))
        fail('SyntaxError', `Failed to parse the rule '${text}'.`);
    if (index > list.length || index < 0)
        fail('IndexSizeError', `The index provided (${index}) is larger than the maximum index (${list.length}).`);
    if (index === list.length)
        list.push(found[0]);
    else
        list.splice(index, 0, found[0]);
    store(owner).rules = [];
    ruleChanged(owner);
    return index;
}
function dropRule(owner, index) {
    const list = itemsOf(owner);
    if (index >= list.length || index < 0)
        fail('IndexSizeError', `The index provided (${index}) is larger than the maximum index (${list.length - 1}).`);
    const [gone] = list.splice(index, 1);
    store(owner).rules = [];
    if (gone.object)
        store(gone.object).around = null;
    ruleChanged(owner);
}

class MediaList {
    constructor() { illegal(); }
    get mediaText() { return store(this).read(); }
    set mediaText(text) { store(this).write?.(text); }
    item(index) { return this[index] ?? null; }
    appendMedium(medium) { this.mediaText = this.mediaText ? `${this.mediaText}, ${medium}` : medium; }
    deleteMedium(medium) { this.mediaText = this.mediaText.split(/\s*,\s*/).filter(one => one !== medium).join(', '); }
    toString() { return this.mediaText; }
}
defineProperty(MediaList.prototype, Symbol.iterator, { value: listValues, writable: true, configurable: true });
const mediaOf = (object, read, write) => {
    const data = store(object);
    if (!data.media) {
        const list = listOf(MediaList.prototype, () => cleanMedia(read()).split(', ').filter(Boolean));
        assign(store(list), { read: () => cleanMedia(read()), write });
        data.media = list;
    }
    return data.media;
};

class StyleSheet {
    get type() { return 'text/css'; }
    get href() { return store(this).href ?? null; }
    get ownerNode() { return store(this).node ?? null; }
    get parentStyleSheet() { return null; }
    get title() { return store(this).node ? getAttribute(store(this).node, 'title') : null; }
    get disabled() { return !!store(this).isOff; }
    set disabled(value) {
        if (!!value !== this.disabled) {
            store(this).isOff = !!value;
            sheetChanged(this);
        }
    }
    get media() {
        const data = store(this);
        return mediaOf(this, () => data.node ? getAttribute(data.node, 'media') ?? '' : data.mediaText ?? '', text => { if (data.node) setAttribute(data.node, 'media', text); else data.mediaText = `${text}`; });
    }
}
class CSSStyleSheet extends StyleSheet {
    constructor(options = {}) {
        super();
        assign(store(this), { body: '', isMade: true, isOff: !!options.disabled, mediaText: `${options.media ?? ''}` });
    }
    get cssRules() {
        if (store(this).isForeign)
            fail('SecurityError', "Failed to read the 'cssRules' property from 'CSSStyleSheet': Cannot access rules");
        return rulesOf(this);
    }
    get rules() { return this.cssRules; }
    get ownerRule() { return null; }
    insertRule(text, index = 0) { return putRule(this, text, index); }
    deleteRule(index) { dropRule(this, index); }
    addRule(selector, style, index = itemsOf(this).length) { putRule(this, `${selector} {${style}}`, index); return -1; }
    removeRule(index = 0) { dropRule(this, index); }
    replaceSync(text) {
        if (!store(this).isMade)
            fail('NotAllowedError', "Can't call replaceSync on non-constructed CSSStyleSheets.");
        assign(store(this), { body: `${text}`, items: null });
        sheetChanged(this);
    }
    replace(text) {
        try {
            this.replaceSync(text);
            return Promise.resolve(this);
        } catch (error) {
            return Promise.reject(error);
        }
    }
}
const sourceOfSheet = sheet => {
    const { items, body, isOff, isMade, mediaText } = store(sheet), text = isOff ? '' : items ? items.map(sourceOf).join('\n') : body;
    return isMade && mediaText ? `@media ${mediaText} {${text}}` : text;
};
const sheetChanged = sheet => {
    const { node, isUsed } = store(sheet);
    if (node || isUsed)
        native.sheetChanged(node ?? null);
};

// The style sheet of a <style> or a <link>. When the text in there is another one, that's another sheet.
function sheetOf(node) {
    const found = node.isConnected ? native.sheet(node) : undefined, known = store(node);
    if (!found)
        return null;
    const [body, href, isForeign] = found;
    if (!known.sheet || store(known.sheet).source !== body) {
        known.sheet = create(CSSStyleSheet.prototype);
        assign(store(known.sheet), { node, body, source: body, href, isForeign });
    }
    return known.sheet;
}
class StyleSheetList {
    constructor() { illegal(); }
    item(index) { return this[index] ?? null; }
}
defineProperty(StyleSheetList.prototype, Symbol.iterator, { value: listValues, writable: true, configurable: true });
for (const kind of [html.HTMLStyleElement, html.HTMLLinkElement])
    show(kind.prototype, { get sheet() { return sheetOf(this); } });
show(html.HTMLStyleElement.prototype, { get disabled() { return !!this.sheet?.disabled; }, set disabled(value) { if (this.sheet) this.sheet.disabled = value; } });
const checkAdopted = sheets => {
    for (const sheet of sheets)
        if (!(sheet instanceof CSSStyleSheet) || !store(sheet).isMade)
            fail('NotAllowedError', "Can't adopt non-constructed stylesheets.");
};
const withSheets = {             // a document, and an inside of a part
    get styleSheets() {
        return store(this).styleSheets ||= listOf(StyleSheetList.prototype, () => Array.prototype.map.call(this.querySelectorAll('style, link[rel~="stylesheet" i]'), sheetOf).filter(Boolean));
    },
    get adoptedStyleSheets() {
        const data = store(this), changed = () => native.sheetChanged(this);
        return data.adopted ||= new Proxy([], {  // pages push new ones into it
            set(list, key, value) {
                if (isIndex(key)) {
                    checkAdopted([value]);
                    store(value).isUsed = true;
                }
                list[key] = value;
                changed();
                return true;
            },
            deleteProperty(list, key) {
                changed();
                return delete list[key];
            },
        });
    },
    set adoptedStyleSheets(sheets) {
        const all = [...sheets];
        checkAdopted(all);
        this.adoptedStyleSheets.splice(0, Infinity, ...all);
    },
};
show(Document.prototype, withSheets);
share({ CSSRule, CSSStyleRule, CSSGroupingRule, CSSConditionRule, CSSMediaRule, CSSSupportsRule, CSSContainerRule, CSSLayerBlockRule, CSSLayerStatementRule, CSSImportRule,
    CSSFontFaceRule, CSSPageRule, CSSKeyframesRule, CSSKeyframeRule, CSSNamespaceRule, CSSPropertyRule, CSSCounterStyleRule, CSSRuleList, MediaList, StyleSheet, CSSStyleSheet, StyleSheetList });

const escapeName = text => {     // so that any text can be a name in a selector
    let done = '';
    for (let i = 0; i < text.length; i++) {
        const c = text[i], code = text.charCodeAt(i);
        if (code === 0)
            done += '\ufffd';
        else if (code < 32 || code === 127 || (c >= '0' && c <= '9' && (i === 0 || (i === 1 && text[0] === '-'))))
            done += `\\${code.toString(16)} `;
        else
            done += code >= 128 || /[\w-]/.test(c) && !(c === '-' && text.length === 1) ? c : `\\${c}`;
    }
    return done;
};
const CSS = {
    supports(name, value) {
        return arguments.length > 1 ? `${name}`.startsWith('--') || native.cleanStyle(`${name}`.toLowerCase(), `${value}`) !== undefined : native.supports(`${name}`);
    },
    escape(text) { return escapeName(`${text}`); },
    registerProperty() {},
    px: value => `${value}px`, percent: value => `${value}%`, em: value => `${value}em`, rem: value => `${value}rem`,
};
defineProperty(CSS, Symbol.toStringTag, { value: 'CSS', configurable: true });
defineProperty(window, 'CSS', { value: CSS, writable: true, configurable: true });

// Whether the screen is wide enough and so on.
class MediaQueryList extends EventTarget {
    constructor() { super(); illegal(); }
    get media() { return store(this).media; }
    get matches() { return native.fitsScreen(store(this).media); }
    addListener(callback) { this.addEventListener('change', callback); }
    removeListener(callback) { this.removeEventListener('change', callback); }
    addEventListener(...args) {
        super.addEventListener(...args);
        queries.add(this);
    }
    get onchange() { return handlerOf(this, 'change'); }
    set onchange(callback) {
        setHandler(this, 'change', callback);
        queries.add(this);
    }
}
share({ MediaQueryList });
const queries = new Set();       // those that someone waits for
show(window, {
    matchMedia(text) {
        const query = create(MediaQueryList.prototype);
        store(query).media = cleanMedia(`${text}`.toLowerCase());
        store(query).before = query.matches;
        return query;
    },
});
function lookAtQueries() {
    for (const query of queries) {
        const data = store(query), { matches, media } = query;
        if (data.before !== matches) {
            data.before = matches;
            fire(query, 'change', { media, matches }, window.MediaQueryListEvent);
        }
    }
}
