// XPath 1.0: finds parts of a page with a path like //a[@href]/b[1].
const xpathKinds = { comment: 8, text: 3, 'processing-instruction': 7 };
const xpathText = node => node.nodeType === 9 ? node.documentElement?.textContent ?? '' : node.nodeType === 1 || node.nodeType === 11 ? node.textContent : node.nodeValue ?? '';
const xpathNumber = text => /^\s*-?(\d+(\.\d*)?|\.\d+)\s*$/.test(text) ? +text : NaN;
const toText = value => Array.isArray(value) ? value.length ? xpathText(inOrder(value)[0]) : '' : `${value}`;
const toNumber = value => typeof value === 'number' ? value : typeof value === 'boolean' ? +value : xpathNumber(toText(value));
const toBoolean = value => Array.isArray(value) ? value.length > 0 : !!value;
const upwards = node => node.nodeType === 2 ? node.ownerElement : parentOf(node);
const inOrder = nodes => nodes.sort((a, b) => {
    const x = a.ownerElement ?? a, y = b.ownerElement ?? b;
    return x !== y ? x.compareDocumentPosition(y) & 4 ? -1 : 1 : a === b || a === x ? 0 : b === y ? 1 : [...x.attributes].indexOf(a) - [...x.attributes].indexOf(b);
});
const xpathAxes = {
    child: node => node.nodeType === 2 ? [] : [...node.childNodes],
    descendant: node => xpathAxes.child(node).flatMap(child => [child, ...xpathAxes.descendant(child)]),
    'descendant-or-self': node => [node, ...xpathAxes.descendant(node)],
    self: node => [node],
    parent: node => upwards(node) ? [upwards(node)] : [],
    ancestor: node => upwards(node) ? [upwards(node), ...xpathAxes.ancestor(upwards(node))] : [],
    'ancestor-or-self': node => [node, ...xpathAxes.ancestor(node)],
    attribute: node => node.nodeType === 1 ? [...node.attributes].filter(one => !/^xmlns(:|$)/.test(one.name)) : [],
    'following-sibling': node => node.nextSibling && node.nodeType !== 2 ? [node.nextSibling, ...xpathAxes['following-sibling'](node.nextSibling)] : [],
    'preceding-sibling': node => node.previousSibling && node.nodeType !== 2 ? [node.previousSibling, ...xpathAxes['preceding-sibling'](node.previousSibling)] : [],
    following: node => [node, ...xpathAxes.ancestor(node)].flatMap(xpathAxes['following-sibling']).flatMap(xpathAxes['descendant-or-self']),
    preceding: node => [node, ...xpathAxes.ancestor(node)].flatMap(xpathAxes['preceding-sibling']).flatMap(one => xpathAxes['descendant-or-self'](one).reverse()),
    namespace: () => [],
};
// Each gets { node, place, count } and the values of its arguments.
const xpathFunctions = {
    last: now => now.count, position: now => now.place, count: (now, nodes) => nodes.length,
    id: (now, ids) => { const all = Array.isArray(ids) ? ids.map(xpathText).join(' ') : toText(ids), from = now.node.ownerDocument ?? now.node; return all.split(/\s+/).map(id => from.getElementById(id)).filter(one => one); },
    'local-name': (now, nodes = [now.node]) => { const [node] = inOrder(nodes); return node?.localName ?? node?.target ?? ''; },
    'namespace-uri': (now, nodes = [now.node]) => inOrder(nodes)[0]?.namespaceURI ?? '',
    name: (now, nodes = [now.node]) => { const [node] = inOrder(nodes); return node?.nodeType === 1 ? (node.prefix ? node.prefix + ':' : '') + node.localName : node?.name ?? node?.target ?? ''; },
    string: (now, value = [now.node]) => toText(value), concat: (now, ...all) => all.map(toText).join(''),
    'starts-with': (now, a, b) => toText(a).startsWith(toText(b)), contains: (now, a, b) => toText(a).includes(toText(b)),
    'substring-before': (now, a, b) => { const at = toText(a).indexOf(toText(b)); return at < 0 ? '' : toText(a).slice(0, at); },
    'substring-after': (now, a, b) => { const at = toText(a).indexOf(toText(b)); return at < 0 ? '' : toText(a).slice(at + toText(b).length); },
    substring: (now, text, from, length = Infinity) => {
        const start = xpathRound(toNumber(from)), stop = start + xpathRound(toNumber(length));
        return [...toText(text)].filter((letter, i) => i + 1 >= start && i + 1 < stop).join('');
    },
    'string-length': (now, text = [now.node]) => [...toText(text)].length, 'normalize-space': (now, text = [now.node]) => toText(text).trim().replace(/[ \t\r\n]+/g, ' '),
    translate: (now, text, from, to) => { const a = [...toText(from)], b = [...toText(to)]; return [...toText(text)].map(one => a.includes(one) ? b[a.indexOf(one)] ?? '' : one).join(''); },
    boolean: (now, value) => toBoolean(value), not: (now, value) => !toBoolean(value), true: () => true, false: () => false,
    lang: (now, wanted) => { const has = xpathAxes['ancestor-or-self'](now.node).find(one => one.nodeType === 1 && one.hasAttribute('xml:lang')), is = has?.getAttribute('xml:lang').toLowerCase(), want = toText(wanted).toLowerCase(); return is === want || !!is?.startsWith(want + '-'); },
    number: (now, value = [now.node]) => toNumber(value), sum: (now, nodes) => nodes.reduce((all, node) => all + xpathNumber(xpathText(node)), 0),
    floor: (now, value) => Math.floor(toNumber(value)), ceiling: (now, value) => Math.ceil(toNumber(value)), round: (now, value) => xpathRound(toNumber(value)),
};
const xpathRound = number => Math.floor(number + 0.5);
function xpathCompare(sign, a, b) {
    const isEqual = sign === '=' || sign === '!=';
    const test = (x, y) => sign === '=' ? x === y : sign === '!=' ? x !== y : sign === '<' ? x < y : sign === '>' ? x > y : sign === '<=' ? x <= y : x >= y;
    if (typeof a === 'boolean' || typeof b === 'boolean')
        return isEqual ? test(toBoolean(a), toBoolean(b)) : test(+toBoolean(a), +toBoolean(b));
    if (!Array.isArray(a) && !Array.isArray(b))
        return isEqual && typeof a === 'string' && typeof b === 'string' ? test(a, b) : test(toNumber(a), toNumber(b));
    const values = (one, other) => Array.isArray(one) ? one.map(xpathText) : [one], asText = isEqual && typeof a !== 'number' && typeof b !== 'number';
    return values(a).some(x => values(b).some(y => asText ? test(x, y) : test(toNumber(x), toNumber(y))));
}

