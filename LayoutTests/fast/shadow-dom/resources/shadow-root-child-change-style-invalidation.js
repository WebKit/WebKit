const red = 'rgb(255, 0, 0)';
const green = 'rgb(0, 128, 0)';

// The style element must come first or last, wherever it doesn't change the positions being tested.
function makeHost(shadowMarkup) {
    const host = document.createElement('div');
    host.id = 'host';
    host.innerHTML = '<span id="slotted">light</span>';
    document.body.appendChild(host);
    const shadowRoot = host.attachShadow({ mode: 'open' });
    shadowRoot.innerHTML = shadowMarkup;
    document.body.offsetHeight;
    return { host, shadowRoot };
}

// Inserting or removing a child of a shadow root invalidates only the elements whose style may depend on it,
// never the whole host subtree, which includes the slotted light DOM.
function testInvalidation(name, shadowMarkup, mutate, invalidatedSelector, { inShadowRoot = false } = { }) {
    test(t => {
        assert_true(!!window.internals, 'This test requires window.internals');
        const { host, shadowRoot } = makeHost(shadowMarkup);
        t.add_cleanup(() => host.remove());
        internals.updateLayoutIgnorePendingStylesheetsAndRunPostLayoutTasks();
        mutate(shadowRoot);
        const invalidated = invalidatedSelector && (inShadowRoot ? shadowRoot : document).querySelector(invalidatedSelector);
        if (invalidated)
            assert_not_equals(internals.styleChangeType(invalidated), 'NoStyleChange', invalidatedSelector);
        if (invalidated != host)
            assert_equals(internals.styleChangeType(host), 'NoStyleChange', '#host');
        assert_equals(internals.styleChangeType(document.getElementById('slotted')), 'NoStyleChange', '#slotted');
    }, name);
}

function testStyle(name, shadowMarkup, mutate, targetSelector, { inShadowRoot = false } = { }) {
    test(t => {
        const { host, shadowRoot } = makeHost(shadowMarkup);
        t.add_cleanup(() => host.remove());
        const target = (inShadowRoot ? shadowRoot : document).querySelector(targetSelector);
        assert_equals(getComputedStyle(target).color, red, 'before');
        mutate(shadowRoot);
        assert_equals(getComputedStyle(target).color, green, 'after');
    }, name);
}

const newDiv = (className = '') => Object.assign(document.createElement('div'), { className });
const appendDiv = className => shadowRoot => shadowRoot.append(newDiv(className));
const prependDiv = className => shadowRoot => shadowRoot.prepend(newDiv(className));
const removeOther = shadowRoot => shadowRoot.getElementById('other').remove();
const moveOtherToEnd = shadowRoot => shadowRoot.moveBefore(shadowRoot.getElementById('other'), null);

testInvalidation('Appending an element without sibling-dependent rules invalidates nothing else',
    '<slot></slot><div id="a"></div><style>div { color: green }</style>', appendDiv(), null);
testInvalidation('Removing an element without sibling-dependent rules invalidates nothing else',
    '<slot></slot><div id="other"></div><style>div { color: green }</style>', removeOther, null);
testInvalidation(':first-child invalidates the previous first child',
    '<div id="a"></div><slot></slot><style>:first-child { color: green }</style>', prependDiv(), '#a', { inShadowRoot: true });
testInvalidation(':last-child invalidates the previous last child',
    '<style>:last-child { color: green }</style><slot></slot><div id="a"></div>', appendDiv(), '#a', { inShadowRoot: true });
testInvalidation('Direct sibling combinator invalidates the next sibling',
    '<div class="b"></div><slot></slot><style>.a + .b { color: green }</style>', prependDiv('a'), '.b', { inShadowRoot: true });
testInvalidation('Indirect sibling combinator invalidates the following siblings',
    '<div class="b"></div><slot></slot><style>.a ~ .b { color: green }</style>', prependDiv('a'), '.b', { inShadowRoot: true });
testInvalidation(':nth-child() invalidates the following siblings',
    '<div id="a"></div><slot></slot><style>:host > :nth-child(2) { color: green }</style>', prependDiv(), '#a', { inShadowRoot: true });
testInvalidation(':nth-last-child() invalidates the preceding siblings',
    '<div id="a"></div><slot></slot><style>:host > :nth-last-child(2) { color: green }</style>', appendDiv(), '#a', { inShadowRoot: true });
