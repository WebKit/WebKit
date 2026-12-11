'use strict';

const portalCenter = { x: 200, y: 150 };

const projectsForViewer = viewerDistance !== null;
const depthBehindPortal = projectsForViewer ? viewerDistance : 1360;

const drawnPoint = (point, depth, center = portalCenter) => {
    const scale = projectsForViewer ? viewerDistance / (viewerDistance - depth) : 1;
    return { x: center.x + (point.x - center.x) * scale, y: center.y + (point.y - center.y) * scale };
};

promise_test(async test => {
    const portal = createPortal(test);
    portal.innerHTML = `<div class="content" style="transform: translateZ(${-depthBehindPortal}px)"><button style="left: 320px; top: 220px"></button></div>`;
    const button = portal.querySelector("button");
    await waitForHostedPromotedChildren(portal, 1);

    // When the scene is projected for a viewer as far in front of the portal as the button is behind it, the button is drawn halfway to the portal's center.
    const buttonCenter = { x: 340, y: 240 };
    const drawnCenter = drawnPoint(buttonCenter, -depthBehindPortal);

    assert_equals(document.elementFromPoint(drawnCenter.x, drawnCenter.y), button, "the button is hit where the scene draws it");
    if (projectsForViewer)
        assert_not_equals(document.elementFromPoint(buttonCenter.x, buttonCenter.y), button, "the button is not hit where it would be without depth");
}, "A hosted child behind the portal is hit where the scene draws it");

promise_test(async test => {
    const portal = createPortal(test, { transformStyle: "flat" });
    portal.innerHTML = `<div class="content" style="pointer-events: none"><div class="content" style="transform: translateZ(${-depthBehindPortal}px); pointer-events: auto"><button style="left: 320px; top: 220px"></button></div></div>`;
    const button = portal.querySelector("button");
    await waitForHostedPromotedChildren(portal, 1);

    const buttonCenter = { x: 340, y: 240 };
    const drawnCenter = drawnPoint(buttonCenter, -depthBehindPortal);

    assert_equals(document.elementFromPoint(drawnCenter.x, drawnCenter.y), button, "the button is hit where the scene draws it");
    if (projectsForViewer)
        assert_not_equals(document.elementFromPoint(buttonCenter.x, buttonCenter.y), button, "the button is not hit where it would be without depth");
}, "Portal without preserve-3d: a hosted child of a preserve-3d box that lets taps through is hit where the scene draws it");

promise_test(async test => {
    const portal = createPortal(test, { transformStyle: "flat" });
    portal.style.border = "10px solid";
    portal.innerHTML = `<div class="content" style="left: 40px; top: 30px; width: 300px; height: 200px; pointer-events: none"><div class="content" style="transform: translateZ(${-depthBehindPortal}px); pointer-events: auto"><button style="left: 200px; top: 120px"></button></div></div>`;
    const button = portal.querySelector("button");
    await waitForHostedPromotedChildren(portal, 1);

    const buttonCenter = { x: 10 + 40 + 200 + 20, y: 10 + 30 + 120 + 20 };
    const drawnCenter = drawnPoint(buttonCenter, -depthBehindPortal, { x: 210, y: 160 });

    assert_equals(document.elementFromPoint(drawnCenter.x, drawnCenter.y), button, "the button is hit where the scene draws it");
    if (projectsForViewer)
        assert_not_equals(document.elementFromPoint(buttonCenter.x, buttonCenter.y), button, "the button is not hit where it would be without depth");
}, "Portal without preserve-3d: a hosted child of an offset preserve-3d box in a bordered portal is hit where the scene draws it");

