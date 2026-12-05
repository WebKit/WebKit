// copyTo() of a VideoFrame of the mock camera from MediaStreamTrackProcessor, for every orientation
// of the camera: the frame copied to its own format gives the code values of the boxes the camera
// draws, and copied to RGBA or BGRA gives the colors of the boxes in the requested color space. The
// camera draws the boxes in sRGB, and the frame carries the orientation as its rotation, which
// copyTo() does not apply.

const cameraSize = { width: 640, height: 480 };

const slices = {
    // The copies to RGBA and BGRA in Display P3.
    "display-p3-rgb-format": ({ format, colorSpace }) => !!format && colorSpace == "display-p3",
};

// The boxes of the mock camera in the pixels of a frame of the transform: [{ color, rect }].
function cameraBoxes(transform)
{
    return VideoFormats.mockCameraBoxes(cameraSize.width, cameraSize.height).map(({ color, x, y }) => {
        const rect = VideoFormats.mapRect(transform, cameraSize.width, cameraSize.height, { x: x - 4, y: y - 4, w: 8, h: 8 });
        return { color, rect: { x: Math.round(rect.x), y: Math.round(rect.y), w: rect.w, h: rect.h } };
    });
}

function boxName(color)
{
    return `box (${color})`;
}

async function assertCameraFrameCopyTo(frame, angle, format, colorSpace)
{
    const transform = pixelTransform(frame, VideoFormats.mockCameraExpectedTransform(angle));
    assertVisibleSize(frame, VideoFormats.transformedSize(transform, cameraSize.width, cameraSize.height));
    const tolerance = 3;
    const boxes = cameraBoxes(transform);
    const description = !format && frame.format ? yCbCrFormatDescription(frame.format) : null;
    if (description) {
        // The Y'CbCr of a color with components of 0 and 255 is that of its R'G'B' with any transfer
        // function, so only the values of these boxes are known without the conversion of the camera.
        const patches = boxes.filter(({ color }) => color.every(value => value == 0 || value == 255)).map(({ color, rect }) => {
            return { cell: boxName(color), rect, expected: [...color, 255], checkColor: true };
        });
        await assertYCbCrPatches(frame, description, colorSpace, patches, { matrix: frame.colorSpace.matrix, fullRange: frame.colorSpace.fullRange, tolerance });
        return;
    }
    if (!format && !frame.format) {
        await assertCopyToNativeFormat(frame, null, transform, colorSpace);
        return;
    }
    // The format of the frame gives the values it stores, which are the sRGB colors of the boxes.
    const valuesName = format ? managedValuesName(colorSpace) : "srgb";
    const patches = boxes.map(({ color, rect }) => {
        const expected = valuesName == "srgb" ? color : VideoFormats.manageColor(color, "bt709", "iec61966-2-1", valuesName);
        return { cell: boxName(color), rect, expected: [...expected, 255], checkColor: true };
    });
    const readback = await copyToReadback(frame, format, colorSpace);
    assertNoMismatch(VideoFormats.comparePatches(readback, patches, { tolerance: format ? tolerance + 2 : tolerance }));
}

async function testCopyTo(t, { orientation, format, colorSpace })
{
    const { frame } = await sharedSource(orientation, async () => {
        const stream = await VideoFormats.getMockCameraStream(orientation, cameraSize);
        const frame = await VideoFormats.trackProcessorFrame(stream.getVideoTracks()[0]);
        return { frame, close() { frame.close(); } };
    });
    await assertCameraFrameCopyTo(frame, orientation, format, colorSpace);
}

for (const orientation of [0, 90, 180, 270]) {
    for (const format of copyToFormats) {
        for (const colorSpace of copyToColorSpaces) {
            const params = { orientation, format, colorSpace };
            if (isInCopyToSlice(params, slices))
                promise_test(t => testCopyTo(t, params), copyToTestName({ source: "camera", ...params }));
        }
    }
}
