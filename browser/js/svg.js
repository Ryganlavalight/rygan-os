// Drawings: what scripts can ask their parts, and the numbers behind their attributes, like circle.r.baseVal.value.
const svgUnits = ['', '', '%', 'em', 'ex', 'px', 'cm', 'mm', 'in', 'pt', 'pc'], svgSizes = { cm: 96 / 2.54, mm: 96 / 25.4, in: 96, pt: 96 / 72, pc: 16 };
const saidIn = data => data.element ? getAttribute(data.element, data.name) ?? data.usual : data.text;
const sayIn = (data, text) => data.element ? setAttribute(data.element, data.name, text) : data.text = text;
const paddingOf = (element, side) => parseFloat(native.look(element, '', `padding-${side}`)) || 0;
const pageOf = element => {      // how wide and high the drawing around it is, in its own numbers
    const svg = parentOf(element)?.closest?.('svg') ?? element, view = svg !== element || getAttribute(svg, 'viewBox') === null ? readNumbers(getAttribute(svg, 'viewBox')) : [];
    return view.length === 4 ? view.slice(2) : [svg.clientWidth - paddingOf(svg, 'left') - paddingOf(svg, 'right'), svg.clientHeight - paddingOf(svg, 'top') - paddingOf(svg, 'bottom')];
};
const readNumbers = text => (`${text ?? ''}`.match(/[-+]?(\d*\.\d+|\d+\.?)(e[-+]?\d+)?/gi) ?? []).map(Number);

function unitOf(length) {        // how much one of its unit is
    const { element, name } = store(length), unit = svgUnits[length.unitType];
    if (unit === '%') {
        const [w, h] = element ? pageOf(element) : [0, 0];
        return (/^(x|width|cx|rx|x1|x2|fx|dx|refX|markerWidth)$/.test(name) ? w : /^(y|height|cy|ry|y1|y2|fy|dy|refY|markerHeight)$/.test(name) ? h : Math.hypot(w, h) / Math.SQRT2) / 100;
    }
    return unit === 'em' || unit === 'ex' ? (element ? parseFloat(native.look(element, '', 'font-size')) || 16 : 16) / (unit === 'ex' ? 2 : 1) : svgSizes[unit] ?? 1;
}
class SVGLength {
    constructor() { illegal(); }
    get valueAsString() { return saidIn(store(this)); }
    set valueAsString(text) { sayIn(store(this), `${text}`); }
    get valueInSpecifiedUnits() { return parseFloat(this.valueAsString) || 0; }
    set valueInSpecifiedUnits(number) { this.valueAsString = number + svgUnits[this.unitType]; }
    get unitType() { return Math.max(1, svgUnits.indexOf(/[a-z%]*$/i.exec(this.valueAsString)[0])); }
    get value() { return this.valueInSpecifiedUnits * unitOf(this); }
    set value(number) { this.valueInSpecifiedUnits = number / unitOf(this); }
    newValueSpecifiedUnits(type, number) { this.valueAsString = number + svgUnits[type]; }
    convertToSpecifiedUnits(type) {
        const { value } = this;
        this.newValueSpecifiedUnits(type, 1);
        this.value = value;
    }
}
named(SVGLength, 'UNKNOWN NUMBER PERCENTAGE EMS EXS PX CM MM IN PT PC'.replace(/\w+/g, 'SVG_LENGTHTYPE_$&'));

