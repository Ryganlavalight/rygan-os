
// The parts of a page. Going from one to the next and changing them is written in C, see objects.c.
class Node extends EventTarget {
    constructor() { super(); illegal(); }
    get baseURI() { return document.baseURI; }
    getRootNode({ composed = false } = {}) { return native.root(this, composed) ?? this; }
    isSameNode(other) { return this === other; }
    isEqualNode(other) {
        if (!other || this.nodeType !== other.nodeType || this.nodeName !== other.nodeName || this.nodeValue !== other.nodeValue)
            return false;
        if (this.nodeType === 10 && (this.publicId !== other.publicId || this.systemId !== other.systemId))
            return false;
        if (this.nodeType === 1) {
            const names = this.getAttributeNames();
            if (this.namespaceURI !== other.namespaceURI || names.length !== other.getAttributeNames().length)
                return false;
            for (const name of names)
                if (getAttribute(this, name) !== getAttribute(other, name))
                    return false;
        }
        const mine = this.childNodes, theirs = other.childNodes;
        if (mine.length !== theirs.length)
            return false;
        for (let i = 0; i < mine.length; i++)
            if (!mine[i].isEqualNode(theirs[i]))
                return false;
        return true;
    }
    normalize() {
        for (let node = this.firstChild, next; node; node = next) {
            next = node.nextSibling;
            if (node.nodeType !== 3) {
                node.normalize();
                continue;
            }
            if (!node.data) {
                node.remove();
                continue;
            }
            for (; next && next.nodeType === 3; next = node.nextSibling) {
                node.data += next.data;
                next.remove();
            }
        }
    }
    lookupPrefix(space) {
        for (let node = spaceStart(this); node && space; node = node.parentElement) {
            if (node.namespaceURI === `${space}` && node.prefix)
                return node.prefix;
            const name = node.getAttributeNames().find(one => one.startsWith('xmlns:') && getAttribute(node, one) === `${space}`);
            if (name)
                return name.slice(6);
        }
        return null;
    }
    lookupNamespaceURI(prefix) {
        prefix = prefix ? `${prefix}` : null;
        if (spaceStart(this) && (prefix === 'xml' || prefix === 'xmlns'))
            return attributeSpaces[prefix];
        for (let node = spaceStart(this); node; node = node.parentElement) {
            if (node.namespaceURI !== null && node.prefix === prefix)
                return node.namespaceURI;
            const known = getAttribute(node, prefix ? `xmlns:${prefix}` : 'xmlns');
            if (known !== null)
                return known || null;
        }
        return null;
    }
    isDefaultNamespace(space) { return (space || null) === this.lookupNamespaceURI(null); }
}
const attributeSpaces = { xlink: 'http://www.w3.org/1999/xlink', xml: 'http://www.w3.org/XML/1998/namespace', xmlns: 'http://www.w3.org/2000/xmlns/' };
const spaceStart = node => node.nodeType === 1 ? node : node.nodeType === 9 ? node.documentElement : node.nodeType === 2 ? node.ownerElement : node.parentElement;
const nodeConstants = { ELEMENT_NODE: 1, ATTRIBUTE_NODE: 2, TEXT_NODE: 3, CDATA_SECTION_NODE: 4, ENTITY_REFERENCE_NODE: 5, ENTITY_NODE: 6, PROCESSING_INSTRUCTION_NODE: 7,
    COMMENT_NODE: 8, DOCUMENT_NODE: 9, DOCUMENT_TYPE_NODE: 10, DOCUMENT_FRAGMENT_NODE: 11, NOTATION_NODE: 12, DOCUMENT_POSITION_DISCONNECTED: 1,
    DOCUMENT_POSITION_PRECEDING: 2, DOCUMENT_POSITION_FOLLOWING: 4, DOCUMENT_POSITION_CONTAINS: 8, DOCUMENT_POSITION_CONTAINED_BY: 16,
    DOCUMENT_POSITION_IMPLEMENTATION_SPECIFIC: 32 };
for (const place of [Node, Node.prototype])
    for (const name in nodeConstants)
        defineProperty(place, name, { value: nodeConstants[name], enumerable: true });
share({ Node });

// Functions that this file needs itself, even if a page puts others in their place.
const nodeKind = native.kind;    // 0 if it isn't a part of a page
const uncurry = f => (self, ...rest) => Reflect.apply(f, self, rest);
const getterOf = (made, name) => uncurry(Object.getOwnPropertyDescriptor(made.prototype, name).get);
const parentOf = getterOf(Node, 'parentNode');

