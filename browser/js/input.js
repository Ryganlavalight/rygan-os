
// What someone does with the mouse and the keys. The browser calls these, see events.c, and does what it usually does unless one returns false.
const mouse = { on: null, pressed: null, captured: null, x: 0, y: 0, downX: 0, downY: 0, clicks: 0, clickedAt: -Infinity, usedAt: -Infinity, isQuiet: false };  // usedAt: the last click or key

const mouseInit = (x, y, buttons, more) => ({ bubbles: true, cancelable: true, composed: true, view: window, clientX: x, clientY: y, screenX: x, screenY: y,
    movementX: x - mouse.x, movementY: y - mouse.y, buttons, pointerId: 1, pointerType: 'mouse', isPrimary: true, pressure: buttons ? 0.5 : 0, ...more });

// The mouse leaves one part and comes to another. Everything around them only gets to know if it isn't around both.
const allAround = node => node ? native.path(node, true)[0].filter(one => nodeKind(one) === 1) : [];
function tellCrossing(prefix, kind, from, to, init) {
    const edge = { ...init, bubbles: false, cancelable: false, composed: false }, left = allAround(from), entered = allAround(to);
    if (from) {
        fire(from, `${prefix}out`, { ...init, relatedTarget: to }, kind);
        for (const node of left)
            if (!entered.includes(node))
                fire(node, `${prefix}leave`, { ...edge, relatedTarget: to }, kind);
    }
    if (to) {
        fire(to, `${prefix}over`, { ...init, relatedTarget: from }, kind);
        for (const node of entered.reverse())
            if (!left.includes(node))
                fire(node, `${prefix}enter`, { ...edge, relatedTarget: from }, kind);
    }
}
function moveMouse(target, x, y, buttons, isReal) {  // it isn't real if only the page has moved
    const to = mouse.captured ?? target, from = mouse.on, init = mouseInit(x, y, buttons);
    mouse.on = to;
    mouse.x = x, mouse.y = y;
    for (const [prefix, kind, button] of [['pointer', PointerEvent, -1], ['mouse', MouseEvent, 0]]) {
        if (from !== to)
            tellCrossing(prefix, kind, from, to, { ...init, button });
        if (isReal && to && !(mouse.isQuiet && prefix === 'mouse'))
            fire(to, `${prefix}move`, { ...init, button }, kind);
    }
}
function releaseMouse() {
    const { captured } = mouse;
    mouse.captured = null;
    if (captured)
        fire(captured, 'lostpointercapture', mouseInit(mouse.x, mouse.y, 0), PointerEvent);
}
show(Element.prototype, {
    setPointerCapture(id) {
        if (id !== 1)
            fail('NotFoundError', "Failed to execute 'setPointerCapture' on 'Element': No active pointer with the given id is found.");
        if (!mouse.pressed || mouse.captured === this)
            return;
        releaseMouse();
        mouse.captured = this;
        fire(this, 'gotpointercapture', mouseInit(mouse.x, mouse.y, 1), PointerEvent);
    },
    releasePointerCapture(id) {
        if (mouse.captured === this)
            releaseMouse();
    },
    hasPointerCapture(id) { return id === 1 && mouse.captured === this; },
});

const click = (node, init) => dispatch(node, new PointerEvent('click', { bubbles: true, cancelable: true, composed: true, view: window, ...init }), true);

// Keys that aren't letters have these numbers, see programs/calls.h.
const otherKeys = { 1: ['ArrowUp', 38], 2: ['ArrowDown', 40], 3: ['ArrowLeft', 37], 4: ['ArrowRight', 39], 8: ['Backspace', 8], 9: ['Tab', 9], 10: ['Enter', 13], 19: ['Home', 36],
    20: ['End', 35], 21: ['Delete', 46], 22: ['PageUp', 33], 23: ['PageDown', 34], 27: ['Escape', 27], 28: ['F5', 116] };
