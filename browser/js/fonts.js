// The fonts of a page: those of its style sheets, and those that scripts bring.
const faceStates = ['unloaded', 'loading', 'loaded', 'error'];  // native.face() returns the number of one
const faceValues = { style: ['font-style', 'normal'], weight: ['font-weight', 'normal'], stretch: ['font-stretch', 'normal'], unicodeRange: ['unicode-range', 'U+0-10FFFF'],
    featureSettings: ['font-feature-settings', 'normal'], variationSettings: ['font-variation-settings', 'normal'], display: ['font-display', 'auto'],
    ascentOverride: ['ascent-override', 'normal'], descentOverride: ['descent-override', 'normal'], lineGapOverride: ['line-gap-override', 'normal'], sizeAdjust: ['size-adjust', '100%'] };
const quoted = text => `"${text.replace(/["\\]/g, '\\$&').replace(/\n/g, '\\a ')}"`;
const faceFamily = name => /^-?[a-z_][\w-]*$/i.test(name) ? name : quoted(name);

let sheetFaces = new Map(), fontNews = -1, watchesFonts = false, fontsAreBusy = false, madeCount = 0;
const givenFaces = new Set(), waitingFaces = new Set();  // those that scripts gave to the page, and those that they wait for
const comeFaces = [], goneFaces = [];                    // since the page heard about it the last time

class FontFace {
    constructor(family, source, descriptors) {
        if (arguments.length < 2)
            throw new TypeError(`Failed to construct 'FontFace': 2 arguments required, but only ${arguments.length} present.`);
        const data = store(this), isMade = isBuffer(source) || isView(source);
        assign(data, { family: faceFamily(`${family}`), source: isMade ? `url(${keepBlob(blobOf(bytesIn(source).slice(), 'font/ttf'))})` : `${source}`, values: {}, state: 0 });
        for (const name in faceValues)
            data.values[name] = descriptors?.[name] === undefined ? faceValues[name][1] : `${descriptors[name]}`;
        makeFace(this);
        if (!data.number)
            data.error = `The source provided ('${data.source}') could not be parsed as a value list.`;
        if (isMade && native.face(data.number, true) === 3)
            data.error = 'Invalid font data in ArrayBuffer.';
        data.state = data.error ? 3 : isMade ? 2 : 0;
    }
    get family() { return store(this).family; }
    set family(name) {
        store(this).family = faceFamily(`${name}`);
        makeFace(this);
    }
    get status() {
        const data = store(this);
        if (data.state < 2 && (data.isAsked || !data.values || givenFaces.has(this)))
            return faceStates[data.isAsked && !native.face(data.number, false) ? 1 : native.face(data.number, false)];
        return faceStates[data.state];
    }
    get loaded() {
        const data = store(this);
        if (!data.promise) {
            data.promise = new Promise((good, bad) => assign(data, { good, bad }));
            data.promise.catch(nothing);  // it's fine if nobody waits for it
            settleFace(this);
        }
        return data.promise;
    }
    load() {
        const data = store(this);
        if (data.state < 2) {
            data.isAsked = true;
            native.face(data.number, true);
            waitingFaces.add(this);
            watchFonts();
            native.wantsLook();
        }
        return this.loaded;
    }
}
for (const name in faceValues)
    show(FontFace.prototype, { get [name]() {
        const { values, number } = store(this);
        return (name !== 'unicodeRange' && values?.[name]) || native.faceValue(number, faceValues[name][0]) || faceValues[name][1];
    },
        set [name](value) {
            const data = store(this);
            if (!data.values)    // shortcut: a script can't change those of a style sheet this way
                return;
            data.values[name] = `${value}`;
            makeFace(this);
        } });

function makeFace(font) {        // or once more, after something has changed
    const data = store(font), lines = keys(faceValues).filter(name => data.values[name] !== faceValues[name][1]).map(name => `;${faceValues[name][0]}:${data.values[name]}`);
    native.useFace(data.number, false);
    data.number = native.makeFace(`@font-face{font-family:${data.family};src:${data.source}${lines.join('')}}/*${++madeCount}*/`);
    native.useFace(data.number, givenFaces.has(font));
}

function settleFace(font) {
    const data = store(font);
    if (data.state === 2)
        data.good?.(font);
    if (data.state === 3)
        data.bad?.(data.error ? new DOMException(data.error, 'SyntaxError') : new DOMException('A network error occurred.', 'NetworkError'));
}

function setFace(font, state) {  // returns whether it's still loading
    const data = store(font);
    if (state !== data.state && data.state < 2) {
        data.state = state;
        if (state > 1) {
            (state === 2 ? comeFaces : goneFaces).push(font);
            waitingFaces.delete(font);
            settleFace(font);
        }
    }
    return state === 1;
}

