// copyTo() of the VideoFrame of a WebGL canvas gives straight alpha values in the requested color
// space, and drawing the frame gives the same values, for every combination of the alpha,
// premultipliedAlpha and drawingBufferColorSpace of the context. Runs in the window and, with
// videoframe-copyto-worker.js, in a worker.

async function testCopyTo(t, { canvasKind, contextType, alpha, premultipliedAlpha, drawingBufferColorSpace, contents })
{
    let canvas = createTestCanvas(canvasKind);
    let gl = canvas.getContext(contextType, { alpha, premultipliedAlpha });
    let frame = null;
    t.add_cleanup(() => {
        frame?.close();
        detachTestCanvas(canvas);
        frame = null;
        gl = null;
        canvas = null;
        collectGarbage();
    });
    assert_not_equals(gl, null, "getContext()");
    gl.drawingBufferColorSpace = drawingBufferColorSpace;
    assert_equals(gl.drawingBufferColorSpace, drawingBufferColorSpace, "drawingBufferColorSpace");

    const [r, g, b, a] = canvasFillColor(contents, premultipliedAlpha);
    gl.clearColor(r, g, b, a);
    gl.clear(gl.COLOR_BUFFER_BIT);
    assert_equals(gl.getError(), gl.NO_ERROR, "getError()");

    frame = new VideoFrame(canvas, { timestamp: 0 });
    // The alpha of a canvas without alpha is ignored, so its colors are what it stores.
    await assertCanvasFrameValues(frame, { colorSpace: drawingBufferColorSpace, isOpaque: !alpha, isPremultiplied: premultipliedAlpha }, contents);
}

for (const canvasKind of copyToCanvasKinds) {
    for (const contextType of ["webgl", "webgl2"]) {
        for (const alpha of [true, false]) {
            for (const premultipliedAlpha of [true, false]) {
                for (const drawingBufferColorSpace of ["srgb", "display-p3", "srgb-linear", "display-p3-linear"]) {
                    for (const contents of copyToContents) {
                        const params = { canvasKind, contextType, alpha, premultipliedAlpha, drawingBufferColorSpace, contents };
                        promise_test(t => testCopyTo(t, params), copyToTestName(params));
                    }
                }
            }
        }
    }
}