const placeIn = (text, offset) => offset >>> 0 > text.length ? fail('IndexSizeError', `The offset ${offset >>> 0} is greater than the node's length (${text.length}).`) : offset >>> 0;
class CharacterData extends Node {
    get length() { return this.data.length; }
    substringData(offset, count) {
        need(arguments.length, 2, 'substringData');
        return this.data.substr(placeIn(this, offset), count >>> 0);
    }
    appendData(text) {
        need(arguments.length, 1, 'appendData');
        this.data += text;
    }
    insertData(offset, text) {
        need(arguments.length, 2, 'insertData');
        this.replaceData(offset, 0, text);
    }
    deleteData(offset, count) {
        need(arguments.length, 2, 'deleteData');
        this.replaceData(offset, count, '');
    }
    replaceData(offset, count, text) {
        need(arguments.length, 3, 'replaceData');
        const { data } = this, at = placeIn(this, offset);
        this.data = data.slice(0, at) + text + data.slice(at + (count >>> 0));
    }
}
class Text extends CharacterData {
    constructor(text = '') { return document.createTextNode(text); }
    get wholeText() {
        let node = this, text = '';
        while (node.previousSibling && node.previousSibling.nodeType === 3)
            node = node.previousSibling;
        for (; node && node.nodeType === 3; node = node.nextSibling)
            text += node.data;
        return text;
    }
    splitText(offset) {
        offset = placeIn(this, offset);
        const rest = this.ownerDocument.createTextNode(this.data.slice(offset));
        if (parentOf(this))
            this.after(rest);
        this.data = this.data.slice(0, offset);
        return rest;
    }
}
class Comment extends CharacterData {
    constructor(text = '') { return document.createComment(text); }
}
class DocumentType extends Node {
    get name() { return this.nodeName; }
    get systemId() { return store(this).systemId ?? ''; }
}
class DocumentFragment extends Node {
    constructor() { return document.createDocumentFragment(); }
}

// Attributes as objects. Almost nobody needs them, so they're only made when someone does.
class Attr extends Node {
    get name() { return store(this).name; }
    get localName() { return this.namespaceURI === null ? this.name : this.name.replace(/^.*:/, ''); }
    get nodeName() { return this.name; }
    get nodeType() { return 2; }
    get prefix() { return this.namespaceURI !== null && this.name.includes(':') ? this.name.replace(/:.*/, '') : null; }
    get namespaceURI() {
        const { space, owner, name } = store(this);
        return space !== undefined ? space : owner && owner.namespaceURI !== 'http://www.w3.org/1999/xhtml' ? attributeSpaces[name.replace(/:.*/, '')] ?? null : null;
    }
    get ownerElement() {
        const { owner, name } = store(this);
        return owner && hasAttribute(owner, name) ? owner : null;
    }
    get ownerDocument() { return this.ownerElement?.ownerDocument ?? document; }
    get specified() { return true; }
    get value() { return this.ownerElement ? store(this).value = getAttribute(this.ownerElement, this.name) : store(this).value ?? ''; }
    set value(value) {
        store(this).value = `${value}`;
        if (this.ownerElement)
            setAttribute(this.ownerElement, this.name, value);
    }
    get nodeValue() { return this.value; }
    set nodeValue(value) { this.value = value; }
    get textContent() { return this.value; }
    set textContent(value) { this.value = value; }
}
function attributeOf(owner, name, value) {
    const known = owner ? store(owner).attributes ||= create(null) : null;
    if (known && known[name])
        return known[name];
    const made = create(Attr.prototype);
    assign(store(made), { owner, name, value });
    if (known)
        known[name] = made;
    return made;
}
class NamedNodeMap {
    constructor() { illegal(); }
    get length() { return native.attributeAt(store(this).owner, -1); }
    item(index) { return this[index >>> 0] ?? null; }
    getNamedItem(name) { return store(this).owner.getAttributeNode(name); }
    getNamedItemNS(space, name) { return store(this).owner.getAttributeNodeNS(space, name); }
    setNamedItem(attribute) { return store(this).owner.setAttributeNode(attribute); }
    setNamedItemNS(attribute) { return this.setNamedItem(attribute); }
    removeNamedItem(name) {
        const attribute = this.getNamedItem(name);
        if (!attribute)
            fail('NotFoundError', `No item with name '${name}' was found.`);
        return store(this).owner.removeAttributeNode(attribute);
    }
    removeNamedItemNS(space, name) {
        return store(this).owner.removeAttributeNode(this.getNamedItemNS(space, name) ?? fail('NotFoundError', `No item with name '${space}::${name}' was found.`));
    }
}
defineProperty(NamedNodeMap.prototype, Symbol.iterator, { value: Array.prototype.values, writable: true, configurable: true });
// It always knows the attributes that are there now. An index comes first, then what every list has, then the names of attributes.
const isPlace = key => typeof key === 'string' && /^\d+$/.test(key);
const attributeAt = (all, key) => {
    const { owner } = store(all), name = isPlace(key) ? native.attributeAt(owner, +key) : null;
    return name ? attributeOf(owner, name) : typeof key === 'string' && !(key in all) ? owner.getAttributeNode(key) ?? undefined : undefined;
};
const attributeWays = {
    get: (all, key) => isPlace(key) || !(key in all) ? attributeAt(all, key) : all[key],
    has: (all, key) => key in all || !!attributeAt(all, key),
    set: (all, key, value) => attributeAt(all, key) ? false : Reflect.set(all, key, value),
    deleteProperty: (all, key) => attributeAt(all, key) ? false : Reflect.deleteProperty(all, key),
    ownKeys: all => {
        const names = store(all).owner.getAttributeNames();
        return [...new Set([...names.map((name, i) => `${i}`), ...names.filter(name => !(name in all)), ...Reflect.ownKeys(all)])];
    },
    getOwnPropertyDescriptor: (all, key) => {
        const value = attributeAt(all, key);
        return value ? { value, enumerable: isPlace(key), configurable: true } : Reflect.getOwnPropertyDescriptor(all, key);
    },
};