const withControl = { 14: 'a', 15: 'c', 16: 'x', 17: 'v', 18: 'z', 26: 'l' };
const signs = [['`~', 'Backquote', 192], ['-_', 'Minus', 189], ['=+', 'Equal', 187], ['[{', 'BracketLeft', 219], [']}', 'BracketRight', 221], ['\\|', 'Backslash', 220], [';:', 'Semicolon', 186],
    ['\'"', 'Quote', 222], [',<', 'Comma', 188], ['.>', 'Period', 190], ['/?', 'Slash', 191], ['  ', 'Space', 32], ...[...')!@#$%^&*('].map((sign, i) => [`${i}${sign}`, `Digit${i}`, 48 + i])];
function keyInit(number) {
    const init = { bubbles: true, cancelable: true, composed: true, view: window, shiftKey: number > 127 }, plain = number & 127;
    const letter = withControl[plain] ?? (number > 224 ? String.fromCharCode(plain) : null), shiftKey = number > 127 && plain < 32;
    if (letter)
        return { ...init, key: shiftKey ? letter.toUpperCase() : letter, code: `Key${letter.toUpperCase()}`, keyCode: letter.toUpperCase().charCodeAt(0), ctrlKey: true, shiftKey };
    if (otherKeys[plain])
        return { ...init, key: otherKeys[plain][0], code: otherKeys[plain][0], keyCode: otherKeys[plain][1] };
    const key = String.fromCharCode(plain), sign = signs.find(([both]) => both.includes(key));
    if (sign)
        return { ...init, key, code: sign[1], keyCode: sign[2], shiftKey: sign[0][0] !== key };
    return { ...init, key, code: `Key${key.toUpperCase()}`, keyCode: key.toUpperCase().charCodeAt(0), shiftKey: key !== key.toLowerCase() };
}

let typedIn = null;              // the field that someone has typed in since it has the keys, and what was in it before
function tellTyped() {
    if (typedIn && typedIn.field.value !== typedIn.before) {
        native.setUsed(typedIn.field, true);
        fire(typedIn.field, 'change', { bubbles: true });
    }
    typedIn = null;
}
const inputInit = (inputType, data) => ({ bubbles: true, composed: true, view: window, inputType, data: inputType === 'insertText' || inputType === 'insertFromPaste' ? data : null });

