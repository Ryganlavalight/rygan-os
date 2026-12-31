
// Sizes and places, scrolling, and those who want to know when something comes into view.
class DOMRectReadOnly {
    constructor(x = 0, y = 0, width = 0, height = 0) { assign(store(this), { x: +x, y: +y, width: +width, height: +height }); }
    static fromRect({ x, y, width, height } = {}) { return new this(x, y, width, height); }
    get x() { return store(this).x; }
    get y() { return store(this).y; }
    get width() { return store(this).width; }
    get height() { return store(this).height; }
    get left() { return Math.min(this.x, this.x + this.width); }
    get top() { return Math.min(this.y, this.y + this.height); }
    get right() { return Math.max(this.x, this.x + this.width); }
    get bottom() { return Math.max(this.y, this.y + this.height); }
    toJSON() {
        const { x, y, width, height, top, right, bottom, left } = this;
        return { x, y, width, height, top, right, bottom, left };
    }
}
class DOMRect extends DOMRectReadOnly {}
class DOMPointReadOnly {
    constructor(x = 0, y = 0, z = 0, w = 1) { assign(store(this), { x: +x, y: +y, z: +z, w: +w }); }
    static fromPoint({ x, y, z, w } = {}) { return new this(x, y, z, w); }
    matrixTransform(matrix) { return DOMMatrix.fromMatrix(matrix).transformPoint(this); }
    toJSON() { return { x: this.x, y: this.y, z: this.z, w: this.w }; }
}
class DOMPoint extends DOMPointReadOnly {}
const writable = (proto, names, canWrite) => {
    for (const name of names)
        defineProperty(proto, name, { get() { return store(this)[name]; }, set: canWrite ? function (value) { store(this)[name] = +value; } : undefined, enumerable: true, configurable: true });
};
writable(DOMRect.prototype, ['x', 'y', 'width', 'height'], true);
writable(DOMPointReadOnly.prototype, ['x', 'y', 'z', 'w'], false);
writable(DOMPoint.prototype, ['x', 'y', 'z', 'w'], true);
class DOMRectList {
    constructor() { illegal(); }
    item(index) { return this[index] ?? null; }
}
defineProperty(DOMRectList.prototype, Symbol.iterator, { value: listValues, writable: true, configurable: true });