// Lists in an attribute, like "10,20 30,40". Reading one gives objects, and changing these writes it again.
class SVGList {
    constructor() { illegal(); }
    get numberOfItems() { return itemsInSVG(this).length; }
    get length() { return itemsInSVG(this).length; }
    getItem(index) { return itemsInSVG(this)[index] ?? fail('IndexSizeError', `The index provided (${index}) is greater than or equal to the maximum bound (${this.length}).`); }
    clear() { itemsInSVG(this).length = 0; writeSVG(this); }
    initialize(item) { this.clear(); return this.appendItem(item); }
    appendItem(item) { return this.insertItemBefore(item, this.length); }
    insertItemBefore(item, index) { itemsInSVG(this).splice(index, 0, item); return itemWritten(this, item); }
    replaceItem(item, index) { this.getItem(index); itemsInSVG(this)[index] = item; return itemWritten(this, item); }
    removeItem(index) { const item = this.getItem(index); itemsInSVG(this).splice(index, 1); writeSVG(this); return item; }
    [Symbol.iterator]() { return itemsInSVG(this)[Symbol.iterator](); }
}
function itemsInSVG(list) {
    const data = store(list), text = saidIn(data);
    if (data.known !== text) {
        data.known = text;
        data.items = data.read(text);
        for (const item of data.items)
            store(item).list = list;
    }
    return data.items;
}
function writeSVG(list) {
    const data = store(list), text = data.items.map(data.write).join(' ');
    sayIn(data, text);
    data.known = text;
}
const itemWritten = (list, item) => { store(item).list = list; writeSVG(list); return item; };
class SVGTransformList extends SVGList {
    consolidate() {
        const all = itemsInSVG(this);
        return all.length ? this.initialize(this.createSVGTransformFromMatrix(all.reduce((matrix, one) => matrix.multiply(one.matrix), new DOMMatrix()))) : null;
    }
    createSVGTransformFromMatrix(matrix) { return transformOf(1, 0, matrix); }
}
class SVGPointList extends SVGList {}
class SVGNumberList extends SVGList {}
class SVGLengthList extends SVGList {}
class SVGStringList extends SVGList {}
class SVGNumber { constructor() { illegal(); } get value() { return store(this).value; } set value(value) { store(this).value = +value; const { list } = store(this); if (list) writeSVG(list); } }
class SVGTransform {
    constructor() { illegal(); }
    get type() { return store(this).type; }
    get angle() { return store(this).angle; }
    get matrix() { return DOMMatrix.fromMatrix(store(this).matrix); }
    setMatrix(matrix) { changeTransform(this, 1, 0, matrix); }
    setTranslate(x, y) { changeTransform(this, 2, 0, { e: +x, f: +y }); }
    setScale(x, y) { changeTransform(this, 3, 0, { a: +x, d: +y }); }
    setRotate(angle, x, y) { changeTransform(this, 4, +angle, new DOMMatrix().translate(+x || 0, +y || 0).rotate(+angle).translate(-x || 0, -y || 0), [+x || 0, +y || 0]); }
    setSkewX(angle) { changeTransform(this, 5, +angle, { c: Math.tan(angle * Math.PI / 180) }); }
    setSkewY(angle) { changeTransform(this, 6, +angle, { b: Math.tan(angle * Math.PI / 180) }); }
}
named(SVGTransform, 'UNKNOWN MATRIX TRANSLATE SCALE ROTATE SKEWX SKEWY'.replace(/\w+/g, 'SVG_TRANSFORM_$&'));
function changeTransform(one, type, angle, matrix, around = [0, 0]) {
    assign(store(one), { type, angle, matrix: DOMMatrix.fromMatrix(matrix), around });
    if (store(one).list)
        writeSVG(store(one).list);
}
const transformOf = (type, angle, matrix, around) => { const made = create(SVGTransform.prototype); assign(store(made), { type, angle, matrix: DOMMatrix.fromMatrix(matrix), around }); return made; };
const writeTransform = one => {
    const { type, angle, matrix: { a, b, c, d, e, f }, around: [x, y] = [0, 0] } = store(one);
    return type === 2 ? `translate(${e} ${f})` : type === 3 ? `scale(${a} ${d})` : type === 4 ? `rotate(${angle}${x || y ? ` ${x} ${y}` : ''})` : type === 5 ? `skewX(${angle})` : type === 6 ? `skewY(${angle})` : `matrix(${a} ${b} ${c} ${d} ${e} ${f})`;
};
const readTransforms = text => [...`${text ?? ''}`.matchAll(/(\w+)\s*\(([^)]*)\)/g)].map(([, name, values]) => {
    const n = readNumbers(values), made = transformOf(1, 0, {});
    if (name === 'matrix')
        made.setMatrix({ a: n[0], b: n[1], c: n[2], d: n[3], e: n[4], f: n[5] });
    else if (name === 'translate')
        made.setTranslate(n[0], n[1] ?? 0);
    else if (name === 'scale')
        made.setScale(n[0], n[1] ?? n[0]);
    else if (name === 'rotate')
        made.setRotate(n[0], n[1] ?? 0, n[2] ?? 0);
    else if (name === 'skewX' || name === 'skewY')
        made[name === 'skewX' ? 'setSkewX' : 'setSkewY'](n[0]);
    return made;
});
class SVGPreserveAspectRatio {
    get align() { const text = getAttribute(store(this).element, 'preserveAspectRatio') ?? '', at = ['xMinYMin', 'xMidYMin', 'xMaxYMin', 'xMinYMid', 'xMidYMid', 'xMaxYMid', 'xMinYMax', 'xMidYMax', 'xMaxYMax'].findIndex(one => text.includes(one)); return text.includes('none') ? 1 : at < 0 ? 6 : at + 2; }
    get meetOrSlice() { return (getAttribute(store(this).element, 'preserveAspectRatio') ?? '').includes('slice') ? 2 : 1; }
}

