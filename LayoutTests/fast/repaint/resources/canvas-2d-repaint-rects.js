// Draws on a canvas at the origin of the page and checks that the repaint rects cover the given rect.
async function checkCanvasRepaintCovers(draw, expectedRect)
{
    if (!window.testRunner || !window.internals)
        return;
    testRunner.dumpAsText();
    testRunner.waitUntilDone();

    const ctx = document.getElementById("canvas").getContext("2d");
    await new Promise(resolve => requestAnimationFrame(() => requestAnimationFrame(resolve)));
    await testRunner.displayAndTrackRepaints();
    draw(ctx);

    const layerTree = internals.layerTreeAsText(document, internals.LAYER_TREE_INCLUDES_REPAINT_RECTS);
    const rects = [...layerTree.matchAll(/\(rect ([-\d.]+) ([-\d.]+) ([-\d.]+) ([-\d.]+)\)/g)].map(match => match.slice(1).map(Number));
    const [x, y, width, height] = expectedRect;
    const covers = rects.some(([rectX, rectY, rectWidth, rectHeight]) => rectX <= x && rectY <= y && rectX + rectWidth >= x + width && rectY + rectHeight >= y + height);
    document.getElementById("result").textContent = covers ? "PASS" : `FAIL: the repaint rects ${JSON.stringify(rects)} do not cover ${JSON.stringify(expectedRect)}`;
    testRunner.notifyDone();
}
