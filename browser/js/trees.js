
// Going through a page node by node, and parts of it that start and end anywhere.
class NodeFilter {}
delete NodeFilter.prototype.constructor;
const filterConstants = { FILTER_ACCEPT: 1, FILTER_REJECT: 2, FILTER_SKIP: 3, SHOW_ALL: 0xffffffff, SHOW_ELEMENT: 1, SHOW_ATTRIBUTE: 2, SHOW_TEXT: 4, SHOW_CDATA_SECTION: 8,
    SHOW_ENTITY_REFERENCE: 16, SHOW_ENTITY: 32, SHOW_PROCESSING_INSTRUCTION: 64, SHOW_COMMENT: 128, SHOW_DOCUMENT: 256, SHOW_DOCUMENT_TYPE: 512, SHOW_DOCUMENT_FRAGMENT: 1024, SHOW_NOTATION: 2048 };
for (const name in filterConstants)
    defineProperty(NodeFilter, name, { value: filterConstants[name], enumerable: true });
const wantsNode = (walker, node) => {
    const { shows, filter } = store(walker);
    if (!(shows >>> nodeKind(node) - 1 & 1))
        return 3;
    return !filter ? 1 : +(typeof filter === 'function' ? filter(node) : filter.acceptNode(node));
};
const treeAfter = (node, root) => {     // the next one that isn't in this one
    for (; node && node !== root; node = parentOf(node))
        if (node.nextSibling)
            return node.nextSibling;
    return null;
};
const treeNext = (node, root) => node.firstChild ?? treeAfter(node, root);
const treeBefore = (node, root) => {
    if (node === root)
        return null;
    let before = node.previousSibling;
    if (!before)
        return parentOf(node);
    while (before.lastChild)
        before = before.lastChild;
    return before;
};
class TreeWalker {
    constructor() { illegal(); }
    get root() { return store(this).root; }
    get whatToShow() { return store(this).shows; }
    get filter() { return store(this).filter; }
    get currentNode() { return store(this).node; }
    set currentNode(node) { store(this).node = node; }
    parentNode() {
        const data = store(this);
        for (let node = data.node; node && node !== data.root;) {
            node = parentOf(node);
            if (node && wantsNode(this, node) === 1)
                return data.node = node;
        }
        return null;
    }
    firstChild() { return walkChildren(this, 'firstChild', 'nextSibling'); }
    lastChild() { return walkChildren(this, 'lastChild', 'previousSibling'); }
    nextSibling() { return walkSiblings(this, 'firstChild', 'nextSibling'); }
    previousSibling() { return walkSiblings(this, 'lastChild', 'previousSibling'); }
    nextNode() {
        const data = store(this);
        for (let node = data.node, how = 1; ;) {
            node = how === 2 ? treeAfter(node, data.root) : treeNext(node, data.root);
            if (!node)
                return null;
            how = wantsNode(this, node);
            if (how === 1)
                return data.node = node;
        }
    }
    previousNode() {
        const data = store(this);
        for (let node = data.node; node && node !== data.root;) {
            let before = node.previousSibling;
            for (; before; before = node.previousSibling) {
                node = before;
                let how = wantsNode(this, node);
                while (how !== 2 && node.lastChild) {
                    node = node.lastChild;
                    how = wantsNode(this, node);
                }
                if (how === 1)
                    return data.node = node;
            }
            if (node === data.root || !parentOf(node))
                return null;
            node = parentOf(node);
            if (wantsNode(this, node) === 1)
                return data.node = node;
        }
        return null;
    }
}
function walkChildren(walker, first, next) {
    const data = store(walker);
    for (let node = data.node[first]; node;) {
        const how = wantsNode(walker, node);
        if (how === 1)
            return data.node = node;
        if (how === 3 && node[first]) {
            node = node[first];
            continue;
        }
        while (node && !node[next]) {
            node = parentOf(node);
            if (!node || node === data.root || node === data.node)
                return null;
        }
        node = node && node[next];
    }
    return null;
}
function walkSiblings(walker, first, next) {
    const data = store(walker);
    let node = data.node;
    while (node && node !== data.root) {
        for (let beside = node[next]; beside;) {
            node = beside;
            const how = wantsNode(walker, node);
            if (how === 1)
                return data.node = node;
            beside = how === 2 || !node[first] ? node[next] : node[first];
        }
        node = parentOf(node);
        if (!node || node === data.root || wantsNode(walker, node) === 1)
            return null;
    }
    return null;
}
class NodeIterator {             // it goes on in the right place even if the node where it is gets taken out
    constructor() { illegal(); }
    get root() { return store(this).root; }
    get whatToShow() { return store(this).shows; }
    get filter() { return store(this).filter; }
    get referenceNode() { return store(this).node; }
    get pointerBeforeReferenceNode() { return store(this).isBefore; }
    nextNode() { return iterate(this, true); }
    previousNode() { return iterate(this, false); }
    detach() {}
}
function iterate(iterator, isForward) {
    const data = store(iterator), { root } = data;
    let { node, isBefore } = data;
    if (!root.contains(node)) {
        node = data.around.find(one => root.contains(one)) ?? root;
        isBefore = false;
    }
    for (;;) {
        if (isForward ? isBefore : !isBefore)
            isBefore = !isBefore;
        else
            node = isForward ? treeNext(node, root) : treeBefore(node, root);
        if (!node)
            return null;
        if (wantsNode(iterator, node) === 1)
            break;
    }
    const around = [];
    for (let one = treeBefore(node, root); one; one = one === root ? null : one.previousSibling ?? parentOf(one))
        around.push(one);
    assign(data, { node, isBefore, around });
    return node;
}
const walkerFor = (kind, root, shows, filter) => {
    if (!nodeKind(root))
        throw new TypeError("parameter 1 is not of type 'Node'.");
    const walker = create(kind.prototype);
    assign(store(walker), { root, node: root, shows: shows >>> 0, filter: filter ?? null, isBefore: true, around: [] });
    return walker;
};