class Element extends Node {
    get prefix() { return this.namespaceURI !== 'http://www.w3.org/1999/xhtml' && this.nodeName.includes(':') ? this.nodeName.split(':')[0] : null; }
    get attributes() {
        const known = store(this);
        if (!known.attributeMap) {
            const all = create(NamedNodeMap.prototype);
            known.attributeMap = new Proxy(all, attributeWays);
            store(all).owner = store(known.attributeMap).owner = this;
        }
        return known.attributeMap;
    }
    hasAttributes() { return this.getAttributeNames().length > 0; }
    getAttributeNode(name) {
        const small = `${name}`.toLowerCase();
        return hasAttribute(this, name) ? attributeOf(this, this.getAttributeNames().find(one => one.toLowerCase() === small)) : null;
    }
    getAttributeNodeNS(space, name) { return [...this.attributes].find(one => one.localName === `${name}` && one.namespaceURI === (space || null)) ?? null; }
    setAttributeNode(attribute) {
        const before = this.getAttributeNode(attribute.name), value = attribute.value;
        if (attribute.ownerElement && attribute.ownerElement !== this)
            fail('InUseAttributeError', 'The node provided is an attribute node that is already an attribute of another Element; attribute nodes must be explicitly cloned.');
        store(attribute).owner = this;
        (store(this).attributes ||= create(null))[attribute.name] = attribute;
        setAttribute(this, attribute.name, value);
        return before;
    }
    setAttributeNodeNS(attribute) { return this.setAttributeNode(attribute); }
    removeAttributeNode(attribute) {
        const value = attribute.value;
        if (attribute.ownerElement !== this)
            fail('NotFoundError', 'The node provided is owned by another element.');
        this.removeAttribute(attribute.name);
        assign(store(attribute), { owner: null, value });
        delete store(this).attributes[attribute.name];
        return attribute;
    }
    get childElementCount() { return this.children.length; }
    insertAdjacentElement(place, element) { return insertAt(this, place, element); }
    insertAdjacentText(place, text) { insertAt(this, place, document.createTextNode(text)); }
    webkitMatchesSelector(selector) { return this.matches(selector); }
    get className() { return getAttribute(this, 'class') ?? ''; }
    set className(value) { setAttribute(this, 'class', value); }
}
function insertAt(element, place, node) {
    switch (`${place}`.toLowerCase()) {
    case 'beforebegin':
        return parentOf(element) ? parentOf(element).insertBefore(node, element) : null;
    case 'afterbegin':
        return element.insertBefore(node, element.firstChild);
    case 'beforeend':
        return element.appendChild(node);
    case 'afterend':
        return parentOf(element) ? parentOf(element).insertBefore(node, element.nextSibling) : null;
    }
    return fail('SyntaxError', `The value provided ('${place}') is not one of 'beforebegin', 'afterbegin', 'beforeend', or 'afterend'.`);
}
share({ CharacterData, Text, Comment, DocumentType, DocumentFragment, Attr, NamedNodeMap, Element });
native.reflect(Element.prototype, 'string', 'id slot');
const getAttribute = uncurry(Element.prototype.getAttribute), setAttribute = uncurry(Element.prototype.setAttribute);
const hasAttribute = uncurry(Element.prototype.hasAttribute), removeAttribute = uncurry(Element.prototype.removeAttribute);
giveHandlers(Element.prototype, ['fullscreenchange', 'fullscreenerror']);