// What stands behind an attribute: element.x is a pair of baseVal and animVal. Nothing is animated, so they're the same.
const animated = {}, svgKinds = {}, svgClasses = {};
for (const name of ['Length', 'LengthList', 'Number', 'NumberList', 'Integer', 'Boolean', 'Enumeration', 'Rect', 'String', 'TransformList', 'PreserveAspectRatio', 'Angle'])
    svgClasses[`SVGAnimated${name}`] = animated[name] = { [`SVGAnimated${name}`]: class {
        constructor() { illegal(); }
        get baseVal() { return store(this).get(); }
        set baseVal(value) { store(this).set?.(value); }
        get animVal() { return store(this).get(); }
    } }[`SVGAnimated${name}`];
const listIn = (kind, read, write) => (element, name) => {
    const list = create(kind.prototype);
    assign(store(list), { element, name, usual: '', read, write });
    return { get: () => list };
};
const behind = {
    Length(element, name) {
        const length = create(SVGLength.prototype);
        assign(store(length), { element, name, usual: /^(width|height)$/.test(name) && element.localName === 'svg' ? '100%' : '0' });
        return { get: () => length };
    },
    Number: (element, name) => ({ get: () => +(getAttribute(element, name) ?? 0) || 0, set: value => setAttribute(element, name, `${value}`) }),
    String: (element, name) => ({ get: () => getAttribute(element, name) ?? (name === 'href' ? getAttribute(element, 'xlink:href') : null) ?? '', set: value => setAttribute(element, name, `${value}`) }),
    Rect: (element, name) => ({ get() {
        const [x = 0, y = 0, width = 0, height = 0] = readNumbers(getAttribute(element, name)), rect = {};
        const values = { x, y, width, height };
        for (const side in values)
            defineProperty(rect, side, { get: () => values[side], set(value) { values[side] = +value; setAttribute(element, name, Object.values(values).join(' ')); }, enumerable: true });
        return Object.setPrototypeOf(rect, DOMRect.prototype);
    } }),
    TransformList: listIn(SVGTransformList, readTransforms, writeTransform),
    LengthList: listIn(SVGLengthList, text => `${text}`.split(/[\s,]+/).filter(Boolean).map(text => lengthFrom(text)), one => one.valueAsString),
    PreserveAspectRatio(element) { const made = create(SVGPreserveAspectRatio.prototype); store(made).element = element; return { get: () => made }; },
};
const lengthFrom = text => { const made = create(SVGLength.prototype); store(made).text = text; return made; };
const pointsIn = listIn(SVGPointList, text => { const all = readNumbers(text), points = []; for (let i = 0; i + 1 < all.length; i += 2) points.push(new DOMPoint(all[i], all[i + 1])); return points; }, point => `${point.x},${point.y}`);
function putAnimated(proto, kind, names) {
    for (const one of names.split(' ')) {
        const [property, name = property] = one.split('='), key = `svg ${property}`;
        defineProperty(proto, property, { get() {
            const data = store(this);
            if (!data[key]) {
                data[key] = create(animated[kind].prototype);
                assign(store(data[key]), behind[kind](this, name));
            }
            return data[key];
        }, enumerable: true, configurable: true });
    }
}