promise_test(async test => {
    const portal = createPortal(test, { transformStyle: "flat" });
    portal.innerHTML = `<div class="content"><div class="content" style="transform: translateZ(${-depthBehindPortal}px)"><button style="left: 320px; top: 220px"></button></div></div>`;
    const wrapper = portal.firstElementChild;
    await waitForHostedPromotedChildren(portal, 1);

    const drawnCenter = drawnPoint({ x: 340, y: 240 }, -depthBehindPortal);

    assert_equals(document.elementFromPoint(drawnCenter.x, drawnCenter.y), wrapper);
}, "Portal without preserve-3d: a preserve-3d box is hit in front of the hosted children behind it");

promise_test(async test => {
    const portal = createPortal(test);
    portal.innerHTML = `<div style="height: 300px; background-color: rgb(200, 120, 90)"></div><div class="content" style="transform: translateZ(${-depthBehindPortal}px)"><button style="left: 320px; top: 220px"></button></div>`;
    const flatContent = portal.firstElementChild;
    await waitForHostedPromotedChildren(portal, 1);

    const drawnCenter = drawnPoint({ x: 340, y: 240 }, -depthBehindPortal);

    assert_equals(document.elementFromPoint(drawnCenter.x, drawnCenter.y), flatContent);
}, "Flat content of a portal is hit in front of the hosted children behind it");

promise_test(async test => {
    const portal = createPortal(test, { transformStyle: "flat" });
    portal.innerHTML = `<div class="content" style="pointer-events: none"><div class="card large" style="transform: translateZ(-100px); pointer-events: auto"></div></div><div class="content" style="pointer-events: none"><div class="card large" style="transform: translateZ(-500px); pointer-events: auto"></div></div>`;
    const nearCard = portal.querySelector(".card");
    await waitForHostedPromotedChildren(portal, 2);

    assert_equals(document.elementFromPoint(portalCenter.x, portalCenter.y), nearCard);
}, "Portal without preserve-3d: a hosted child in front of one in a sibling preserve-3d box is hit even when it comes first in paint order");

promise_test(async test => {
    const portal = createPortal(test, { transformStyle: "flat" });
    portal.innerHTML = `<div style="position: relative; height: 300px; background-color: rgb(200, 120, 90)"></div><div class="content" style="pointer-events: none"><div class="content" style="transform: translateZ(${-depthBehindPortal}px); pointer-events: auto"><button style="left: 320px; top: 220px"></button></div></div>`;
    const flatContent = portal.firstElementChild;
    await waitForHostedPromotedChildren(portal, 1);

    const drawnCenter = drawnPoint({ x: 340, y: 240 }, -depthBehindPortal);

    assert_equals(document.elementFromPoint(drawnCenter.x, drawnCenter.y), flatContent);
}, "Portal without preserve-3d: flat content is hit in front of the hosted children behind it");

promise_test(async test => {
    const depth = -200;
    const portal = createPortal(test, { portalTransform: "auto rotate3d(0, 1, 0, 40deg)" });
    portal.innerHTML = `<div class="content" style="transform: translateZ(${depth}px)"><button style="left: 320px; top: 220px"></button></div>`;
    const button = portal.querySelector("button");
    await waitForHostedPromotedChildren(portal, 1);

    const buttonCenter = { x: 340, y: 240 };
    const perspective = new DOMMatrix([1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, projectsForViewer ? -1 / viewerDistance : 0, 0, 0, 0, 1]);
    const projection = new DOMMatrix().translate(portalCenter.x, portalCenter.y).multiply(perspective).rotateAxisAngle(0, 1, 0, 40).translate(-portalCenter.x, -portalCenter.y);
    const drawnCenter = projection.transformPoint(new DOMPoint(buttonCenter.x, buttonCenter.y, depth));

    assert_equals(document.elementFromPoint(drawnCenter.x / drawnCenter.w, drawnCenter.y / drawnCenter.w), button, "the button is hit where the scene draws it");
    assert_not_equals(document.elementFromPoint(buttonCenter.x, buttonCenter.y), button, "the button is not hit where it would be without the portal-transform");
}, "A hosted child of a portal with a portal-transform is hit where the scene draws it");