const inputs = {
    move(target, x, y, buttons) { moveMouse(target, x, y, buttons, true); },
    look(target, x, y, buttons) { moveMouse(target, x, y, buttons, false); },
    down(target, x, y) {
        const now = native.clock(), isAgain = now - mouse.clickedAt < 500 && Math.abs(x - mouse.downX) < 4 && Math.abs(y - mouse.downY) < 4;
        assign(mouse, { clicks: isAgain ? mouse.clicks + 1 : 1, clickedAt: now, usedAt: now, downX: x, downY: y, x, y, pressed: target });
        const init = mouseInit(x, y, 1);
        mouse.isQuiet = !fire(target, 'pointerdown', init, PointerEvent);
        return mouse.isQuiet || native.isOff(target) || fire(target, 'mousedown', { ...init, detail: mouse.clicks }, MouseEvent);
    },
    up(target, x, y) {
        const { captured, pressed, isQuiet, clicks } = mouse, to = captured ?? target, init = mouseInit(x, y, 0);
        assign(mouse, { x, y, pressed: null, isQuiet: false });
        if (to)
            fire(to, 'pointerup', init, PointerEvent);
        if (target)
            clickOutside(target, x, y);
        const isOff = !to || native.isOff(to);
        if (!isQuiet && !isOff)
            fire(to, 'mouseup', { ...init, detail: clicks }, MouseEvent);
        const reached = allAround(to), node = allAround(captured ?? pressed).find(one => reached.includes(one));
        if (node && !isOff && !native.isOff(node)) {
            click(node, { ...init, detail: clicks });
            if (clicks % 2 === 0)
                fire(node, 'dblclick', { ...init, detail: clicks }, MouseEvent);
        }
        releaseMouse();
    },
    wheel(target, x, y, down) { return fire(target, 'wheel', mouseInit(x, y, 0, { deltaY: down }), WheelEvent); },
    click(target, x, y) { click(target, { clientX: x, clientY: y, screenX: x, screenY: y }); },  // with a key
    keydown(target, number) {
        mouse.usedAt = native.clock();
        const init = keyInit(number), isTyped = (number >= 32 && number < 127) || number === 10;
        const goesOn = fire(target, 'keydown', init, KeyboardEvent)
            && (!isTyped || fire(target, 'keypress', { ...init, charCode: number === 10 ? 13 : number, keyCode: number === 10 ? 13 : number }, KeyboardEvent));
        // A letter that isn't for a field starts an address in the window, but not if the page wants to know about keys.
        return goesOn && !(isTyped && number > 32 && !/^(input|textarea|select)$/.test(target.localName)
                           && pathOf(target, 'keydown', true)[0].some(node => ['keydown', 'keypress', 'keyup'].some(type => listenersOf(node, type).length)));
    },
    keyup(target, number) { return fire(target, 'keyup', keyInit(number), KeyboardEvent); },
    beforeinput(field, inputType, data) {
        if (typedIn?.field !== field)
            typedIn = { field, before: field.value };
        return fire(field, 'beforeinput', { ...inputInit(inputType, data), cancelable: true }, InputEvent);
    },
    input(field, inputType, data) {
        store(field).isTyped = true;
        fire(field, 'input', inputInit(inputType, data), InputEvent);
    },
    file(field, isThere) {       // someone has chosen a file for this field, or didn't want to
        choosing = undefined;
        if (!isThere) {
            fire(field, 'cancel', { bubbles: true });
            return;
        }
        native.setUsed(field, true);
        fire(field, 'input', { bubbles: true, composed: true });
        fire(field, 'change', { bubbles: true });
    },
    chosen(select) {             // someone has picked another option
        native.setUsed(select, true);
        fire(select, 'input', { bubbles: true, composed: true });
        fire(select, 'change', { bubbles: true });
    },
    enter(field) {               // it's as if someone clicked on the first button of the form
        tellTyped();
        const { form } = field;
        if (!form)
            return;
        const all = Array.prototype.filter.call(field.getRootNode().querySelectorAll('button, input'), one => one.form === form), button = all.find(one => /^(submit|image)$/.test(one.type));
        if (button ? !native.isOff(button) : all.filter(one => one.localName === 'input' && !/^(checkbox|radio|button|reset|hidden|file|range|color)$/.test(one.type)).length === 1)
            if (button)
                click(button);
            else
                submit(form, null, true);
    },
    blur(target, to) {
        if (typedIn?.field === target)
            tellTyped();
        fire(target, 'blur', { relatedTarget: to, view: window, composed: true }, FocusEvent);
        fire(target, 'focusout', { relatedTarget: to, view: window, composed: true, bubbles: true }, FocusEvent);
    },
    focus(target, from) {
        fire(target, 'focus', { relatedTarget: from, view: window, composed: true }, FocusEvent);
        fire(target, 'focusin', { relatedTarget: from, view: window, composed: true, bubbles: true }, FocusEvent);
    },
    clipboard(target, kind, text) {  // copy, cut or paste
        const clipboardData = new DataTransfer();
        if (kind === 'paste' && text)
            clipboardData.setData('text/plain', text);
        const goesOn = fire(target, kind, { bubbles: true, cancelable: true, composed: true, clipboardData }, ClipboardEvent);
        if (!goesOn && kind !== 'paste')
            native.copy(clipboardData.getData('text/plain'));
        return goesOn;
    },
    escape() { return !closeDialog(); },
};

function tellScrolled(part) {    // nothing moves slowly here, so it's always over right away
    for (const type of ['scroll', 'scrollend'])
        fire(part ?? document, type, { bubbles: !part });
}