// Each kind: what it's a kind of, its tag, and its sizes.
for (const line of `SVGGraphicsElement SVGElement
SVGGeometryElement SVGGraphicsElement
SVGTextContentElement SVGGraphicsElement
SVGTextPositioningElement SVGTextContentElement
SVGGradientElement SVGElement
SVGAnimationElement SVGElement
SVGComponentTransferFunctionElement SVGElement
SVGSVGElement SVGGraphicsElement svg x y width height
SVGGElement SVGGraphicsElement g
SVGDefsElement SVGGraphicsElement defs
SVGSymbolElement SVGGraphicsElement symbol
SVGUseElement SVGGraphicsElement use x y width height
SVGImageElement SVGGraphicsElement image x y width height
SVGSwitchElement SVGGraphicsElement switch
SVGAElement SVGGraphicsElement a
SVGForeignObjectElement SVGGraphicsElement foreignobject x y width height
SVGTextElement SVGTextPositioningElement text
SVGTSpanElement SVGTextPositioningElement tspan
SVGTextPathElement SVGTextContentElement textpath startOffset
SVGPathElement SVGGeometryElement path
SVGRectElement SVGGeometryElement rect x y width height rx ry
SVGCircleElement SVGGeometryElement circle cx cy r
SVGEllipseElement SVGGeometryElement ellipse cx cy rx ry
SVGLineElement SVGGeometryElement line x1 y1 x2 y2
SVGPolylineElement SVGGeometryElement polyline
SVGPolygonElement SVGGeometryElement polygon
SVGLinearGradientElement SVGGradientElement lineargradient x1 y1 x2 y2
SVGRadialGradientElement SVGGradientElement radialgradient cx cy r fx fy
SVGStopElement SVGElement stop
SVGClipPathElement SVGElement clippath
SVGMaskElement SVGElement mask x y width height
SVGPatternElement SVGElement pattern x y width height
SVGMarkerElement SVGElement marker refX refY markerWidth markerHeight
SVGFilterElement SVGElement filter x y width height
SVGStyleElement SVGElement style
SVGScriptElement SVGElement script
SVGTitleElement SVGElement title
SVGDescElement SVGElement desc
SVGMetadataElement SVGElement metadata
SVGViewElement SVGElement view
SVGMPathElement SVGElement mpath
SVGAnimateElement SVGAnimationElement animate
SVGAnimateMotionElement SVGAnimationElement animatemotion
SVGAnimateTransformElement SVGAnimationElement animatetransform
SVGSetElement SVGAnimationElement set`.split('\n')) {
    const [name, above, tag, ...sizes] = line.split(' '), from = svgKinds[above] ?? SVGElement;
    svgKinds[name] = { [name]: class extends from {} }[name];
    if (sizes.length)
        putAnimated(svgKinds[name].prototype, 'Length', sizes.join(' '));
    if (tag)
        native.looks('svg', tag, svgKinds[name].prototype);
}
for (const name of 'Blend ColorMatrix ComponentTransfer Composite ConvolveMatrix DiffuseLighting DisplacementMap DistantLight DropShadow Flood FuncA FuncB FuncG FuncR GaussianBlur Image Merge MergeNode Morphology Offset PointLight SpecularLighting SpotLight Tile Turbulence'.split(' '))
    svgKinds[`SVGFE${name}Element`] = { [name]: class extends SVGElement {} }[name];
const { SVGGraphicsElement, SVGGeometryElement, SVGSVGElement, SVGTextContentElement } = svgKinds;
putAnimated(SVGGraphicsElement.prototype, 'TransformList', 'transform');
putAnimated(SVGElement.prototype, 'String', 'className=class');
putAnimated(svgKinds.SVGGradientElement.prototype, 'TransformList', 'gradientTransform');
putAnimated(svgKinds.SVGPatternElement.prototype, 'TransformList', 'patternTransform');
putAnimated(svgKinds.SVGTextPositioningElement.prototype, 'LengthList', 'x y dx dy');
for (const name of ['SVGSVGElement', 'SVGSymbolElement', 'SVGPatternElement', 'SVGMarkerElement', 'SVGViewElement']) {
    putAnimated(svgKinds[name].prototype, 'Rect', 'viewBox');
    putAnimated(svgKinds[name].prototype, 'PreserveAspectRatio', 'preserveAspectRatio');
}
for (const name of ['SVGAElement', 'SVGUseElement', 'SVGImageElement', 'SVGTextPathElement', 'SVGGradientElement', 'SVGPatternElement', 'SVGFilterElement', 'SVGScriptElement'])
    putAnimated(svgKinds[name].prototype, 'String', 'href');
