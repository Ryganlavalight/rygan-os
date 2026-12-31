// Small things that some pages count on: labels for screen readers, old names, and numbers with a name.

// An attribute as it is, or null without it.
const maybe = (name, read = value => value) => ({ enumerable: true, configurable: true,
    get() { const value = getAttribute(this, name); return value === null ? null : read(value); },
    set(value) { if (value === null || value === undefined) removeAttribute(this, name); else setAttribute(this, name, value); } });
for (const name of ('role ariaAtomic ariaAutoComplete ariaBrailleLabel ariaBrailleRoleDescription ariaBusy ariaChecked ariaColCount ariaColIndex ariaColIndexText ariaColSpan '
                    + 'ariaCurrent ariaDescription ariaDisabled ariaExpanded ariaHasPopup ariaHidden ariaInvalid ariaKeyShortcuts ariaLabel ariaLevel ariaLive ariaModal '
                    + 'ariaMultiLine ariaMultiSelectable ariaOrientation ariaPlaceholder ariaPosInSet ariaPressed ariaReadOnly ariaRelevant ariaRequired ariaRoleDescription '
                    + 'ariaRowCount ariaRowIndex ariaRowIndexText ariaRowSpan ariaSelected ariaSetSize ariaSort ariaValueMax ariaValueMin ariaValueNow ariaValueText').split(' ')) {
    defineProperty(Element.prototype, name, maybe(name.replace(/^aria/, 'aria-').toLowerCase()));
    defineProperty(ElementInternals.prototype, name, { get() { return store(this)[name] ?? null; }, set(value) { store(this)[name] = value; }, enumerable: true, configurable: true });
}
for (const kind of [html.HTMLImageElement, html.HTMLLinkElement, html.HTMLScriptElement, HTMLMediaElement])
    defineProperty(kind.prototype, 'crossOrigin', maybe('crossorigin', value => value.toLowerCase() === 'use-credentials' ? 'use-credentials' : 'anonymous'));
html.HTMLScriptElement.supports = kind => ['classic', 'module', 'importmap'].includes(`${kind}`);

for (const kind of [html.HTMLButtonElement, html.HTMLInputElement]) {
    for (const [property, name] of [['popoverTargetElement', 'popovertarget'], ['commandForElement', 'commandfor']])
        defineProperty(kind.prototype, property, { enumerable: true, configurable: true,
            get() { return targetOfButton(this, name); },
            set(node) {
                if (node) {
                    setAttribute(this, name, '');
                    store(this)[name] = node;
                } else
                    removeAttribute(this, name);
            } });
    show(kind.prototype, {
        get popoverTargetAction() { return /^(show|hide)$/i.exec(getAttribute(this, 'popovertargetaction'))?.[0].toLowerCase() ?? 'toggle'; },
        set popoverTargetAction(value) { setAttribute(this, 'popovertargetaction', value); },
        get command() { return /^(--.*|show-modal|close|request-close|(show|hide|toggle)-popover)$/i.exec(getAttribute(this, 'command'))?.[0] ?? ''; },
        set command(value) { setAttribute(this, 'command', value); },
    });
}
show(RadioNodeList.prototype, {
    get value() { return [...this].find(node => node.type === 'radio' && node.checked)?.value ?? ''; },
    set value(value) {
        const button = [...this].find(node => node.type === 'radio' && node.value === `${value}`);
        if (button)
            button.checked = true;
    },
});

for (const kind of [Document, DocumentFragment])
    defineProperty(kind.prototype, 'childElementCount', Object.getOwnPropertyDescriptor(Element.prototype, 'childElementCount'));
for (const kind of [html.HTMLBodyElement, html.HTMLFrameSetElement])
    giveHandlers(kind.prototype, windowHandlerNames);
giveHandlers(Document.prototype, ['visibilitychange', 'fullscreenchange', 'fullscreenerror', 'pointerlockchange', 'pointerlockerror', 'freeze', 'resume']);
for (const [property, name] of [['bgColor', 'bgcolor'], ['fgColor', 'text'], ['linkColor', 'link'], ['alinkColor', 'alink'], ['vlinkColor', 'vlink']])
    defineProperty(Document.prototype, property, { get() { return this.body ? getAttribute(this.body, name) ?? '' : ''; }, set(value) { if (this.body) setAttribute(this.body, name, value); }, enumerable: true, configurable: true });
for (const name of ['requestAnimationFrame', 'cancelAnimationFrame'])
    defineProperty(window, `webkit${name[0].toUpperCase()}${name.slice(1)}`, { value: window[name], writable: true, enumerable: true, configurable: true });

named(HTMLMediaElement, 'HAVE_NOTHING HAVE_METADATA HAVE_CURRENT_DATA HAVE_FUTURE_DATA HAVE_ENOUGH_DATA');
named(HTMLMediaElement, 'NETWORK_EMPTY NETWORK_IDLE NETWORK_LOADING NETWORK_NO_SOURCE');
named(MediaError, 'MEDIA_ERR_ABORTED MEDIA_ERR_NETWORK MEDIA_ERR_DECODE MEDIA_ERR_SRC_NOT_SUPPORTED', 1);
named(KeyboardEvent, 'DOM_KEY_LOCATION_STANDARD DOM_KEY_LOCATION_LEFT DOM_KEY_LOCATION_RIGHT DOM_KEY_LOCATION_NUMPAD');
class CDATASection extends Text {}
class ProcessingInstruction extends CharacterData {}
share({ CDATASection, ProcessingInstruction });

defineProperty(Error, 'captureStackTrace', { value: function captureStackTrace(target) {  // where the program is right now, for errors that are made by hand
    defineProperty(target, 'stack', { value: `${target}\n${new Error().stack}`, writable: true, configurable: true });
}, writable: true, configurable: true });