// Lists. What's in them is up to live.c.
const { values: listValues, entries: listEntries, keys: listKeys, forEach: listForEach } = Array.prototype;
class NodeList {
    constructor() { illegal(); }
    forEach(callback, self) { Reflect.apply(listForEach, this, [callback, self]); }
}
class HTMLCollection {
    constructor() { illegal(); }
}
class RadioNodeList extends NodeList {}
class HTMLFormControlsCollection extends HTMLCollection {}
class HTMLOptionsCollection extends HTMLCollection {
    get selectedIndex() { return selectOf(this).selectedIndex; }
    set selectedIndex(index) { selectOf(this).selectedIndex = index; }
    add(option, before) { selectOf(this).add(option, before); }
    remove(index) { this[index]?.remove(); }
}
class DOMTokenList {
    constructor() { illegal(); }
    forEach(callback, self) { Reflect.apply(listForEach, this, [callback, self]); }
    supports() { return true; }
    toString() { return this.value; }
}
class DOMStringMap {}
for (const kind of [NodeList, DOMTokenList])
    for (const [name, value] of [['values', listValues], ['entries', listEntries], ['keys', listKeys], [Symbol.iterator, listValues]])
        defineProperty(kind.prototype, name, { value, writable: true, configurable: true });
defineProperty(HTMLCollection.prototype, Symbol.iterator, { value: listValues, writable: true, configurable: true });
share({ NodeList, HTMLCollection, RadioNodeList, HTMLFormControlsCollection, HTMLOptionsCollection, DOMTokenList, DOMStringMap });
{
    const nodes = NodeList.prototype, parts = HTMLCollection.prototype, options = HTMLOptionsCollection.prototype;  // in the order of script.h
    native.lists(nodes, parts, parts, parts, nodes, HTMLFormControlsCollection.prototype, options, parts, parts, parts, parts, parts, nodes,
                 DOMTokenList.prototype, DOMStringMap.prototype, RadioNodeList.prototype, parts, parts);
}

