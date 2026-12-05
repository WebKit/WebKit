// copyTo() of new VideoFrame(canvas) for a 2D canvas element and a 2D OffscreenCanvas of every color
// space with the video-formats pattern: the frame copied to its own format gives the values of the
// canvas, and copied to RGBA or BGRA gives the pattern color-managed from the color space of the
// canvas to the requested color space, with straight alpha.

const canvasKinds = ["canvas element", "OffscreenCanvas"];

const slices = {
    "element-default-format": ({ canvasKind, format }) => canvasKind == "canvas element" && !format,
    "element-rgb-format": ({ canvasKind, format }) => canvasKind == "canvas element" && !!format,
    "offscreen-srgb-default-format": ({ canvasKind, frameColorSpace, format }) => canvasKind == "OffscreenCanvas" && frameColorSpace == "srgb" && !format,
    "offscreen-display-p3-default-format": ({ canvasKind, frameColorSpace, format }) => canvasKind == "OffscreenCanvas" && frameColorSpace == "display-p3" && !format,
    "offscreen-display-p3-rgb-format": ({ canvasKind, frameColorSpace, format }) => canvasKind == "OffscreenCanvas" && frameColorSpace == "display-p3" && !!format,
};

async function testCopyTo(t, { canvasKind, frameColorSpace, format, colorSpace })
{
    const { frame, info } = await sharedSource(`${canvasKind} ${frameColorSpace}`, async () => {
        const imageData = patternImageData(frameColorSpace);
        let canvas = createTestCanvas(canvasKind);
        canvas.width = imageData.width;
        canvas.height = imageData.height;
        canvas.getContext("2d", { colorSpace: frameColorSpace }).putImageData(imageData, 0, 0);
        const frame = new VideoFrame(canvas, { timestamp: 0 });
        return {
            frame,
            info: imagePatternInfo(frameColorSpace),
            close() {
                frame.close();
                detachTestCanvas(canvas);
                canvas = null;
            },
        };
    });
    await assertPatternFrameCopyTo(frame, info, "none", format, colorSpace);
}

for (const canvasKind of canvasKinds) {
    for (const frameColorSpace of imageColorSpaces) {
        for (const format of copyToFormats) {
            for (const colorSpace of copyToColorSpaces) {
                const params = { source: "2D canvas", canvasKind, frameColorSpace, format, colorSpace };
                if (isInCopyToSlice(params, slices))
                    promise_test(t => testCopyTo(t, params), copyToTestName(params));
            }
        }
    }
}