// Moving, turning and resizing. shortcut: only on the screen, not into the depth, make it 4 x 4 when RYGAN can show that.
const flat = ['a', 'b', 'c', 'd', 'e', 'f'];
function readMatrix(text) {
    const matrix = new DOMMatrix();
    for (const [, name, values] of `${text}`.matchAll(/([\w]+)\(([^)]*)\)/g)) {
        const n = values.split(/[\s,]+/).filter(Boolean).map(value => {
            const number = parseFloat(value);
            return value.endsWith('rad') ? number * 180 / Math.PI : value.endsWith('turn') ? number * 360 : number;
        });
        if (name === 'matrix')
            flat.forEach((part, i) => { store(matrix)[part] = n[i]; });
        else if (name === 'matrix3d')
            [0, 1, 4, 5, 12, 13].forEach((at, i) => { store(matrix)[flat[i]] = n[at]; });
        else if (name.startsWith('translate'))
            matrix.translateSelf(...name === 'translateY' ? [0, n[0]] : name === 'translateZ' ? [] : n);
        else if (name.startsWith('scale'))
            matrix.scaleSelf(...name === 'scaleY' ? [1, n[0]] : name === 'scaleX' ? [n[0], 1] : [n[0], n[1] ?? n[0]]);
        else if (name === 'rotate' || name === 'rotateZ')
            matrix.rotateSelf(n[0]);
        else if (name.startsWith('skew'))
            matrix.multiplySelf(new DOMMatrix([1, name === 'skewY' ? Math.tan(n[0] * Math.PI / 180) : 0, name === 'skewX' ? Math.tan(n[0] * Math.PI / 180) : 0, 1, 0, 0]));
    }
    return matrix;
}
class DOMMatrixReadOnly {
    constructor(init) {
        const data = assign(store(this), { a: 1, b: 0, c: 0, d: 1, e: 0, f: 0 });
        if (typeof init === 'string')
            assign(data, store(readMatrix(init)));
        else if (init !== undefined && init !== null)
            (init.length === 16 ? [0, 1, 4, 5, 12, 13].map(i => init[i]) : [...init]).forEach((value, i) => { data[flat[i]] = +value; });
    }
    static fromMatrix(m = {}) { return new this([m.a ?? m.m11 ?? 1, m.b ?? m.m12 ?? 0, m.c ?? m.m21 ?? 0, m.d ?? m.m22 ?? 1, m.e ?? m.m41 ?? 0, m.f ?? m.m42 ?? 0]); }
    static fromFloat32Array(numbers) { return new this(numbers); }
    static fromFloat64Array(numbers) { return new this(numbers); }
    get is2D() { return true; }
    get isIdentity() { return flat.every(part => this[part] === (part === 'a' || part === 'd' ? 1 : 0)); }
    multiply(other) { return DOMMatrix.fromMatrix(this).multiplySelf(other); }
    translate(x, y) { return DOMMatrix.fromMatrix(this).translateSelf(x, y); }
    scale(x, y) { return DOMMatrix.fromMatrix(this).scaleSelf(x, y); }
    scaleNonUniform(x, y = 1) { return DOMMatrix.fromMatrix(this).scaleSelf(x, y); }
    skewX(angle) { return this.multiply({ c: Math.tan(angle * Math.PI / 180) }); }
    skewY(angle) { return this.multiply({ b: Math.tan(angle * Math.PI / 180) }); }
    rotate(angle) { return DOMMatrix.fromMatrix(this).rotateSelf(angle); }
    inverse() { return DOMMatrix.fromMatrix(this).invertSelf(); }
    flipX() { return this.multiply(new DOMMatrix([-1, 0, 0, 1, 0, 0])); }
    flipY() { return this.multiply(new DOMMatrix([1, 0, 0, -1, 0, 0])); }
    transformPoint({ x = 0, y = 0, z = 0, w = 1 } = {}) { return new DOMPoint(this.a * x + this.c * y + this.e * w, this.b * x + this.d * y + this.f * w, z, w); }
    toFloat32Array() { return new Float32Array(whole(this)); }
    toFloat64Array() { return new Float64Array(whole(this)); }
    toJSON() { return Object.fromEntries(flat.map(part => [part, this[part]])); }
    toString() { return `matrix(${flat.map(part => this[part]).join(', ')})`; }
}
const whole = m => [m.a, m.b, 0, 0, m.c, m.d, 0, 0, 0, 0, 1, 0, m.e, m.f, 0, 1];
class DOMMatrix extends DOMMatrixReadOnly {
    multiplySelf(other = {}) {
        const { a, b, c, d, e, f } = this, o = DOMMatrixReadOnly.fromMatrix(other);
        assign(store(this), { a: a * o.a + c * o.b, b: b * o.a + d * o.b, c: a * o.c + c * o.d, d: b * o.c + d * o.d, e: a * o.e + c * o.f + e, f: b * o.e + d * o.f + f });
        return this;
    }
    preMultiplySelf(other = {}) { return assign(store(this), store(DOMMatrix.fromMatrix(other).multiplySelf(this))), this; }
    translateSelf(x = 0, y = 0) { return this.multiplySelf({ e: x, f: y }); }
    scaleSelf(x = 1, y = x) { return this.multiplySelf({ a: x, d: y }); }
    rotateSelf(angle = 0) {
        const turn = angle * Math.PI / 180;
        return this.multiplySelf({ a: Math.cos(turn), b: Math.sin(turn), c: -Math.sin(turn), d: Math.cos(turn) });
    }
    invertSelf() {
        const { a, b, c, d, e, f } = this, size = a * d - b * c;
        assign(store(this), { a: d / size, b: -b / size, c: -c / size, d: a / size, e: (c * f - d * e) / size, f: (b * e - a * f) / size });
        return this;
    }
    setMatrixValue(text) { return assign(store(this), store(readMatrix(text))), this; }
}
const wholeNames = { m11: 'a', m12: 'b', m21: 'c', m22: 'd', m41: 'e', m42: 'f' };
for (const [kind, canWrite] of [[DOMMatrixReadOnly, false], [DOMMatrix, true]]) {
    writable(kind.prototype, flat, canWrite);
    for (const name in wholeNames)
        defineProperty(kind.prototype, name, Object.getOwnPropertyDescriptor(kind.prototype, wholeNames[name]));
}
for (const name of ['m13', 'm14', 'm23', 'm24', 'm31', 'm32', 'm33', 'm34', 'm43', 'm44'])
    defineProperty(DOMMatrixReadOnly.prototype, name, { value: name === 'm33' || name === 'm44' ? 1 : 0, enumerable: true });