// All kinds of HTML tags with the properties that only say what an attribute does. "link" makes an address whole.
const madeBy = new Map();        // the class of an element like <my-menu>, and what's known about it, see watch.js
class HTMLElement extends Element {
    constructor() {              // an element that's being made already, or a new one
        const definition = madeBy.get(new.target) ?? illegal(), { making } = definition, last = making.length - 1;
        const element = last >= 0 ? making[last] : native.custom(definition.tag, definition.isField);
        if (!element)
            throw new TypeError('This instance is already constructed');
        if (last >= 0) {
            making[last] = null;
        } else {
            store(element).custom = definition;
            if (definition.tag !== definition.name)
                setAttribute(element, 'is', definition.name);
        }
        return Object.setPrototypeOf(element, new.target.prototype);
    }
    get innerText() { return isShown(this) ? native.seen(this) : this.textContent; }
    static lines(text) {         // as texts with a <br> for each new line
        const lines = `${text ?? (text === null ? '' : text)}`.split(/\r\n|\r|\n/), all = [];
        lines.forEach((line, i) => {
            if (i)
                all.push(document.createElement('br'));
            if (line)
                all.push(line);
        });
        return all;
    }
    set innerText(text) { this.replaceChildren(...linesFrom(text)); }
    get outerText() { return this.innerText; }
    set outerText(text) {
        const parent = parentOf(this) ?? fail('NoModificationAllowedError', "Failed to set the 'outerText' property on 'HTMLElement': The element has no parent."), { previousSibling: before, nextSibling: after } = this;
        const all = linesFrom(text), next = all.length ? all : [''];
        this.replaceWith(...next);
        for (const [one, other] of [[after?.previousSibling, after], [before, before?.nextSibling]])  // texts that are side by side now become one
            if (one?.nodeType === 3 && other?.nodeType === 3) {
                one.data += other.data;
                other.remove();
            }
    }
    get contentEditable() { return getAttribute(this, 'contenteditable') ?? 'inherit'; }
    set contentEditable(value) { setAttribute(this, 'contenteditable', value); }
    get isContentEditable() { return !!this.closest('[contenteditable]:not([contenteditable="false"])'); }
    get draggable() { return getAttribute(this, 'draggable') === 'true' || (getAttribute(this, 'draggable') !== 'false' && (this.localName === 'img' || (this.localName === 'a' && hasAttribute(this, 'href')))); }
    set draggable(value) { setAttribute(this, 'draggable', !!value); }
    get spellcheck() { return getAttribute(this, 'spellcheck') !== 'false'; }
    set spellcheck(value) { setAttribute(this, 'spellcheck', !!value); }
    get translate() { return getAttribute(this, 'translate') !== 'no'; }
    set translate(value) { setAttribute(this, 'translate', value ? 'yes' : 'no'); }
    get tabIndex() {
        const index = getAttribute(this, 'tabindex');
        return index !== null && /^\s*[-+]?\d/.test(index) && Math.abs(parseInt(index, 10)) < 2 ** 31 ? parseInt(index, 10) || 0 : /^(button|input|select|textarea|iframe|summary)$/.test(this.localName) || (/^(a|area)$/.test(this.localName) && hasAttribute(this, 'href')) ? 0 : -1;
    }
    set tabIndex(index) { setAttribute(this, 'tabindex', index | 0); }
    get hidden() { return hasAttribute(this, 'hidden'); }
    set hidden(value) {
        if (value)
            setAttribute(this, 'hidden', value === 'until-found' ? value : '');
        else
            removeAttribute(this, 'hidden');
    }
    get offsetParent() { return native.around(this); }
    click() {
        if (this.disabled || store(this).isClicked)
            return;
        store(this).isClicked = true;
        dispatch(this, new PointerEvent('click', { bubbles: true, cancelable: true, composed: true, view: window, detail: 0 }), false);
        store(this).isClicked = false;
    }
}
class HTMLUnknownElement extends HTMLElement {}
const { lines: linesFrom } = HTMLElement;
delete HTMLElement.lines;
share({ HTMLElement, HTMLUnknownElement });
native.reflect(HTMLElement.prototype, 'string', 'title lang accessKey=accesskey nonce autocapitalize');
native.reflect(HTMLElement.prototype, 'switch', 'autofocus inert');
giveHandlers(HTMLElement.prototype, handlerNames);
native.looks('html', '', HTMLUnknownElement.prototype);
for (const tag of ('- abbr acronym address article aside b basefont bdi bdo big center cite code dd dfn dt em figcaption figure footer header hgroup i kbd main mark nav nobr '
                   + 'noembed noframes noscript plaintext rb rp rt rtc ruby s samp search section small strike strong sub summary sup tt u var wbr').split(' '))
    native.looks('html', tag, HTMLElement.prototype);

