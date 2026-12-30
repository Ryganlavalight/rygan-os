
for (const name of ['window', 'self', 'frames', 'parent', 'top'])
    defineProperty(window, name, { value: window, writable: name === 'self', enumerable: true, configurable: name !== 'window' && name !== 'top' });
defineProperty(window, 'document', { get() { return document; }, enumerable: true });

// The functions that the browser calls, see script.h.
return {
    error: (type, error, promise) => report(error, type, promise),
    make_error: (message, name) => new DOMException(message, name),
    fire: (node, type) => {
        if (type === 'DOMContentLoaded')
            fire(document, type, { bubbles: true });
        else
            fire(node ?? window, type);
    },
    tick: (now, isFrame) => {
        runTimers(now);
        if (isFrame)
            runFrames(now);
        return timers.length ? timers[0].at : Infinity;
    },
    resolve: (from, name) => native.whole(name, from),
    changed: nothing,
};
})