share({ DOMRectReadOnly, DOMRect, DOMPointReadOnly, DOMPoint, DOMRectList, DOMMatrixReadOnly, DOMMatrix });
defineProperty(window, 'WebKitCSSMatrix', { value: DOMMatrix, writable: true, configurable: true });

const { isShown } = native;
const placeOf = node => nodeKind(node) === 1 ? new DOMRect(...native.place(node) ?? []) : new DOMRect();
const linesOf = (node, from, to) => {
    const numbers = from === undefined ? native.rectangles(node) : native.rectangles(node, from, to), all = [];
    for (let i = 0; i < numbers.length; i += 4)
        all.push(new DOMRect(numbers[i], numbers[i + 1], numbers[i + 2], numbers[i + 3]));
    return all;
};
const wantsPlace = (args, x, y) => {  // scrollTo(10, 20), or scrollTo({ left: 10, top: 20 })
    const [first, second] = args;
    if (args.length > 1)
        return [+first, +second];
    return isObject(first) ? [first.left === undefined ? x : +first.left, first.top === undefined ? y : +first.top] : [x, y];
};
const scrollWays = { start: 0, center: 1, end: 2, nearest: 3 };
show(Element.prototype, {
    getBoundingClientRect() { return placeOf(this); },
    getClientRects() {
        const all = linesOf(this);
        return listOf(DOMRectList.prototype, () => all);
    },
    checkVisibility() { return isShown(this) && window.getComputedStyle(this).visibility === 'visible'; },
    scrollTo(...args) { [this.scrollLeft, this.scrollTop] = wantsPlace(args, this.scrollLeft, this.scrollTop); },
    scroll(...args) { this.scrollTo(...args); },
    scrollBy(...args) {
        const [x, y] = wantsPlace(args, 0, 0);
        this.scrollTo(this.scrollLeft + x, this.scrollTop + y);
    },
    scrollIntoView(how = true) {
        const wants = isObject(how) ? how : { block: how === false ? 'end' : 'start', inline: 'nearest' };
        native.showPart(this, scrollWays[wants.block ?? 'start'] ?? 0, scrollWays[wants.inline ?? 'nearest'] ?? 3);
    },
    scrollIntoViewIfNeeded(isCentered = true) { native.showPart(this, isCentered ? 4 : 3, isCentered ? 4 : 3); },
    requestFullscreen() { return Promise.reject(new TypeError('Fullscreen request denied')); },
    requestPointerLock() {},
});
show(Document.prototype, {
    elementFromPoint(x, y) {
        need(arguments.length, 2, 'elementFromPoint');
        return native.seenFrom(native.at(x, y), this);
    },
    elementsFromPoint(x, y) {
        need(arguments.length, 2, 'elementsFromPoint');
        const all = seenAt(this, x, y);
        if (all.length && !all.includes(document.documentElement))  // it's behind everything, even where it paints nothing
            all.push(document.documentElement);
        return all;
    },
    caretRangeFromPoint(x, y) {
        const range = this.createRange(), node = this.elementFromPoint(x, y);
        if (node)
            range.setStart(node, 0);
        return range;
    },
});
show(window, {
    scrollTo(...args) { native.scroll(...wantsPlace(args, window.scrollX, window.scrollY)); },
    scroll(...args) { window.scrollTo(...args); },
    scrollBy(...args) {
        const [x, y] = wantsPlace(args, 0, 0);
        native.scroll(window.scrollX + x, window.scrollY + y);
    },
    get scrollX() { return native.window()[2]; }, get scrollY() { return native.window()[3]; },
    get pageXOffset() { return native.window()[2]; }, get pageYOffset() { return native.window()[3]; },
    get innerWidth() { return native.window()[0]; }, get innerHeight() { return native.window()[1]; },
    get outerWidth() { return native.window()[0]; }, get outerHeight() { return native.window()[1]; },
    get screenX() { return 0; }, get screenY() { return 0; }, get screenLeft() { return 0; }, get screenTop() { return 0; },
    get devicePixelRatio() { return 1; },
});
class VisualViewport extends EventTarget {
    constructor() { super(); illegal(); }
    get width() { return window.innerWidth; }
    get height() { return window.innerHeight; }
    get offsetLeft() { return 0; }
    get offsetTop() { return 0; }
    get pageLeft() { return window.scrollX; }
    get pageTop() { return window.scrollY; }
    get scale() { return 1; }
}
class Screen extends EventTarget {
    constructor() { super(); illegal(); }
    get width() { return native.window()[0]; }
    get height() { return native.window()[1]; }
    get availWidth() { return this.width; }
    get availHeight() { return this.height; }
    get availLeft() { return 0; }
    get availTop() { return 0; }
    get colorDepth() { return 24; }
    get pixelDepth() { return 24; }
    get isExtended() { return false; }
    get orientation() { return orientation; }
}
class ScreenOrientation extends EventTarget {
    constructor() { super(); illegal(); }
    get type() { return 'landscape-primary'; }
    get angle() { return 0; }
    lock() { return Promise.reject(new DOMException('This device has no other orientation.', 'NotSupportedError')); }
    unlock() {}
}
giveHandlers(VisualViewport.prototype, ['resize', 'scroll', 'scrollend']);
giveHandlers(ScreenOrientation.prototype, ['change']);
const orientation = create(ScreenOrientation.prototype), screenObject = create(Screen.prototype), viewport = create(VisualViewport.prototype);
share({ VisualViewport, Screen, ScreenOrientation });
show(window, { get visualViewport() { return viewport; }, get screen() { return screenObject; } });