testInvalidation(':host:has() invalidates the host',
    '<slot></slot><style>:host:has(.x) { color: green }</style>', appendDiv('x'), '#host');
testInvalidation('sibling-index() invalidates the following siblings',
    '<div id="a"></div><slot></slot><style>div { order: sibling-index() }</style>', prependDiv(), '#a', { inShadowRoot: true });
testInvalidation('sibling-count() invalidates the siblings',
    '<div id="a"></div><slot></slot><style>div { order: sibling-count() }</style>', appendDiv(), '#a', { inShadowRoot: true });

testStyle('Direct sibling combinator matches after inserting the previous sibling',
    '<div class="b"></div><style>.b { color: red } .a + .b { color: green }</style>', prependDiv('a'), '.b', { inShadowRoot: true });
testStyle(':first-child matches after moving the previous sibling to the end',
    '<div id="other"></div><div id="target"></div><style>div { color: red } :first-child { color: green }</style>',
    moveOtherToEnd, '#target', { inShadowRoot: true });
testStyle(':host:has() matches after appending a matching child',
    '<style>:host { color: red } :host:has(.x) { color: green }</style><slot></slot>', appendDiv('x'), '#host');
testStyle('Positional ancestor in a selector list matches after removing the previous sibling',
    '<div id="other"></div><div><span id="target"></span></div><style>span { color: red } :is(:first-child *) { color: green }</style>',
    removeOther, '#target', { inShadowRoot: true });
testStyle('Positional @scope root matches after removing the previous sibling',
    '<div id="other"></div><div><span id="target"></span></div><style>span { color: red } @scope (:first-child) { span { color: green } }</style>',
    removeOther, '#target', { inShadowRoot: true });
testStyle('sibling-index() updates after inserting a previous sibling',
    '<div id="target"></div><style>#target { color: if(style(sibling-index() = 2): green; else: red) }</style>',
    prependDiv(), '#target', { inShadowRoot: true });

// ::slotted() rules whose slot compound depends on the slot's position. The relation is recorded on the slot,
// so the slot's assigned elements have to be invalidated with it. Each case runs with the slot directly in the
// shadow root and inside an element of the shadow tree.
const insertDivBeforeSlot = className => shadowRoot => shadowRoot.querySelector('slot').before(newDiv(className));
const insertDivAfterSlot = className => shadowRoot => shadowRoot.querySelector('slot').after(newDiv(className));
const prependDivToSlotParent = className => shadowRoot => shadowRoot.querySelector('slot').parentNode.prepend(newDiv(className));

testStyle('::slotted() after a direct sibling combinator matches after inserting the previous sibling (slot in the shadow root)',
    '<slot></slot><style>::slotted(span) { color: red } .a + slot::slotted(span) { color: green }</style>',
    insertDivBeforeSlot('a'), '#slotted');
testStyle('::slotted() after a direct sibling combinator matches after inserting the previous sibling (slot in an element)',
    '<div><slot></slot></div><style>::slotted(span) { color: red } .a + slot::slotted(span) { color: green }</style>',
    insertDivBeforeSlot('a'), '#slotted');

testStyle('::slotted() after an indirect sibling combinator matches after inserting a preceding sibling (slot in the shadow root)',
    '<slot></slot><style>::slotted(span) { color: red } .a ~ slot::slotted(span) { color: green }</style>',
    prependDivToSlotParent('a'), '#slotted');
testStyle('::slotted() after an indirect sibling combinator matches after inserting a preceding sibling (slot in an element)',
    '<div><slot></slot></div><style>::slotted(span) { color: red } .a ~ slot::slotted(span) { color: green }</style>',
    prependDivToSlotParent('a'), '#slotted');

testStyle('::slotted() after an indirect sibling combinator matches after inserting a sibling before the slot\'s previous sibling (slot in the shadow root)',
    '<div></div><slot></slot><style>::slotted(span) { color: red } .a ~ slot::slotted(span) { color: green }</style>',
    prependDivToSlotParent('a'), '#slotted');
testStyle('::slotted() after an indirect sibling combinator matches after inserting a sibling before the slot\'s previous sibling (slot in an element)',
    '<div><div></div><slot></slot></div><style>::slotted(span) { color: red } .a ~ slot::slotted(span) { color: green }</style>',
    prependDivToSlotParent('a'), '#slotted');