const htmlKinds = {
    HTMLHtmlElement: ['html', { string: 'version' }],
    HTMLHeadElement: ['head'],
    HTMLTitleElement: ['title', {}, { get text() { return this.textContent; }, set text(text) { this.textContent = text; } }],
    HTMLBaseElement: ['base', { string: 'target', link: 'href' }],
    HTMLLinkElement: ['link', { string: 'rel media type hreflang integrity charset rev target imageSrcset=imagesrcset imageSizes=imagesizes', switch: 'disabled', link: 'href' }],
    HTMLMetaElement: ['meta', { string: 'name httpEquiv=http-equiv content scheme media' }],
    HTMLStyleElement: ['style', { string: 'media type' }],
    HTMLBodyElement: ['body', { color: 'text link vLink=vlink aLink=alink bgColor=bgcolor', string: 'background' }],
    HTMLHeadingElement: ['h1 h2 h3 h4 h5 h6', { string: 'align' }],
    HTMLParagraphElement: ['p', { string: 'align' }],
    HTMLHRElement: ['hr', { string: 'align color size width', switch: 'noShade=noshade' }],
    HTMLPreElement: ['pre listing xmp', { number: 'width' }],
    HTMLQuoteElement: ['blockquote q', { link: 'cite' }],
    HTMLOListElement: ['ol', { string: 'type', switch: 'reversed compact' }],
    HTMLUListElement: ['ul', { string: 'type', switch: 'compact' }],
    HTMLLIElement: ['li', { string: 'type', number: 'value' }],
    HTMLDListElement: ['dl', { switch: 'compact' }],
    HTMLMenuElement: ['menu', { switch: 'compact' }],
    HTMLDirectoryElement: ['dir', { switch: 'compact' }],
    HTMLDivElement: ['div', { string: 'align' }],
    HTMLAnchorElement: ['a', { string: 'target download ping rel hreflang type charset coords name rev shape', link: 'href' },
        { get text() { return this.textContent; }, set text(text) { this.textContent = text; } }],
    HTMLAreaElement: ['area', { string: 'alt coords shape target download ping rel', switch: 'noHref=nohref', link: 'href' }],
    HTMLDataElement: ['data', { string: 'value' }],
    HTMLTimeElement: ['time', { string: 'dateTime=datetime' }],
    HTMLSpanElement: ['span'],
    HTMLBRElement: ['br', { string: 'clear' }],
    HTMLModElement: ['ins del', { string: 'dateTime=datetime', link: 'cite' }],
    HTMLPictureElement: ['picture'],
    HTMLSourceElement: ['source', { string: 'type srcset sizes media', number: 'width height', link: 'src' }],
    HTMLImageElement: ['img', { string: 'alt srcset sizes useMap=usemap name align', color: 'border', switch: 'isMap=ismap', link: 'src longDesc=longdesc lowsrc' }],
    HTMLIFrameElement: ['iframe', { string: 'srcdoc name allow width height align scrolling frameBorder=frameborder', color: 'marginHeight=marginheight marginWidth=marginwidth', switch: 'allowFullscreen=allowfullscreen', link: 'src longDesc=longdesc' },
        { get contentWindow() { return null; }, get contentDocument() { return null; } }],
    HTMLEmbedElement: ['embed', { string: 'type width height align name', link: 'src' }],
    HTMLObjectElement: ['object', { string: 'type name useMap=usemap width height align archive code standby codeType=codetype', color: 'border', switch: 'declare', link: 'data codeBase=codebase' }],
    HTMLParamElement: ['param', { string: 'name value type valueType=valuetype' }],
    HTMLMapElement: ['map', { string: 'name' }, { get areas() { return this.getElementsByTagName('area'); } }],
    HTMLTrackElement: ['track', { string: 'srclang label', switch: 'default', link: 'src' }],
    HTMLTableCaptionElement: ['caption', { string: 'align' }],
    HTMLTableColElement: ['col colgroup', { string: 'align width vAlign=valign ch=char chOff=charoff' }],
    HTMLTableSectionElement: ['tbody thead tfoot', { string: 'align vAlign=valign ch=char chOff=charoff' }, {
        insertRow(index = -1) { return insertInto(this, this.rows, index, 'tr'); },
        deleteRow(index) { this.rows[index < 0 ? this.rows.length - 1 : index]?.remove(); } }],
    HTMLTableRowElement: ['tr', { string: 'align vAlign=valign ch=char chOff=charoff', color: 'bgColor=bgcolor' }, {
        get rowIndex() { return listIndex(this.closest('table')?.rows, this); },
        get sectionRowIndex() { return listIndex(parentOf(this)?.rows, this); },
        insertCell(index = -1) { return insertInto(this, this.cells, index, 'td'); },
        deleteCell(index) { this.cells[index < 0 ? this.cells.length - 1 : index]?.remove(); } }],
    HTMLTableCellElement: ['td th', { string: 'headers abbr align axis height width vAlign=valign ch=char chOff=charoff', color: 'bgColor=bgcolor', switch: 'noWrap=nowrap' }, {
        get cellIndex() { return listIndex(parentOf(this)?.cells, this); } }],
    HTMLTableElement: ['table', { string: 'align border frame rules summary width', color: 'bgColor=bgcolor cellPadding=cellpadding cellSpacing=cellspacing' }, {
        get caption() { return childOf(this, 'caption'); }, set caption(part) { setChild(this, 'caption', part, this.firstChild); },
        get tHead() { return childOf(this, 'thead'); }, set tHead(part) { setChild(this, 'thead', part, this.tBodies[0] || null); },
        get tFoot() { return childOf(this, 'tfoot'); }, set tFoot(part) { setChild(this, 'tfoot', part, null); },
        createCaption() { return this.caption || this.insertBefore(document.createElement('caption'), this.firstChild); },
        createTHead() { return this.tHead || this.insertBefore(document.createElement('thead'), this.tBodies[0] || null); },
        createTFoot() { return this.tFoot || this.appendChild(document.createElement('tfoot')); },
        createTBody() { return this.appendChild(document.createElement('tbody')); },
        deleteCaption() { this.caption?.remove(); }, deleteTHead() { this.tHead?.remove(); }, deleteTFoot() { this.tFoot?.remove(); },
        insertRow(index = -1) {
            const rows = this.rows, before = rows[index];
            if (before)
                return parentOf(before).insertBefore(document.createElement('tr'), before);
            return (rows.length ? parentOf(rows[rows.length - 1]) : this.tBodies[0] || this.createTBody()).appendChild(document.createElement('tr'));
        },
        deleteRow(index) { this.rows[index < 0 ? this.rows.length - 1 : index]?.remove(); } }],
    HTMLFormElement: ['form', { string: 'acceptCharset=accept-charset name rel target', switch: 'noValidate=novalidate' }],
    HTMLLabelElement: ['label', { string: 'htmlFor=for' }],
    HTMLInputElement: ['input', { string: 'accept alt autocomplete dirName=dirname defaultValue=value max min name pattern placeholder step formTarget=formtarget align useMap=usemap',
        switch: 'defaultChecked=checked disabled formNoValidate=formnovalidate multiple readOnly=readonly required', link: 'src' }],
    HTMLButtonElement: ['button', { string: 'name value formTarget=formtarget', switch: 'disabled formNoValidate=formnovalidate' }],
    HTMLSelectElement: ['select', { string: 'autocomplete name', switch: 'disabled multiple required', number: 'size' }],
    HTMLDataListElement: ['datalist', {}, { get options() { return this.getElementsByTagName('option'); } }],
    HTMLOptGroupElement: ['optgroup', { string: 'label', switch: 'disabled' }],
    HTMLOptionElement: ['option', { switch: 'disabled defaultSelected=selected' }],
    HTMLTextAreaElement: ['textarea', { string: 'autocomplete dirName=dirname name placeholder wrap', switch: 'disabled readOnly=readonly required' }],
    HTMLOutputElement: ['output', { string: 'name' }],
    HTMLProgressElement: ['progress'],
    HTMLMeterElement: ['meter'],
    HTMLFieldSetElement: ['fieldset', { string: 'name', switch: 'disabled' }],
    HTMLLegendElement: ['legend', { string: 'align' }],
    HTMLDetailsElement: ['details', { string: 'name', switch: 'open' }],
    HTMLDialogElement: ['dialog', { switch: 'open' }],
    HTMLScriptElement: ['script', { string: 'type charset integrity event htmlFor=for', switch: 'noModule=nomodule defer', link: 'src' },
        { get text() { return this.textContent; }, set text(text) { this.textContent = text; },
          get async() { return hasAttribute(this, 'async') || !native.inOrder(this); },
          set async(value) {
              native.inOrder(this, !value);
              if (value)
                  setAttribute(this, 'async', '');
              else
                  removeAttribute(this, 'async');
          } }],
    HTMLTemplateElement: ['template'],
    HTMLSlotElement: ['slot', { string: 'name' }],
    HTMLCanvasElement: ['canvas'],
    HTMLMarqueeElement: ['marquee', { string: 'behavior bgColor=bgcolor direction height width', number: 'loop', switch: 'trueSpeed=truespeed' }],
    HTMLFontElement: ['font', { string: 'face size', color: 'color' }],
    HTMLFrameSetElement: ['frameset', { string: 'cols rows' }],
    HTMLFrameElement: ['frame', { string: 'name scrolling frameBorder=frameborder', color: 'marginHeight=marginheight marginWidth=marginwidth', switch: 'noResize=noresize', link: 'src longDesc=longdesc' }],
};
const listIndex = (list, node) => list ? Array.prototype.indexOf.call(list, node) : -1;
const childOf = (parent, name) => {
    for (let node = parent.firstElementChild; node; node = node.nextElementSibling)
        if (node.localName === name)
            return node;
    return null;
};
const setChild = (parent, name, node, before) => {
    childOf(parent, name)?.remove();
    if (node)
        parent.insertBefore(node, before);
};
const insertInto = (parent, list, index, name) => {
    if (index < -1 || index > list.length)
        fail('IndexSizeError', 'The index is outside of the table.');
    return parent.insertBefore(document.createElement(name), list[index] || null);
};
const html = {}, withLinks = [];  // the second one is for url.js
for (const name in htmlKinds) {
    const [tags, reflected = {}, more = {}] = htmlKinds[name];
    const made = html[name] = { [name]: class extends HTMLElement {} }[name];
    for (const kind in reflected)
        if (kind === 'link')
            withLinks.push([made.prototype, reflected[kind]]);
        else
            native.reflect(made.prototype, kind, reflected[kind]);
    show(made.prototype, more);
    for (const tag of tags.split(' '))
        native.looks('html', tag, made.prototype);
}
class HTMLMediaElement extends HTMLElement {}
html.HTMLMediaElement = HTMLMediaElement;
html.HTMLVideoElement = class HTMLVideoElement extends HTMLMediaElement {};
html.HTMLAudioElement = class HTMLAudioElement extends HTMLMediaElement {};
html.HTMLElement = HTMLElement;