// Observers look at the page whenever it has been painted anew.
const observers = new Set();
class Observer {                 // what both kinds have in common. Each target has { node, before }
    constructor(callback) {
        if (typeof callback !== 'function')
            throw new TypeError('parameter 1 is not of type \'Function\'.');
        assign(store(this), { callback, targets: [], entries: [] });
    }
    observe(node, options) {
        if (nodeKind(node) !== 1)
            throw new TypeError("parameter 1 is not of type 'Element'.");
        const { targets } = store(this);
        const old = targets.find(target => target.node === node);
        if (old)
            targets.splice(targets.indexOf(old), 1);
        targets.push({ node, options, before: undefined });
        observers.add(this);
        native.wantsLook();
    }
    unobserve(node) { store(this).targets = store(this).targets.filter(target => target.node !== node); }
    disconnect() {
        assign(store(this), { targets: [], entries: [] });
        observers.delete(this);
    }
}
class ResizeObserverEntry {}
class ResizeObserverSize {}
class ResizeObserver extends Observer {}
const sizeIn = (node, box) => {  // [across, up]
    const place = native.place(node);
    if (!place || native.isOnLine(node))
        return [0, 0];
    if (box === 'border-box')
        return [node.offsetWidth, node.offsetHeight].map((size, i) => Math.abs(size - place[i + 2]) < 1 ? place[i + 2] : size);
    const style = side => parseFloat(native.look(node, '', side)) || 0;
    if (node instanceof SVGElement)
        return [place[2], place[3]];
    return [place[2] - style('padding-left') - style('padding-right') - style('border-left-width') - style('border-right-width'),
            place[3] - style('padding-top') - style('padding-bottom') - style('border-top-width') - style('border-bottom-width')].map(size => Math.max(0, size));
};
function lookAtSizes(observer) {
    const { targets, callback } = store(observer), entries = [];
    for (const target of targets) {
        const size = sizeIn(target.node, target.options?.box);
        if (target.before ? target.before[0] === size[0] && target.before[1] === size[1] : !size[0] && !size[1] && target.before === undefined && !target.node.isConnected)
            continue;
        target.before = size;
        const content = target.options?.box === 'border-box' ? sizeIn(target.node) : size, outer = sizeIn(target.node, 'border-box');
        const as = ([inlineSize, blockSize]) => [assign(create(ResizeObserverSize.prototype), { inlineSize, blockSize })];
        const at = side => target.node instanceof SVGElement ? 0 : parseFloat(native.look(target.node, '', side)) || 0;
        entries.push(assign(create(ResizeObserverEntry.prototype), { target: target.node, contentRect: new DOMRectReadOnly(at('padding-left'), at('padding-top'), ...content),
            contentBoxSize: as(content), borderBoxSize: as(outer), devicePixelContentBoxSize: as(content) }));
    }
    if (entries.length)
        call(callback, observer, [entries, observer]);
    return entries.length;
}

