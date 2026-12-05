// copyTo() of new VideoFrame(buffer, init) for a buffer of the video-formats pattern of every format
// with every color space: the frame copied to its own format gives the values of the buffer, and
// copied to RGBA or BGRA gives the pattern color-managed from the color space of the buffer to the
// requested color space.

const bufferFormats = ["I420", "I420A", "NV12", "RGBA", "RGBX", "BGRA", "BGRX"];
// The color spaces of the buffers. The matrix and range apply to the Y'CbCr formats, and the RGB formats
// have the matrix "rgb" and full range.
const bufferColorSpaces = {
    "srgb": { primaries: "bt709", transfer: "iec61966-2-1", matrix: "bt709", fullRange: true },
    "display-p3": { primaries: "smpte432", transfer: "iec61966-2-1", matrix: "bt709", fullRange: true },
    "bt709": { primaries: "bt709", transfer: "bt709", matrix: "bt709", fullRange: false },
    "bt601": { primaries: "smpte170m", transfer: "smpte170m", matrix: "smpte170m", fullRange: false },
    "bt2020": { primaries: "bt2020", transfer: "bt709", matrix: "bt2020-ncl", fullRange: false },
};

function isRGBFormat(format)
{
    return format.startsWith("RGB") || format.startsWith("BGR");
}

const slices = {
    // The frames of the RGB buffers copied without a format.
    "rgb-default-format": ({ frameFormat, format }) => isRGBFormat(frameFormat) && !format,
};

function bufferColorSpace(format, name)
{
    const colorSpace = { ...bufferColorSpaces[name] };
    if (isRGBFormat(format)) {
        colorSpace.matrix = "rgb";
        colorSpace.fullRange = true;
    }
    return colorSpace;
}

async function testCopyTo(t, { frameFormat, frameColorSpace, format, colorSpace })
{
    const { frame, info } = await sharedSource(`${frameFormat} ${frameColorSpace}`, async () => {
        const { frame, info } = VideoFormats.createPatternFrame(frameFormat, { colorSpace: bufferColorSpace(frameFormat, frameColorSpace) });
        return { frame, info, close() { frame.close(); } };
    });
    await assertPatternFrameCopyTo(frame, info, "none", format, colorSpace);
}

for (const frameFormat of bufferFormats) {
    for (const frameColorSpace of Object.keys(bufferColorSpaces)) {
        for (const format of copyToFormats) {
            for (const colorSpace of copyToColorSpaces) {
                const params = { source: "buffer", frameFormat, frameColorSpace, format, colorSpace };
                if (isInCopyToSlice(params, slices))
                    promise_test(t => testCopyTo(t, params), copyToTestName(params));
            }
        }
    }
}