promise_test(async test => {
    const portal = createPortal(test, { portalTransform: "auto rotate3d(0, 1, 0, 40deg)" });
    portal.innerHTML = `<div class="content"><button style="left: 320px; top: 220px"></button></div>`;
    const button = portal.querySelector("button");
    await waitForHostedPromotedChildren(portal, 1);

    button.parentElement.style.opacity = "0.5";
    await waitForHostedPromotedChildren(portal, 0);

    assert_equals(document.elementFromPoint(340, 240), button);
}, "A promoted child that stays flat is hit where its box is");

promise_test(async test => {
    const portal = createPortal(test);
    portal.innerHTML = `<div class="card small" style="transform: translateZ(60px)"></div><div class="card large"></div>`;
    await waitForHostedPromotedChildren(portal, 2);

    assert_equals(document.elementFromPoint(portalCenter.x, portalCenter.y), portal.firstElementChild);
}, "A hosted child in front of another one is hit even when it comes first in paint order");

promise_test(async test => {
    const portal = createPortal(test);
    portal.innerHTML = `<div class="card large"></div><div class="card small" style="transform: translateZ(-60px)"></div>`;
    await waitForHostedPromotedChildren(portal, 2);

    assert_equals(document.elementFromPoint(portalCenter.x, portalCenter.y), portal.firstElementChild);
}, "A hosted child behind another one is not hit even when it comes last in paint order");

promise_test(async test => {
    const portal = createPortal(test);
    portal.innerHTML = `<div class="card large"></div><div class="card small"></div>`;
    await waitForHostedPromotedChildren(portal, 2);

    assert_equals(document.elementFromPoint(portalCenter.x, portalCenter.y), portal.lastElementChild);
}, "Hosted children in the same plane are hit in paint order");

promise_test(async test => {
    const portal = createPortal(test);
    portal.style.perspective = "100px";
    portal.style.perspectiveOrigin = "0 0";
    portal.innerHTML = `<div class="content" style="transform: translateZ(${-depthBehindPortal}px)"><button style="left: 320px; top: 220px"></button></div>`;
    const button = portal.querySelector("button");
    await waitForHostedPromotedChildren(portal, 1);

    const drawnCenter = drawnPoint({ x: 340, y: 240 }, -depthBehindPortal);

    assert_equals(document.elementFromPoint(drawnCenter.x, drawnCenter.y), button, "the button is hit where the scene draws it");
}, "The perspective of a portal does not apply to the hit testing of its hosted children");

promise_test(async test => {
    const portal = createPortal(test);
    portal.innerHTML = `<div class="content" style="perspective: 100px; perspective-origin: 0 0; pointer-events: none"><div class="content" style="transform: translateZ(${-depthBehindPortal}px); pointer-events: auto"><button style="left: 320px; top: 220px"></button></div></div>`;
    const button = portal.querySelector("button");
    await waitForHostedPromotedChildren(portal, 1);

    const drawnCenter = drawnPoint({ x: 340, y: 240 }, -depthBehindPortal);

    assert_equals(document.elementFromPoint(drawnCenter.x, drawnCenter.y), button, "the button is hit where the scene draws it");
}, "The perspective of a preserve-3d box in a portal does not apply to the hit testing of its hosted descendants");

promise_test(async test => {
    const portal = createPortal(test);
    portal.innerHTML = `<div class="content" style="pointer-events: none"><div><div class="content" style="perspective: 100px; perspective-origin: 0 0"><button style="left: 320px; top: 220px; transform: translateZ(-100px); pointer-events: auto"></button></div></div></div>`;
    const button = portal.querySelector("button");
    await waitForHostedPromotedChildren(portal, 1);

    assert_equals(document.elementFromPoint(170, 120), button, "the button is hit where the flattened perspective draws it");
    assert_not_equals(document.elementFromPoint(340, 240), button, "the button is not hit where it would be without the perspective");
}, "The perspective of a preserve-3d box flattened by a box without a layer applies to the hit testing of its hosted descendants");