class IntersectionObserverEntry {}
for (const name of ['time', 'target', 'rootBounds', 'boundingClientRect', 'intersectionRect', 'isIntersecting', 'intersectionRatio'])
    defineProperty(IntersectionObserverEntry.prototype, name, { get() { return store(this)[name]; }, enumerable: true, configurable: true });
class IntersectionObserver extends Observer {
    constructor(callback, { root = null, rootMargin = '0px', threshold = 0, scrollMargin = '0px' } = {}) {
        super(callback);
        const margins = `${rootMargin}`.trim().split(/\s+/).filter(Boolean), limits = (typeof threshold === 'object' ? [...threshold] : [threshold]).map(Number).sort((a, b) => a - b);
        if (margins.some(one => !/^[-+]?(\d+(\.\d*)?|\.\d+)(px|%)$/.test(one) && one !== '0'))
            fail('SyntaxError', "Failed to construct 'IntersectionObserver': rootMargin must be specified in pixels or percent.");
        if (limits.some(limit => !(limit >= 0 && limit <= 1)))
            throw new RangeError("Failed to construct 'IntersectionObserver': Threshold values must be numbers between 0 and 1");
        assign(store(this), { root, margins: spread(margins.length ? margins : ['0px'], 4), thresholds: freeze(limits.length ? limits : [0]) });
    }
    get root() { return store(this).root; }
    get rootMargin() { return store(this).margins.join(' '); }
    get scrollMargin() { return '0px 0px 0px 0px'; }
    get thresholds() { return store(this).thresholds; }
    get delay() { return 0; }
    get trackVisibility() { return false; }
    takeRecords() { return store(this).entries.splice(0); }
}
function lookAtView(observer) {
    const { targets, root, margins, thresholds, callback } = store(observer), entries = [], isWindow = !root || nodeKind(root) === 9;
    const inside = isWindow ? new DOMRect(0, 0, window.innerWidth, window.innerHeight) : placeOf(root);
    const by = (margin, size) => margin.endsWith('%') ? parseFloat(margin) * size / 100 : parseFloat(margin);
    const [top, right, bottom, left] = [by(margins[0], inside.height), by(margins[1], inside.width), by(margins[2], inside.height), by(margins[3], inside.width)];
    const bounds = new DOMRectReadOnly(inside.x - left, inside.y - top, inside.width + left + right, inside.height + top + bottom);
    for (const target of targets) {
        const place = native.place(target.node), box = new DOMRectReadOnly(...place ?? []);
        const seen = place && target.node.isConnected && (isWindow || root.contains(native.seenFrom(target.node, root))) ? native.visible(target.node, isWindow ? null : root, bounds.left, bounds.top, bounds.right, bounds.bottom) : undefined;
        const isIntersecting = !!seen, area = box.width * box.height, ratio = !seen ? 0 : area ? Math.min(1, seen[2] * seen[3] / area) : 1;
        const step = isIntersecting ? thresholds.filter(limit => limit <= ratio + 1e-6).length + 1 : 0;
        const passed = isIntersecting && ratio + 1e-6 < thresholds[0] ? false : isIntersecting;
        if (step === target.before)
            continue;
        target.before = step;
        const entry = create(IntersectionObserverEntry.prototype);
        assign(store(entry), { time: native.clock(), target: target.node, rootBounds: bounds, boundingClientRect: box, intersectionRect: new DOMRectReadOnly(...seen ?? []), isIntersecting: passed, intersectionRatio: ratio });
        entries.push(entry);
    }
    if (entries.length)
        call(callback, observer, [entries, observer]);
}
share({ ResizeObserver, ResizeObserverEntry, ResizeObserverSize, IntersectionObserver, IntersectionObserverEntry });

function look() {                // after everything has a new place, or was scrolled. Returns whether someone waits for the next time
    for (let i = 0, has = 1; has && i < 10; i++) {   // an observer can change sizes itself
        has = 0;
        for (const observer of [...observers])
            if (observer instanceof ResizeObserver)
                has += lookAtSizes(observer);
    }
    for (const observer of [...observers])
        if (observer instanceof IntersectionObserver)
            lookAtView(observer);
    return tellFonts() || observers.size > 0;
}