// Attributes where only some words count. A property says the first word after them for all others, and the second one if there's no attribute.
const smallLetters = text => text.replace(/[A-Z]+/g, letters => letters.toLowerCase());
const knownWord = (text, words, usual, missing = usual) => text === null ? missing : words.includes(text = smallLetters(text)) ? text : usual;
const referrers = ['', 'no-referrer', 'no-referrer-when-downgrade', 'same-origin', 'origin', 'strict-origin', 'origin-when-cross-origin', 'strict-origin-when-cross-origin', 'unsafe-url'];
for (const [kinds, name, words, usual = '', missing] of [['', 'dir', 'ltr rtl auto'], ['', 'inputMode', 'none text tel url email numeric decimal search'],
    ['', 'enterKeyHint', 'enter done go next previous search send'], ['Anchor Area Image Link Script IFrame', 'referrerPolicy', referrers], ['TableCell', 'scope', 'row col rowgroup colgroup'],
    ['Button Input', 'formMethod', 'get post dialog', 'get', ''], ['Button Input', 'formEnctype', 'application/x-www-form-urlencoded multipart/form-data text/plain', 'application/x-www-form-urlencoded', ''],
    ['Link', 'as', 'fetch audio document embed font image manifest object report script sharedworker style track video worker xslt json'], ['Form', 'autocomplete', 'on off', 'on'],
    ['Track', 'kind', 'subtitles captions descriptions chapters metadata', 'metadata', 'subtitles'], ['Image', 'decoding', 'sync async auto', 'auto'],
    ['Image IFrame', 'loading', 'lazy eager', 'eager'], ['Image Link Script', 'fetchPriority', 'high low auto', 'auto']])
    for (const kind of kinds.split(' ')) {
        const attribute = name.toLowerCase(), all = typeof words === 'string' ? words.split(' ') : words;
        defineProperty(html[`HTML${kind}Element`].prototype, name, { get() { return knownWord(getAttribute(this, attribute), all, usual, missing); },
            set(value) { setAttribute(this, attribute, value); }, enumerable: true, configurable: true });
    }