testStyle('::slotted() on slot:nth-child() matches after inserting a preceding sibling (slot in the shadow root)',
    '<slot></slot><style>::slotted(span) { color: red } slot:nth-child(2)::slotted(span) { color: green }</style>',
    prependDivToSlotParent(), '#slotted');
testStyle('::slotted() on slot:nth-child() matches after inserting a preceding sibling (slot in an element)',
    '<div><slot></slot></div><style>::slotted(span) { color: red } slot:nth-child(2)::slotted(span) { color: green }</style>',
    prependDivToSlotParent(), '#slotted');

testStyle('::slotted() on slot:nth-last-child() matches after inserting a following sibling (slot in the shadow root)',
    '<style>::slotted(span) { color: red } slot:nth-last-child(2)::slotted(span) { color: green }</style><slot></slot>',
    insertDivAfterSlot(), '#slotted');
testStyle('::slotted() on slot:nth-last-child() matches after inserting a following sibling (slot in an element)',
    '<style>::slotted(span) { color: red } slot:nth-last-child(2)::slotted(span) { color: green }</style><div><slot></slot></div>',
    insertDivAfterSlot(), '#slotted');

testStyle('::slotted() on slot:not(:first-child) matches after inserting a preceding sibling (slot in the shadow root)',
    '<slot></slot><style>::slotted(span) { color: red } slot:not(:first-child)::slotted(span) { color: green }</style>',
    prependDivToSlotParent(), '#slotted');
testStyle('::slotted() on slot:not(:first-child) matches after inserting a preceding sibling (slot in an element)',
    '<div><slot></slot></div><style>::slotted(span) { color: red } slot:not(:first-child)::slotted(span) { color: green }</style>',
    prependDivToSlotParent(), '#slotted');

testStyle('::slotted() on slot:not(:last-child) matches after inserting a following sibling (slot in the shadow root)',
    '<style>::slotted(span) { color: red } slot:not(:last-child)::slotted(span) { color: green }</style><slot></slot>',
    insertDivAfterSlot(), '#slotted');
testStyle('::slotted() on slot:not(:last-child) matches after inserting a following sibling (slot in an element)',
    '<style>::slotted(span) { color: red } slot:not(:last-child)::slotted(span) { color: green }</style><div><slot></slot></div>',
    insertDivAfterSlot(), '#slotted');

// Removals take the same invalidation paths. The red rule depends on the removed sibling, so the slotted element
// turns green once the rule stops matching.
testStyle('::slotted() after an indirect sibling combinator stops matching after removing a sibling before the slot\'s previous sibling (slot in the shadow root)',
    '<div id="other" class="a"></div><div></div><slot></slot><style>::slotted(span) { color: green } .a ~ slot::slotted(span) { color: red }</style>',
    removeOther, '#slotted');
testStyle('::slotted() after an indirect sibling combinator stops matching after removing a sibling before the slot\'s previous sibling (slot in an element)',
    '<div><div id="other" class="a"></div><div></div><slot></slot></div><style>::slotted(span) { color: green } .a ~ slot::slotted(span) { color: red }</style>',
    removeOther, '#slotted');

testStyle('::slotted() on slot:nth-child() stops matching after removing a preceding sibling (slot in the shadow root)',
    '<div id="other"></div><slot></slot><style>::slotted(span) { color: green } slot:nth-child(2)::slotted(span) { color: red }</style>',
    removeOther, '#slotted');
testStyle('::slotted() on slot:nth-child() stops matching after removing a preceding sibling (slot in an element)',
    '<div><div id="other"></div><slot></slot></div><style>::slotted(span) { color: green } slot:nth-child(2)::slotted(span) { color: red }</style>',
    removeOther, '#slotted');

testStyle('::slotted() on slot:nth-last-child() stops matching after removing a following sibling (slot in the shadow root)',
    '<style>::slotted(span) { color: green } slot:nth-last-child(2)::slotted(span) { color: red }</style><slot></slot><div id="other"></div>',
    removeOther, '#slotted');
testStyle('::slotted() on slot:nth-last-child() stops matching after removing a following sibling (slot in an element)',
    '<style>::slotted(span) { color: green } slot:nth-last-child(2)::slotted(span) { color: red }</style><div><slot></slot><div id="other"></div></div>',
    removeOther, '#slotted');