function lookAtFaces() {         // whether any of them is still loading
    const now = native.faces(), all = new Map();
    let isBusy = false;
    for (let i = 0; i < now.length; i += 2) {
        let font = sheetFaces.get(now[i]);
        if (!font)
            assign(store(font = create(FontFace.prototype)), { number: now[i], state: 0, family: native.faceValue(now[i], 'font-family').replace(/^(["'])(.*)\1$/, '$2') });
        all.set(now[i], font);
        isBusy = setFace(font, now[i + 1]) || isBusy;
    }
    sheetFaces = all;
    for (const font of new Set([...givenFaces, ...waitingFaces]))
        isBusy = setFace(font, native.face(store(font).number, false)) || isBusy;
    return isBusy;
}

function watchFonts() {          // only pages that ask for it hear about them
    if (!watchesFonts) {
        lookAtFaces();
        comeFaces.length = goneFaces.length = 0;
    }
    watchesFonts = true;
    native.wantsLook();
}

function tellFonts() {           // after everything has its place. Returns whether someone wants to know about the next time, too
    if (!watchesFonts)
        return false;
    const news = native.fontNews(), data = store(fonts);
    if (news === fontNews && !waitingFaces.size && !data.isReady)
        return true;
    fontNews = news;
    const isBusy = lookAtFaces();
    if ((isBusy || comeFaces.length || goneFaces.length) && !fontsAreBusy) {
        fontsAreBusy = true;
        data.ready = data.isReady ? data.ready : undefined;  // the one before is done
        fire(fonts, 'loading', {}, window.FontFaceSetLoadEvent);
    }
    if (isBusy || document.readyState === 'loading')
        return true;
    if (fontsAreBusy) {
        const come = comeFaces.splice(0), gone = goneFaces.splice(0);
        fontsAreBusy = false;
        fire(fonts, 'loadingdone', { fontfaces: come }, window.FontFaceSetLoadEvent);
        if (gone.length)
            fire(fonts, 'loadingerror', { fontfaces: gone }, window.FontFaceSetLoadEvent);
    }
    data.isReady?.(fonts);
    data.isReady = undefined;
    return true;
}

const facesNow = () => {
    native.fontNews();           // that brings the page up to date
    lookAtFaces();
    return new Set([...sheetFaces.values(), ...givenFaces]);
};
const facesFor = (font, text) => {
    const numbers = /^\s*(inherit|initial|unset|revert|revert-layer)?\s*$/i.test(font) ? undefined : native.facesFor(`${font}`, `${text}`), all = [...facesNow()];
    return numbers?.map(number => all.find(face => store(face).number === number)).filter(face => face);
};
const isFace = font => font instanceof FontFace;

class FontFaceSet extends EventTarget {
    constructor() { super(); illegal(); }
    get ready() {
        watchFonts();
        return store(this).ready ??= new Promise(good => { store(this).isReady = good; });
    }
    get status() { return fontsAreBusy || lookAtFaces() ? 'loading' : 'loaded'; }
    get size() { return facesNow().size; }
    async load(font, text = ' ') {
        const faces = facesFor(font, text);
        if (!faces)
            fail('SyntaxError', `Could not resolve '${font}' as a font.`);
        return Promise.all(faces.map(face => face.load()));
    }
    check(font, text = ' ') {
        const faces = facesFor(font, text);
        if (!faces)
            fail('SyntaxError', `Failed to execute 'check' on 'FontFaceSet': Could not resolve '${font}' as a font.`);
        return faces.every(face => face.status === 'loaded');
    }
    add(font) {
        if (!isFace(font))
            throw new TypeError("Failed to execute 'add' on 'FontFaceSet': parameter 1 is not of type 'FontFace'.");
        if (!store(font).values)     // it's one of a style sheet, so it's there already
            return this;
        givenFaces.add(font);
        native.useFace(store(font).number, true);
        watchFonts();
        return this;
    }
    has(font) { return facesNow().has(font); }
    delete(font) {
        if (!givenFaces.delete(font))
            return false;
        native.useFace(store(font).number, false);
        return true;
    }
    clear() { givenFaces.forEach(font => this.delete(font)); }
    forEach(callback, self) { facesNow().forEach(font => Reflect.apply(callback, self, [font, font, this])); }
    values() { return facesNow().values(); }
    keys() { return facesNow().values(); }
    entries() { return facesNow().entries(); }
    [Symbol.iterator]() { return facesNow().values(); }
}
const fonts = create(FontFaceSet.prototype);
giveHandlers(FontFaceSet.prototype, ['loading', 'loadingdone', 'loadingerror']);
share({ FontFace, FontFaceSet });
show(Document.prototype, { get fonts() {
    watchFonts();
    return fonts;
} });