// A range has a node and a place in it for its start and for its end.
// shortcut: these don't move along when a script changes the page around them, only make them do that if a page needs it
const lengthOf = node => nodeKind(node) === 3 || nodeKind(node) === 8 ? node.data.length : nodeKind(node) === 10 ? 0 : node.childNodes.length;
const isTogether = (a, b) => a.getRootNode() === b.getRootNode();
const checkPlace = (node, offset) => {   // like in other browsers
    if (!nodeKind(node))
        throw new TypeError("parameter 1 is not of type 'Node'.");
    if (nodeKind(node) === 10)
        fail('InvalidNodeTypeError', "The node provided is of type '#doctype'.");
    return offset >>> 0 > lengthOf(node) ? fail('IndexSizeError', `There is no child at offset ${offset >>> 0}.`) : offset >>> 0;
};
const parentFor = node => parentOf(node) ?? fail('InvalidNodeTypeError', 'the given Node has no parent.');
const comparePlaces = (a, i, b, j) => {  // -1, 0 or 1
    if (a === b)
        return Math.sign(i - j);
    const order = a.compareDocumentPosition(b);
    if (order & 8)               // b is around a
        return -comparePlaces(b, j, a, i);
    if (order & 16) {
        let child = b;
        while (parentOf(child) !== a)
            child = parentOf(child);
        return listIndex(a.childNodes, child) < i ? 1 : -1;
    }
    return order & 4 ? -1 : 1;
};
class AbstractRange {
    get startContainer() { return store(this).start[0]; }
    get startOffset() { return Math.min(store(this).start[1], lengthOf(store(this).start[0])); }
    get endContainer() { return store(this).end[0]; }
    get endOffset() { return Math.min(store(this).end[1], lengthOf(store(this).end[0])); }
    get collapsed() { return this.startContainer === this.endContainer && this.startOffset === this.endOffset; }
}
class StaticRange extends AbstractRange {
    constructor({ startContainer, startOffset, endContainer, endOffset }) {
        super();
        assign(store(this), { start: [startContainer, startOffset], end: [endContainer, endOffset] });
    }
}
const isText = node => nodeKind(node) === 3;
class Range extends AbstractRange {
    constructor() {
        super();
        assign(store(this), { start: [document, 0], end: [document, 0] });
    }
    get commonAncestorContainer() {
        let node = this.startContainer;
        while (!node.contains(this.endContainer))
            node = parentOf(node);
        return node;
    }
    setStart(node, offset) { putEdge(this, 'start', node, offset); }
    setEnd(node, offset) { putEdge(this, 'end', node, offset); }
    setStartBefore(node) { this.setStart(parentFor(node), listIndex(parentOf(node).childNodes, node)); }
    setStartAfter(node) { this.setStart(parentFor(node), listIndex(parentOf(node).childNodes, node) + 1); }
    setEndBefore(node) { this.setEnd(parentFor(node), listIndex(parentOf(node).childNodes, node)); }
    setEndAfter(node) { this.setEnd(parentFor(node), listIndex(parentOf(node).childNodes, node) + 1); }
    collapse(toStart = false) { const data = store(this); if (toStart) data.end = data.start; else data.start = data.end; }
    selectNode(node) {
        this.setStartBefore(node);
        this.setEndAfter(node);
    }
    selectNodeContents(node) {
        checkPlace(node, 0);
        assign(store(this), { start: [node, 0], end: [node, lengthOf(node)] });
    }
    compareBoundaryPoints(how, other) {
        const [mine, theirs] = [['start', 'start'], ['end', 'start'], ['end', 'end'], ['start', 'end']][how & 65535] ?? fail('NotSupportedError', 'The comparison method is not one of the four.');
        if (!isTogether(this.startContainer, other.startContainer))
            fail('WrongDocumentError', 'The two Ranges are not in the same tree.');
        return comparePlaces(...store(this)[mine], ...store(other)[theirs]);
    }
    comparePoint(node, offset) {
        if (nodeKind(node) && !isTogether(node, this.startContainer))
            fail('WrongDocumentError', 'The node provided and the Range are not in the same tree.');
        offset = checkPlace(node, offset);
        return comparePlaces(node, offset, ...store(this).start) < 0 ? -1 : comparePlaces(node, offset, ...store(this).end) > 0 ? 1 : 0;
    }
    isPointInRange(node, offset) { return (!nodeKind(node) || isTogether(node, this.startContainer)) && this.comparePoint(node, offset) === 0; }
    intersectsNode(node) {
        const parent = parentOf(node);
        if (!isTogether(node, this.startContainer))
            return false;
        if (!parent)
            return true;
        const at = listIndex(parent.childNodes, node);
        return comparePlaces(parent, at, ...store(this).end) < 0 && comparePlaces(parent, at + 1, ...store(this).start) > 0;
    }
    cloneRange() {
        const { start, end } = store(this), range = new Range();
        assign(store(range), { start, end });
        return range;
    }
    detach() {}
    toString() {
        const { startContainer, startOffset, endContainer, endOffset } = this;
        if (startContainer === endContainer && isText(startContainer))
            return startContainer.data.slice(startOffset, endOffset);
        let text = isText(startContainer) ? startContainer.data.slice(startOffset) : '';
        const root = this.commonAncestorContainer;
        for (let node = root; node; node = treeNext(node, root))
            if (isText(node) && node !== startContainer && node !== endContainer && this.intersectsNode(node))
                text += node.data;
        return isText(endContainer) ? text + endContainer.data.slice(0, endOffset) : text;
    }
    deleteContents() { takeContents(this, 'delete'); }
    extractContents() { return takeContents(this, 'extract'); }
    cloneContents() { return takeContents(this, 'clone'); }
    insertNode(node) {
        const { startContainer: start, startOffset: at, collapsed: isEmpty } = this, parent = isText(start) ? parentOf(start) : start;
        if (nodeKind(start) === 8 || !parent || start === node || node.contains(parent))
            fail('HierarchyRequestError', 'The node cannot be inserted here.');
        let before = isText(start) ? start.splitText(at) : start.childNodes[at] ?? null;
        if (before === node)
            before = node.nextSibling;
        parent.insertBefore(node, before);
        if (isEmpty)
            this.setEnd(parent, before ? listIndex(parent.childNodes, before) : parent.childNodes.length);
    }
    surroundContents(node) {
        const { startContainer: start, endContainer: end } = this;
        if ((isText(start) ? parentOf(start) : start) !== (isText(end) ? parentOf(end) : end))
            fail('InvalidStateError', 'The Range has partially selected a non-Text node.');
        if ([9, 10, 11].includes(nodeKind(node)))
            fail('InvalidNodeTypeError', `The node provided is of type '${node.nodeName}'.`);
        const inside = this.extractContents();
        node.replaceChildren();
        this.insertNode(node);
        node.appendChild(inside);
        this.selectNode(node);
    }
    createContextualFragment(html) {
        const around = nodeKind(this.startContainer) === 1 ? this.startContainer : parentOf(this.startContainer);
        const fragment = native.fragment(nodeKind(around) === 1 ? around : document.body, `${html}`);
        fragment.querySelectorAll('script').forEach(script => {  // these run once they're on the page
            const again = document.createElement('script');
            for (const name of script.getAttributeNames())
                setAttribute(again, name, getAttribute(script, name));
            again.textContent = script.textContent;
            script.replaceWith(again);
        });
        return fragment;
    }
    getBoundingClientRect() {
        const all = [...this.getClientRects()];
        if (!all.length)
            return new DOMRect();
        const left = Math.min(...all.map(one => one.left)), top = Math.min(...all.map(one => one.top));
        return new DOMRect(left, top, Math.max(...all.map(one => one.right)) - left, Math.max(...all.map(one => one.bottom)) - top);
    }
    getClientRects() {
        const { startContainer: start, startOffset: from, endContainer: end, endOffset: to } = this, root = this.commonAncestorContainer, all = [];
        for (let node = root; node; node = treeNext(node, root))
            if (isText(node) && (node === start || node === end || this.intersectsNode(node)))
                all.push(...linesOf(node, node === start ? from : 0, node === end ? to : node.length));
            else if (nodeKind(node) === 1 && !node.contains(start) && !node.contains(end) && this.intersectsNode(node))
                all.push(...linesOf(node));
        return listOf(DOMRectList.prototype, () => all);
    }
}
[['START_TO_START', 0], ['START_TO_END', 1], ['END_TO_END', 2], ['END_TO_START', 3]].forEach(([name, value]) => {
    for (const place of [Range, Range.prototype])
        defineProperty(place, name, { value, enumerable: true });
});
function putEdge(range, edge, node, offset) {
    const data = store(range);
    data[edge] = [node, checkPlace(node, offset)];
    if (data.start[0].getRootNode() !== data.end[0].getRootNode() || comparePlaces(...data.start, ...data.end) > 0)
        data[edge === 'start' ? 'end' : 'start'] = data[edge];
}
// Takes out what's in a range, or makes a copy of it. Parts that are only half in it stay, and their copies get the other half.
function takeContents(range, how) {
    const { startContainer: start, startOffset: from, endContainer: end, endOffset: to } = range, fragment = document.createDocumentFragment();
    if (range.collapsed)
        return fragment;
    const takes = how !== 'clone', steps = [];  // nothing changes before it's clear what's in the range
    const copyInto = (parent, into) => {
        for (const node of parent.childNodes) {
            const at = listIndex(parent.childNodes, node);
            if (!range.intersectsNode(node) && node !== start && node !== end)
                continue;
            if (comparePlaces(parent, at, start, from) >= 0 && comparePlaces(parent, at + 1, end, to) <= 0) {
                steps.push(() => into.appendChild(takes ? node : node.cloneNode(true)));
            } else if (isText(node)) {
                steps.push(() => into.appendChild(cutText(node, node === start ? from : 0, node === end ? to : node.data.length)));
            } else {
                const copy = node.cloneNode(false);
                steps.push(() => into.appendChild(copy));
                copyInto(node, copy);
            }
        }
    };
    const cutText = (node, first, last) => {
        const copy = document.createTextNode(node.data.slice(first, last));
        if (takes)
            node.replaceData(first, last - first, '');
        return copy;
    };
    let top = start, left = [start, from];   // where the range is afterwards
    if (!start.contains(end)) {
        while (!parentOf(top).contains(end))
            top = parentOf(top);
        left = [parentOf(top), listIndex(parentOf(top).childNodes, top) + 1];
    }
    if (start === end && isText(start))
        fragment.appendChild(cutText(start, from, to));
    else
        copyInto(range.commonAncestorContainer, fragment);
    steps.forEach(step => step());
    if (takes)
        assign(store(range), { start: left, end: left });
    return fragment;
}

