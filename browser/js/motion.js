// Nothing moves in RYGAN: what a change or an animation leads to is there at once. But scripts that wait for its end get to know when it would be over.
class CSSTransition extends Animation { get transitionProperty() { return ''; } }
class CSSAnimation extends Animation { get animationName() { return ''; } }
share({ CSSTransition, CSSAnimation });
const changing = new WeakMap(), acting = new Map();  // for each part: the names of what's going on in it, and how to stop that

function startMotion(target, name, seconds, delay, count, isChange, isOver) {
    const all = Math.max(seconds, 0) * count, steps = [[delay, 'start', Math.min(Math.max(-delay, 0), all)], [delay + all, 'end', all]];
    const kind = isChange ? 'transition' : 'animation', shownNow = () => !/^(none)?$/.test(native.look(target, '', 'display'));
    const tell = (step, elapsedTime) => fire(target, kind + step, { bubbles: true, elapsedTime, [isChange ? 'propertyName' : 'animationName']: name }, isChange ? window.TransitionEvent : window.AnimationEvent);
    if (isChange)
        steps.unshift([Math.min(delay, 0), 'run', steps[0][2]]);
    let timer, at = 0, began = 0;
    const passed = () => Math.min(Math.max((native.clock() - began) / 1000 - delay, 0), all);
    const wait = ms => { if (ms < 1e9) timer = addTimer(next, ms, []); };
    const next = () => {
        began ||= native.clock();
        const [time, step, elapsed] = steps[at++], isShown = shownNow();
        if (!isShown || at === steps.length)
            isOver();
        else
            wait((steps[at][0] - time) * 1000);
        tell(isShown ? step : 'cancel', isShown ? elapsed : passed());
    };
    wait(steps[0][0] * 1000);
    return () => {
        dropTimer(timer);
        const time = passed();
        if (at)
            later(() => tell('cancel', time));
    };
}

function motion(changes = [], acts = undefined) {  // both are lists of a part, a name, seconds, the delay and how often, again and again
    for (let i = 0; i < changes.length; i += 5) {
        const [target, name, seconds, delay] = changes.slice(i, i + 4), own = changing.get(target) ?? new Map();
        changing.set(target, own);
        own.get(name)?.();
        own.set(name, startMotion(target, name, seconds, delay, 1, true, () => own.delete(name)));
    }
    if (!acts)
        return;
    const wanted = new Map();
    for (let i = 0; i < acts.length; i += 5)
        wanted.set(acts[i], [...wanted.get(acts[i]) ?? [], acts.slice(i + 1, i + 5)]);
    for (const [target, own] of acting) {
        for (const [name, stop] of own)
            if (!wanted.get(target)?.some(one => one[0] === name)) {
                stop();
                own.delete(name);
            }
        if (!own.size)
            acting.delete(target);
    }
    for (const [target, all] of wanted) {
        const own = acting.get(target) ?? new Map();
        acting.set(target, own);
        for (const [name, seconds, delay, count] of all)
            if (!own.has(name))
                own.set(name, startMotion(target, name, seconds, delay, count, false, () => own.set(name, nothing)));
    }
}
