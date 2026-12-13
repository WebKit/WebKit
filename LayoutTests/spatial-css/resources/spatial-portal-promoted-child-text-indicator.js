'use strict';

const portalCenter = { x: 200, y: 150 };

const projectsForViewer = viewerDistance !== null;
const depthBehindPortal = projectsForViewer ? viewerDistance : 1360;
const perspective = new DOMMatrix([1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, projectsForViewer ? -1 / viewerDistance : 0, 0, 0, 0, 1]);

function projectPoint(matrix, x, y, z = 0) {
    const point = matrix.transformPoint(new DOMPoint(x, y, z));
    return { x: point.x / point.w, y: point.y / point.w };
}

function projectRectBounds(matrix, rect) {
    const corners = [
        projectPoint(matrix, rect.x, rect.y),
        projectPoint(matrix, rect.x + rect.width, rect.y),
        projectPoint(matrix, rect.x + rect.width, rect.y + rect.height),
        projectPoint(matrix, rect.x, rect.y + rect.height),
    ];
    const xs = corners.map(corner => corner.x);
    const ys = corners.map(corner => corner.y);
    const left = Math.min(...xs);
    const right = Math.max(...xs);
    const top = Math.min(...ys);
    const bottom = Math.max(...ys);
    return { left, top, width: right - left, height: bottom - top };
}

function indicatorRectForElement(element) {
    const range = document.createRange();
    range.selectNodeContents(element);
    return internals.textIndicatorForRange(range, {
        useBoundingRectAndPaintAllContentForComplexRanges: true,
    }).textBoundingRectInRootViewCoordinates;
}

function assertRectInside(inner, outer, epsilon, description) {
    assert_greater_than_equal(inner.left, outer.left - epsilon, `${description}: left`);
    assert_greater_than_equal(inner.top, outer.top - epsilon, `${description}: top`);
    assert_less_than_equal(inner.right, outer.left + outer.width + epsilon, `${description}: right`);
    assert_less_than_equal(inner.bottom, outer.top + outer.height + epsilon, `${description}: bottom`);
    assert_greater_than(inner.width, 0, `${description}: width`);
    assert_greater_than(inner.height, 0, `${description}: height`);
}

promise_test(async test => {
    const portal = createPortal(test);
    portal.innerHTML = `<div class="content" style="transform: translateZ(${-depthBehindPortal}px)"><a href="https://example.com">Shop</a></div>`;
    const link = portal.querySelector("a");
    await waitForHostedPromotedChildren(portal, 1);

    // When the scene is projected for a viewer as far in front of the portal as the link is behind it, the link is projected halfway to the portal's center at half size.
    const scale = projectsForViewer ? 0.5 : 1;
    const rect = link.getBoundingClientRect();
    assert_approx_equals(rect.left, portalCenter.x + 100 * scale, 1, "projected left");
    assert_approx_equals(rect.top, portalCenter.y + 60 * scale, 1, "projected top");
    assert_approx_equals(rect.width, 80 * scale, 1, "projected width");
    assert_approx_equals(rect.height, 40 * scale, 1, "projected height");

    const indicatorRect = indicatorRectForElement(link);
    assertRectInside(indicatorRect, rect, 2, "text indicator is inside projected link");
    if (projectsForViewer)
        assert_less_than(indicatorRect.right, 300, "text indicator is not at the unprojected x position");
}, "A hosted child behind the portal projects its client rect and text indicator");

promise_test(async test => {
    const depth = -300;
    const portal = createPortal(test);
    portal.innerHTML = `<div class="content" style="transform: translateZ(${depth}px) rotateY(-45deg)"><a href="https://example.com">Shop</a></div>`;
    const link = portal.querySelector("a");
    await waitForHostedPromotedChildren(portal, 1);

    const portalProjection = new DOMMatrix().translate(portalCenter.x, portalCenter.y).multiply(perspective).translate(-portalCenter.x, -portalCenter.y);
    const childTransform = new DOMMatrix().translate(portalCenter.x, portalCenter.y).translate(0, 0, depth).rotateAxisAngle(0, 1, 0, -45).translate(-portalCenter.x, -portalCenter.y);
    const expected = projectRectBounds(portalProjection.multiply(childTransform), { x: 300, y: 210, width: 80, height: 40 });

    const rect = link.getBoundingClientRect();
    assert_approx_equals(rect.left, expected.left, 1.5, "projected left");
    assert_approx_equals(rect.top, expected.top, 1.5, "projected top");
    assert_approx_equals(rect.width, expected.width, 1.5, "projected width");
    assert_approx_equals(rect.height, expected.height, 1.5, "projected height");

    const indicatorRect = indicatorRectForElement(link);
    assertRectInside(indicatorRect, expected, 3, "text indicator is inside rotated projected link");
}, "A hosted child rotated in 3D projects its client rect and text indicator");

promise_test(async test => {
    const portal = createPortal(test, { portalTransform: "auto rotate3d(0, 1, 0, 40deg)" });
    portal.innerHTML = `<div class="content"><a href="https://example.com">Shop</a></div>`;
    const link = portal.querySelector("a");
    await waitForHostedPromotedChildren(portal, 1);

    const projection = new DOMMatrix().translate(portalCenter.x, portalCenter.y).multiply(perspective).rotateAxisAngle(0, 1, 0, 40).translate(-portalCenter.x, -portalCenter.y);
    const expected = projectRectBounds(projection, { x: 300, y: 210, width: 80, height: 40 });

    const rect = link.getBoundingClientRect();
    assert_approx_equals(rect.left, expected.left, 1.5, "projected left");
    assert_approx_equals(rect.top, expected.top, 1.5, "projected top");
    assert_approx_equals(rect.width, expected.width, 1.5, "projected width");
    assert_approx_equals(rect.height, expected.height, 1.5, "projected height");

    const indicatorRect = indicatorRectForElement(link);
    assertRectInside(indicatorRect, expected, 3, "text indicator is inside portal-transformed link");
}, "A hosted child without its own transform projects through portal-transform");