// And numbers: what they are if there's no good one, the least and the most, and whether anything past those counts as them.
for (const [kinds, names, usual, least, most = 2 ** 31 - 1, isFlexible = false] of [['TableCell', 'colSpan', 1, 1, 1000, true], ['TableCell', 'rowSpan', 1, 0, 65534, true], ['TableCol', 'span', 1, 1, 1000, true],
    ['Image Marquee Object', 'hspace vspace', 0, 0], ['Input TextArea', 'maxLength minLength', -1, 0], ['OList', 'start', 1, -(2 ** 31)], ['Input', 'size', 20, 1], ['TextArea', 'cols', 20, 1],
    ['TextArea', 'rows', 2, 1], ['Marquee', 'scrollAmount', 6, 0], ['Marquee', 'scrollDelay', 85, 0]])
    for (const kind of kinds.split(' '))
        for (const name of names.split(' ')) {
            const attribute = name.toLowerCase();
            defineProperty(html[`HTML${kind}Element`].prototype, name, {
                get() {
                    const [text] = /^[ \t\n\f\r]*[-+]?\d+/.exec(getAttribute(this, attribute) ?? '') ?? [], number = text === undefined ? NaN : +text;
                    return isFlexible && number >= 0 ? Math.min(most, Math.max(least, number)) : number >= least && number <= most ? number || 0 : usual;
                },
                set(value) {
                    value = usual === -1 || least < 0 ? value | 0 : value >>> 0;
                    if (value < least && (usual === -1 || name === 'size'))
                        fail('IndexSizeError', `The value provided (${value}) is not positive or 0.`);
                    setAttribute(this, attribute, value > 2 ** 31 - 1 || (value < least && !isFlexible) ? usual : value);
                }, enumerable: true, configurable: true });
        }
native.looks('html', 'video', html.HTMLVideoElement.prototype);
native.looks('html', 'audio', html.HTMLAudioElement.prototype);
share(html);

// Drawings.
class SVGElement extends Element {
    get ownerSVGElement() { return parentOf(this)?.closest('svg') ?? null; }
    get viewportElement() { return this.ownerSVGElement; }
}
class MathMLElement extends Element {}
share({ SVGElement, MathMLElement });
for (const kind of [SVGElement, MathMLElement]) {
    giveHandlers(kind.prototype, handlerNames);
    for (const name of ['tabIndex', 'nonce', 'autofocus'])
        defineProperty(kind.prototype, name, Object.getOwnPropertyDescriptor(HTMLElement.prototype, name));
}
native.looks('svg', '', SVGElement.prototype);
native.looks('math', '', MathMLElement.prototype);
native.looks('other', '', Element.prototype);