// What's marked on the page: by a script, or by someone with the mouse.
class Selection {
    constructor() { illegal(); }
    get rangeCount() { return store(this).range ? 1 : 0; }
    get anchorNode() { return store(this).range?.[store(this).isBack ? 'endContainer' : 'startContainer'] ?? null; }
    get anchorOffset() { return store(this).range?.[store(this).isBack ? 'endOffset' : 'startOffset'] ?? 0; }
    get focusNode() { return store(this).range?.[store(this).isBack ? 'startContainer' : 'endContainer'] ?? null; }
    get focusOffset() { return store(this).range?.[store(this).isBack ? 'startOffset' : 'endOffset'] ?? 0; }
    get baseNode() { return this.anchorNode; }
    get extentNode() { return this.focusNode; }
    get isCollapsed() { return store(this).range?.collapsed ?? true; }
    get type() { return !store(this).range ? 'None' : this.isCollapsed ? 'Caret' : 'Range'; }
    get direction() { return this.isCollapsed ? 'none' : store(this).isBack ? 'backward' : 'forward'; }
    getRangeAt(index) { return index === 0 && store(this).range || fail('IndexSizeError', `${index} is not a valid index.`); }
    addRange(range) { if (!store(this).range && isTogether(range.startContainer, document)) markRange(range); }
    removeRange(range) { if (store(this).range === range) markRange(null); else fail('NotFoundError', 'The given range is not in the selection.'); }
    removeAllRanges() { markRange(null); }
    empty() { markRange(null); }
    collapse(node, offset = 0) {
        const range = node ? new Range() : null;
        if (node && (checkPlace(node, offset), !isTogether(node, document)))
            return;
        range?.setStart(node, offset);
        range?.collapse(true);
        markRange(range);
    }
    setPosition(node, offset) { this.collapse(node, offset); }
    collapseToStart() { this.collapse(markedRange().startContainer, markedRange().startOffset); }
    collapseToEnd() { this.collapse(markedRange().endContainer, markedRange().endOffset); }
    extend(node, offset = 0) {
        checkPlace(node, offset);
        if (!isTogether(node, document))
            return;
        markedRange();
        this.setBaseAndExtent(this.anchorNode, this.anchorOffset, node, offset);
    }
    setBaseAndExtent(from, start, to, end) {
        if (!from || !to)
            return this.removeAllRanges();
        start = checkPlace(from, start), end = checkPlace(to, end);
        if (!isTogether(from, document) || !isTogether(to, document))
            return;
        const range = new Range(), isBack = comparePlaces(from, start, to, end) > 0;
        range.setStart(...isBack ? [to, end] : [from, start]);
        range.setEnd(...isBack ? [from, start] : [to, end]);
        markRange(range, isBack);
    }
    selectAllChildren(node) {
        const range = new Range();
        range.selectNodeContents(node);
        markRange(range);
    }
    containsNode(node, isPartly = false) {
        const { range } = store(this);
        return !!range && range.intersectsNode(node) && (isPartly || (range.isPointInRange(parentOf(node), listIndex(parentOf(node).childNodes, node)) && range.isPointInRange(parentOf(node), listIndex(parentOf(node).childNodes, node) + 1)));
    }
    deleteFromDocument() { store(this).range?.deleteContents(); }
    modify() {}
    toString() { return store(this).range && !this.isCollapsed ? store(this).range.toString() : native.selected(); }
}
const selection = create(Selection.prototype);
const markedRange = () => store(selection).range ?? fail('InvalidStateError', 'There is no selection.');
let isTelling = false;
function markRange(range, isBack = false) {
    assign(store(selection), { range, isBack });
    if (!isTelling)
        later(() => {
            isTelling = false;
            fire(document, 'selectionchange');
        });
    isTelling = true;
}
share({ NodeFilter, TreeWalker, NodeIterator, AbstractRange, StaticRange, Range, Selection });
show(window, { getSelection() { return selection; } });
show(Document.prototype, {
    createTreeWalker(root, shows = 0xffffffff, filter = null) { return walkerFor(TreeWalker, root, shows, filter); },
    createNodeIterator(root, shows = 0xffffffff, filter = null) { return walkerFor(NodeIterator, root, shows, filter); },
    createRange() { return new Range(); },
    getSelection() { return this === document ? selection : null; },
    execCommand(name) {
        const kind = `${name}`.toLowerCase();
        if (kind !== 'copy' && kind !== 'cut')
            return false;
        const field = native.focused(), marks = field instanceof HTMLTextAreaElement || field instanceof HTMLInputElement ? native.marked(field) : [0, 0];
        const text = marks[0] < marks[1] ? field.value.slice(marks[0], marks[1]) : selection.toString();
        native.copy(text);
        return text !== '';
    },
    queryCommandSupported(name) { return /^(copy|cut)$/i.test(name); },
    queryCommandEnabled(name) { return this.queryCommandSupported(name); },
});