putAnimated(svgKinds.SVGAElement.prototype, 'String', 'target');
putAnimated(svgKinds.SVGStopElement.prototype, 'Number', 'offset');
putAnimated(SVGGeometryElement.prototype, 'Number', 'pathLength');
for (const name of ['SVGPolylineElement', 'SVGPolygonElement'])
    for (const property of ['points', 'animatedPoints'])
        defineProperty(svgKinds[name].prototype, property, { get() { return (store(this).points ||= pointsIn(this, 'points')).get(); }, enumerable: true, configurable: true });
const matrixIn = element => { const all = native.svg(element); return all ? new DOMMatrix(all.slice(4)) : null; };
show(SVGGraphicsElement.prototype, {
    getBBox() { return new DOMRect(...native.svg(this)?.slice(0, 4) ?? []); },
    getScreenCTM() { return matrixIn(this); },
    getCTM() {                   // the same from the corner of the drawing on
        const matrix = matrixIn(this);
        let top = this;
        for (let up; (up = parentOf(top)) instanceof SVGElement;)
            top = up;
        const { left, top: y } = placeOf(top);
        return matrix && new DOMMatrix([1, 0, 0, 1, -left - top.clientLeft - paddingOf(top, 'left'), -y - top.clientTop - paddingOf(top, 'top')]).multiply(matrix);
    },
    get nearestViewportElement() { return this.ownerSVGElement; },
    get farthestViewportElement() { let svg = null; for (let up = this.ownerSVGElement; up; up = up.ownerSVGElement) svg = up; return svg; },
});
show(SVGGeometryElement.prototype, {
    getTotalLength() { return native.svgLine(this); },
    getPointAtLength(at) { return new DOMPoint(...native.svgLine(this, Math.min(+at, this.getTotalLength()))); },
    isPointInFill() { return false; },
    isPointInStroke() { return false; },
});
show(SVGTextContentElement.prototype, {
    getNumberOfChars() { return this.textContent.length; },
    getComputedTextLength() { return this.getBBox().width; },
    getSubStringLength(start, count) { return native.measure(native.look(this, '', 'font'), this.textContent.slice(start, start + count)); },
});
show(SVGSVGElement.prototype, {
    createSVGPoint() { return new DOMPoint(); }, createSVGMatrix() { return new DOMMatrix(); }, createSVGRect() { return new DOMRect(); },
    createSVGLength() { return lengthFrom('0'); }, createSVGNumber() { const made = create(SVGNumber.prototype); store(made).value = 0; return made; },
    createSVGTransform() { return transformOf(1, 0, {}); }, createSVGTransformFromMatrix(matrix) { return transformOf(1, 0, matrix); },
    getElementById(id) { return this.querySelector(`#${CSS.escape(`${id}`)}`); },
    get currentScale() { return 1; }, set currentScale(value) {}, get currentTranslate() { return new DOMPoint(); },
    pauseAnimations() {}, unpauseAnimations() {}, animationsPaused() { return false; }, getCurrentTime() { return native.clock() / 1000; }, setCurrentTime() {},
    suspendRedraw() { return 0; }, unsuspendRedraw() {}, unsuspendRedrawAll() {}, forceRedraw() {}, deselectAll() {},
});
show(svgKinds.SVGAnimationElement.prototype, { beginElement() {}, beginElementAt() {}, endElement() {}, endElementAt() {}, getStartTime() { return 0; }, getCurrentTime() { return 0; }, getSimpleDuration() { return 0; }, get targetElement() { return parentOf(this); } });
share({ ...svgKinds, ...svgClasses, SVGLength, SVGTransformList, SVGPointList, SVGNumberList, SVGLengthList, SVGStringList, SVGNumber, SVGTransform, SVGPreserveAspectRatio, SVGPoint: DOMPoint, SVGMatrix: DOMMatrix, SVGRect: DOMRect });