function readXPath(text, resolver) {  // a function that gets { node, place, count }
    const isWrong = () => fail('SyntaxError', `Failed to execute 'evaluate' on 'Document': The string '${text}' is not a valid XPath expression.`);
    const words = text.match(/"[^"]*"|'[^']*'|\d+(?:\.\d*)?|\.\d+|\.\.|::|\/\/|!=|<=|>=|[\w\u0080-\uffff][-.\w\u0080-\uffff]*(?::(?!:)(?:[\w\u0080-\uffff][-.\w\u0080-\uffff]*|\*))?|[^\s]/g) ?? isWrong();
    let at = 0;
    const next = word => words[at] === word && (at++, true), need = word => next(word) || isWrong();
    const isName = word => /^[\w\u0080-\uffff]/.test(word ?? '') && !/^\d/.test(word);
    const both = (part, signs, make) => () => {
        let left = part();
        while (signs.includes(words[at])) {
            const sign = words[at++], a = left, b = part();
            left = make(sign, a, b);
        }
        return left;
    };
    const readUnion = () => {
        let left = readPath();
        while (next('|')) {
            const a = left, b = readPath();
            left = now => [...new Set([...a(now), ...b(now)])];
        }
        return left;
    };
    const readSigned = () => {
        if (!next('-'))
            return readUnion();
        const value = readSigned();
        return now => -toNumber(value(now));
    };
    const readProduct = both(readSigned, ['*', 'div', 'mod'], (sign, a, b) => now => sign === '*' ? toNumber(a(now)) * toNumber(b(now)) : sign === 'div' ? toNumber(a(now)) / toNumber(b(now)) : toNumber(a(now)) % toNumber(b(now)));
    const readSum = both(readProduct, ['+', '-'], (sign, a, b) => now => sign === '+' ? toNumber(a(now)) + toNumber(b(now)) : toNumber(a(now)) - toNumber(b(now)));
    const readOrder = both(readSum, ['<', '>', '<=', '>='], (sign, a, b) => now => xpathCompare(sign, a(now), b(now)));
    const readEqual = both(readOrder, ['=', '!='], (sign, a, b) => now => xpathCompare(sign, a(now), b(now)));
    const readAnd = both(readEqual, ['and'], (sign, a, b) => now => toBoolean(a(now)) && toBoolean(b(now)));
    const readAll = both(readAnd, ['or'], (sign, a, b) => now => toBoolean(a(now)) || toBoolean(b(now)));
    const choose = (nodes, tests) => tests.reduce((left, test) => left.filter((node, i) => {
        const is = test({ node, place: i + 1, count: left.length });
        return typeof is === 'number' ? is === i + 1 : toBoolean(is);
    }), nodes);
    const readTests = () => {
        const tests = [];
        while (next('[')) {
            tests.push(readAll());
            need(']');
        }
        return tests;
    };
    const readStep = () => {
        if (next('.'))
            return node => [node];
        if (next('..'))
            return xpathAxes.parent;
        const axis = next('@') ? 'attribute' : words[at + 1] === '::' ? words[(at += 2) - 2] : 'child', word = words[at++], kind = axis === 'attribute' ? 2 : 1;
        if (!xpathAxes[axis] || (word !== '*' && !isName(word)))
            isWrong();
        let fits;
        if (words[at] === '(') {
            at++;
            const wanted = words[at] !== ')' ? words[at++].slice(1, -1) : undefined;
            need(')');
            if (word !== 'node' && !xpathKinds[word])
                isWrong();
            fits = node => word === 'node' || (node.nodeType === xpathKinds[word] && (wanted === undefined || node.target === wanted)) || (word === 'text' && node.nodeType === 4);
        } else {
            const [prefix, name] = word.includes(':') ? word.split(':') : [null, word];
            const space = prefix === null ? null : (typeof resolver === 'function' ? resolver(prefix) : resolver?.lookupNamespaceURI(prefix)) || fail('NamespaceError', `The prefix '${prefix}' can't be resolved.`);
            fits = node => {
                if (node.nodeType !== kind || (space !== null && node.namespaceURI !== space))
                    return false;
                const isPlain = kind === 1 && node.namespaceURI === 'http://www.w3.org/1999/xhtml' && node.ownerDocument instanceof HTMLDocument;
                return name === '*' || (node.localName === (isPlain ? name.toLowerCase() : name) && (space !== null || isPlain || !node.namespaceURI));
            };
        }
        const tests = readTests(), all = xpathAxes[axis];
        return node => choose(all(node).filter(fits), tests);
    };
    const readPath = () => {
        const word = words[at] ?? isWrong(), isCall = isName(word) && words[at + 1] === '(' && word !== 'node' && !xpathKinds[word];
        let from;
        if (word === '(' || word === '$' || isCall || /^["'\d]|^\.\d/.test(word)) {
            at++;
            if (word === '(') {
                from = readAll();
                need(')');
            } else if (isCall) {
                const act = Object.hasOwn(xpathFunctions, word) ? xpathFunctions[word] : isWrong(), values = [];
                at++;
                while (!next(')')) {
                    values.push(readAll());
                    if (words[at] !== ')')
                        need(',');
                }
                from = now => act(now, ...values.map(value => value(now)));
            } else {
                const value = /^["']/.test(word) ? word.slice(1, -1) : word === '$' ? isWrong() : +word;
                from = () => value;
            }
            if (words[at] === '[') {
                const start = from, tests = readTests();
                from = now => choose(inOrder(start(now)), tests);
            }
            if (words[at] !== '/' && words[at] !== '//')
                return from;
        }
        const steps = [];
        if (!from && word === '/' && (at++, !(isName(words[at]) || ['*', '@', '.', '..'].includes(words[at]))))
            return now => [rootOf(now.node)];
        if (!from && word !== '/' && word !== '//')
            steps.push(readStep());
        else if (!from && word === '/')
            steps.push(readStep());
        while (words[at] === '/' || words[at] === '//') {
            if (words[at++] === '//')
                steps.push(xpathAxes['descendant-or-self']);
            steps.push(readStep());
        }
        const isFromTop = !from && (word === '/' || word === '//');
        return now => steps.reduce((nodes, step) => [...new Set(nodes.flatMap(step))], from ? from(now) : [isFromTop ? rootOf(now.node) : now.node]);
    };
    const rootOf = node => { const above = upwards(node); return above ? rootOf(above) : node; };
    const made = readAll();
    if (at < words.length)
        isWrong();
    return made;
}

const wrongType = message => { throw new TypeError(message); };
const resultOf = (result, ...types) => types.includes(store(result).type) ? store(result).value : wrongType('The result type is not the one that was asked for.');
class XPathResult {
    constructor() { illegal(); }
    get resultType() { return store(this).type; }
    get numberValue() { return resultOf(this, 1); }
    get stringValue() { return resultOf(this, 2); }
    get booleanValue() { return resultOf(this, 3); }
    get singleNodeValue() { return resultOf(this, 8, 9)[0] ?? null; }
    get snapshotLength() { return resultOf(this, 6, 7).length; }
    get invalidIteratorState() { return false; }
    snapshotItem(index) { return resultOf(this, 6, 7)[index] ?? null; }
    iterateNext() { return resultOf(this, 4, 5)[store(this).at++] ?? null; }
}
['ANY_TYPE', 'NUMBER_TYPE', 'STRING_TYPE', 'BOOLEAN_TYPE', 'UNORDERED_NODE_ITERATOR_TYPE', 'ORDERED_NODE_ITERATOR_TYPE', 'UNORDERED_NODE_SNAPSHOT_TYPE', 'ORDERED_NODE_SNAPSHOT_TYPE',
    'ANY_UNORDERED_NODE_TYPE', 'FIRST_ORDERED_NODE_TYPE'].forEach((name, value) => {
    for (const place of [XPathResult, XPathResult.prototype])
        defineProperty(place, name, { value, enumerable: true });
});
class XPathExpression {
    constructor() { illegal(); }
    evaluate(node, type = 0) {
        const value = store(this).find({ node, place: 1, count: 1 }), result = create(XPathResult.prototype), isList = Array.isArray(value);
        type = +type || (isList ? 4 : typeof value === 'number' ? 1 : typeof value === 'string' ? 2 : 3);
        if (type > 3 && !isList)
            wrongType('The result is not a node set, and therefore cannot be converted to the desired type.');
        assign(store(result), { type, at: 0, value: type === 1 ? toNumber(value) : type === 2 ? toText(value) : type === 3 ? toBoolean(value) : [5, 7, 9].includes(type) ? inOrder(value) : value });
        return result;
    }
}
const xpathWays = {
    createExpression(text, resolver = null) { const made = create(XPathExpression.prototype); store(made).find = readXPath(`${text}`, resolver); return made; },
    createNSResolver(node) { return node; },
    evaluate(text, node, resolver = null, type = 0) { return xpathWays.createExpression(text, resolver).evaluate(node, type); },
};
class XPathEvaluator {}
show(XPathEvaluator.prototype, xpathWays);
show(Document.prototype, xpathWays);
share({ XPathResult, XPathExpression, XPathEvaluator });