// Texts as pages, and pages as texts.
const entityTexts = { lt: '<', gt: '>', amp: '&', quot: '"', apos: "'" };
const plainXML = text => text.replace(/&(?:#x([0-9a-f]+)|#(\d+)|(\w+));/gi, (all, hex, number, name) => name ? entityTexts[name] ?? all : String.fromCodePoint(parseInt(hex ?? number, hex ? 16 : 10)));
function readXML(text) {
    const made = plainDocument(XMLDocument.prototype, 'application/xml'), spaces = [{}];
    let parent = made;
    for (const [all, comment, data, tag, attributes, isClosed, end, plain] of text.matchAll(/<!--([^]*?)-->|<!\[CDATA\[([^]*?)\]\]>|<\?[^]*?\?>|<!DOCTYPE[^>[]*(?:\[[^\]]*\])?[^>]*>|<([^\s/>!?]+)((?:\s+[^\s=>/]+(?:\s*=\s*(?:"[^"]*"|'[^']*'))?)*)\s*(\/?)>|<\/([^\s>]+)\s*>|([^<]+)/gi)) {
        if (comment !== undefined) {
            parent.appendChild(made.createComment(comment));
        } else if (tag) {
            if (parent === made && made.firstElementChild) {  // there can only be one
                parent = null;
                break;
            }
            const known = { ...spaces[spaces.length - 1] }, list = [...attributes.matchAll(/([^\s=]+)(?:\s*=\s*(?:"([^"]*)"|'([^']*)'))?/g)];
            for (const [, name, a, b] of list)
                if (/^xmlns(:|$)/.test(name))
                    known[name.slice(6)] = plainXML(a ?? b ?? '');
            const element = made.createElementNS(known[tag.includes(':') ? tag.split(':')[0] : ''] ?? null, tag);
            for (const [, name, a, b] of list)
                setAttribute(element, name, plainXML(a ?? b ?? ''));
            parent.appendChild(element);
            if (!isClosed) {
                parent = element;
                spaces.push(known);
            }
        } else if (end) {
            if (parent === made)
                break;
            parent = parentOf(parent);
            spaces.pop();
        } else if (parent !== made && (data ?? plain)) {
            parent.appendChild(made.createTextNode(data ?? plainXML(plain)));
        }
    }
    if (parent !== made || !made.firstElementChild) {
        made.replaceChildren();
        made.appendChild(made.createElementNS('http://www.mozilla.org/newlayout/xml/parsererror.xml', 'parsererror'));
    }
    return made;
}
class DOMParser {
    parseFromString(text, type) {
        if (!/^(text\/(html|xml)|application\/(xml|xhtml\+xml)|image\/svg\+xml)$/.test(type))
            throw new TypeError(`Failed to execute 'parseFromString' on 'DOMParser': The provided value '${type}' is not a valid enum value of type SupportedType.`);
        if (type === 'text/html')
            return native.document(`${text}`);
        const made = readXML(`${text}`);
        store(made).contentType = type;
        return made;
    }
}
class XMLSerializer {
    serializeToString(node) {
        const text = nodeKind(node) === 9 ? [...node.childNodes].map(child => this.serializeToString(child)).join('') : nodeKind(node) === 11 ? [...node.childNodes].map(child => this.serializeToString(child)).join('')
            : nodeKind(node) === 3 ? node.data.replace(/[<>&]/g, c => `&${c === '<' ? 'lt' : c === '>' ? 'gt' : 'amp'};`) : nodeKind(node) === 10 ? `<!DOCTYPE ${node.name}>` : node.outerHTML ?? `<!--${node.data}-->`;
        const needsSpace = nodeKind(node) === 1 && !hasAttribute(node, 'xmlns') && node.namespaceURI && node.localName === text.slice(1, 1 + node.localName.length);
        return needsSpace ? `<${node.localName} xmlns="${node.namespaceURI}"${text.slice(1 + node.localName.length)}` : text;
    }
}
share({ DOMParser, XMLSerializer });
