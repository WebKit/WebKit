// Shared by the tests of copyTo() of the VideoFrames of the video-formats pattern: decoded, played,
// captured or made in the page. Checks the size, the layout and the values of copyTo() of a frame of
// the pattern, to the format of the frame and to RGB formats in every color space, shares the source
// of the frame among the variants that copy it, and makes the images of the pattern that the frames of
// ImageBitmaps and 2D canvases are made from.
//
// Needs video-formats-manifest.js, video-formats-test-utils.js and videoframe-copyto-utilities.js.

// The Kr and Kb of the matrices of the manifest and of VideoColorSpaceInit.
const yCbCrMatrixCoefficients = {
    "bt601": [0.299, 0.114],
    "smpte170m": [0.299, 0.114],
    "bt470bg": [0.299, 0.114],
    "bt709": [0.2126, 0.0722],
    "bt2020": [0.2627, 0.0593],
    "bt2020-ncl": [0.2627, 0.0593],
    "smpte240m": [0.212, 0.087],
};

// The planes of a Y'CbCr VideoPixelFormat: [{ name, components, subsampling: [x, y] }] and the bit
// depth of its samples, or null for an RGB format.
function yCbCrFormatDescription(format)
{
    if (format == "NV12")
        return { bitDepth: 8, planes: [{ name: "Y", components: ["Y"], subsampling: [1, 1] }, { name: "UV", components: ["Cb", "Cr"], subsampling: [2, 2] }] };
    const match = /^I4(20|22|44)(A?)(?:P(10|12))?$/.exec(format);
    if (!match)
        return null;
    const subsampling = { "20": [2, 2], "22": [2, 1], "44": [1, 1] }[match[1]];
    const planes = [
        { name: "Y", components: ["Y"], subsampling: [1, 1] },
        { name: "U", components: ["Cb"], subsampling },
        { name: "V", components: ["Cr"], subsampling },
    ];
    if (match[2])
        planes.push({ name: "A", components: ["A"], subsampling: [1, 1] });
    return { bitDepth: match[3] ? Number(match[3]) : 8, planes };
}

// The Y'CbCr code values of bitDepth bits of a color, from its R'G'B' on the 8-bit scale. RGB-coded
// frames (matrix "rgb") store G, B and R in the Y, Cb and Cr planes.
function expectedYCbCr(rgb, matrix, fullRange, bitDepth)
{
    const maximum = 2 ** bitDepth - 1;
    const [r, g, b] = rgb.map(value => Math.min(Math.max(value / 255, 0), 1));
    if (matrix == "rgb")
        return [g, b, r].map(value => value * maximum);
    const [kr, kb] = yCbCrMatrixCoefficients[matrix];
    const y = kr * r + (1 - kr - kb) * g + kb * b;
    const cb = (b - y) / (2 * (1 - kb));
    const cr = (r - y) / (2 * (1 - kr));
    if (fullRange)
        return [y * maximum, (maximum + 1) / 2 + cb * maximum, (maximum + 1) / 2 + cr * maximum];
    const scale = 2 ** (bitDepth - 8);
    return [(16 + 219 * y) * scale, (128 + 224 * cb) * scale, (128 + 224 * cr) * scale];
}

// The transform of the pixels of a frame of a pattern shown with displayTransform: the display
// transform less the rotation and flip of the frame, which copyTo() does not apply.
function pixelTransform(frame, displayTransform)
{
    const frameTransform = VideoFormats.transformFromRotationAndFlip(frame.rotation ?? 0, frame.flip ?? false);
    const transform = VideoFormats.transformNames.find(name => VideoFormats.composeTransforms(name, frameTransform) == displayTransform);
    assert_not_equals(transform, undefined, `pixel transform of a frame with rotation ${frame.rotation} and flip ${frame.flip}`);
    return transform;
}

function assertVisibleSize(frame, expectedSize)
{
    assert_equals(`${frame.visibleRect.width}x${frame.visibleRect.height}`, `${expectedSize.width}x${expectedSize.height}`, "visibleRect size");
}

// Copies the frame to its own format with the options, and returns the planes: { name: { data, offset,
// stride, width, height, bytesPerSample, samplesPerPixel } }. Fails when the layout does not have one
// plane of the size of the visible rectangle within the buffer per plane of the format.
async function copyToPlanes(frame, description, colorSpace)
{
    const options = copyToOptions(undefined, colorSpace);
    const buffer = new Uint8Array(frame.allocationSize(options));
    const layout = await frame.copyTo(buffer, options);
    assert_equals(layout.length, description.planes.length, "number of planes");
    const bytesPerSample = description.bitDepth > 8 ? 2 : 1;
    const planes = { };
    description.planes.forEach((plane, i) => {
        const width = Math.ceil(frame.visibleRect.width / plane.subsampling[0]);
        const height = Math.ceil(frame.visibleRect.height / plane.subsampling[1]);
        const rowBytes = width * plane.components.length * bytesPerSample;
        assert_greater_than_equal(layout[i].stride, rowBytes, `stride of the ${plane.name} plane`);
        assert_less_than_equal(layout[i].offset + layout[i].stride * (height - 1) + rowBytes, buffer.byteLength, `end of the ${plane.name} plane`);
        planes[plane.name] = { ...plane, data: new DataView(buffer.buffer), offset: layout[i].offset, stride: layout[i].stride, width, height, bytesPerSample };
    });
    return planes;
}

// The average of a component of a plane over rect, in pixels of the frame.
function samplePlane(plane, component, rect)
{
    const index = plane.components.indexOf(component);
    const x0 = Math.floor(rect.x / plane.subsampling[0]);
    const y0 = Math.floor(rect.y / plane.subsampling[1]);
    const x1 = Math.max(Math.floor((rect.x + rect.w) / plane.subsampling[0]), x0 + 1);
    const y1 = Math.max(Math.floor((rect.y + rect.h) / plane.subsampling[1]), y0 + 1);
    let sum = 0;
    for (let y = y0; y < y1; ++y) {
        for (let x = x0; x < x1; ++x) {
            const offset = plane.offset + y * plane.stride + (x * plane.components.length + index) * plane.bytesPerSample;
            sum += plane.bytesPerSample == 2 ? plane.data.getUint16(offset, true) : plane.data.getUint8(offset);
        }
    }
    return sum / ((x1 - x0) * (y1 - y0));
}

// Checks copyTo() of a frame to its own Y'CbCr format: the code values of every patch, against the
// Y'CbCr of its native values with the matrix and range of the frame, and the alpha plane. The
// tolerance is on the 8-bit scale.
async function assertYCbCrPatches(frame, description, colorSpace, patches, { matrix, fullRange, tolerance })
{
    const planes = await copyToPlanes(frame, description, colorSpace);
    const scale = 2 ** (description.bitDepth - 8);
    const maximum = 2 ** description.bitDepth - 1;
    const mismatches = [];
    for (const patch of patches) {
        if (!patch.expected)
            continue;
        const expected = { A: patch.expected[3] * maximum / 255 };
        if (patch.checkColor)
            [expected.Y, expected.Cb, expected.Cr] = expectedYCbCr(patch.expected, matrix, fullRange, description.bitDepth);
        const observed = { };
        let isMismatch = false;
        for (const plane of Object.values(planes)) {
            for (const component of plane.components) {
                if (expected[component] === undefined)
                    continue;
                observed[component] = samplePlane(plane, component, patch.rect);
                if (Math.abs(observed[component] - expected[component]) > tolerance * scale)
                    isMismatch = true;
            }
        }
        if (isMismatch) {
            const format = values => Object.keys(observed).map(component => `${component} ${Math.round(values[component])}`).join(" ");
            mismatches.push(`${patch.cell} at ${patch.rect.x},${patch.rect.y}: ${format(observed)}, expected ${format(expected)}`);
        }
    }
    assert_equals(mismatches.join("; "), "");
}

// The color space of the expected values of the manifest for a copyTo() colorSpace.
function managedValuesName(colorSpace)
{
    return colorSpace == "display-p3" ? "displayP3" : "srgb";
}

function assertNoMismatch(failures)
{
    assert_equals(failures.join("; "), "");
}

// Checks copyTo() of a frame without a format: a frame without a format cannot be copied to its
// format, a frame of a Y'CbCr format gives the code values of its pattern, and a frame of an RGB
// format gives the values it stores, without conversion to colorSpace.
async function assertCopyToNativeFormat(frame, info, transform, colorSpace)
{
    if (!frame.format) {
        assert_throws_dom("NotSupportedError", () => frame.allocationSize(copyToOptions(undefined, colorSpace)), "allocationSize()");
        let error = null;
        await frame.copyTo(new Uint8Array(4), copyToOptions(undefined, colorSpace)).catch(e => { error = e; });
        assert_equals(error?.name, "NotSupportedError", "copyTo() of a frame without a format");
        return;
    }
    const patches = VideoFormats.expectedPatches(info, { transform });
    const tolerance = VideoFormats.defaultTolerance(info);
    const description = yCbCrFormatDescription(frame.format);
    if (!description) {
        const readback = await copyToReadback(frame, undefined, colorSpace);
        assertNoMismatch(VideoFormats.comparePatches(readback, patches, { tolerance }));
        return;
    }
    // A video without range tags is decoded as video range.
    await assertYCbCrPatches(frame, description, colorSpace, patches, { matrix: info.matrix, fullRange: info.range == "pc", tolerance });
}

// Checks the values of copyTo() of a frame of PQ or HLG to an RGB format. The manifest has no
// color-managed values for these transfers, as what they give in an SDR color space depends on the
// tone mapping of the platform. So the values are not compared, but they have to be those of the
// pattern: opaque, the grays neutral and in order, and the primaries the largest component.
function assertPlausiblePatches(readback, info, transform)
{
    const observed = { };
    for (const patch of VideoFormats.expectedPatches(info, { transform }))
        observed[patch.cell] = VideoFormats.samplePatch(readback, patch.rect);
    const failures = [];
    const describe = cell => `${cell} ${VideoFormats.formatValue(observed[cell])}`;
    for (const [cell, value] of Object.entries(observed)) {
        if (Math.abs(value[3] - 255) > 2)
            failures.push(`${describe(cell)} is not opaque`);
    }
    // At frame 0 the counter bits are black.
    const grays = ["bit0", "gray16", "gray128", "gray235", "white"];
    const neutralTolerance = VideoFormats.defaultTolerance(info, "srgb");
    for (const cell of grays) {
        const [r, g, b] = observed[cell];
        if (Math.max(r, g, b) - Math.min(r, g, b) > neutralTolerance)
            failures.push(`${describe(cell)} is not neutral`);
    }
    const luma = cell => (observed[cell][0] + observed[cell][1] + observed[cell][2]) / 3;
    for (let i = 1; i < grays.length; ++i) {
        if (luma(grays[i]) < luma(grays[i - 1]))
            failures.push(`${describe(grays[i])} is darker than ${describe(grays[i - 1])}`);
    }
    if (luma("gray128") - luma("gray16") < 32)
        failures.push(`${describe("gray128")} is not lighter than ${describe("gray16")}`);
    for (const [cell, component] of [["red", 0], ["green", 1], ["blue", 2]]) {
        const value = observed[cell];
        if ([0, 1, 2].some(other => other != component && value[component] - value[other] < 64))
            failures.push(`${component} is not the largest component of ${describe(cell)}`);
    }
    assertNoMismatch(failures);
}

// Checks copyTo() of a frame of the pattern of the video-formats manifest. info is the manifest entry of
// the frame's video, or the info of a pattern frame made in the page. displayTransform is the transform
// the frame is shown with (info.transform for a played video, "none" for a decoded one). format is
// undefined for the format of the frame. The values of a copy to an RGB format are the values of the
// manifest color-managed to colorSpace, with straight alpha.
async function assertPatternFrameCopyTo(frame, info, displayTransform, format, colorSpace)
{
    const transform = pixelTransform(frame, displayTransform);
    assertVisibleSize(frame, VideoFormats.transformedSize(transform, info.width, info.height));
    if (!format) {
        await assertCopyToNativeFormat(frame, info, transform, colorSpace);
        return;
    }
    const readback = await copyToReadback(frame, format, colorSpace);
    if (info.managed == "measured") {
        assertPlausiblePatches(readback, info, transform);
        return;
    }
    const valuesName = managedValuesName(colorSpace);
    const patches = VideoFormats.expectedPatches(info, { colorSpace: valuesName, transform });
    assertNoMismatch(VideoFormats.comparePatches(readback, patches, { tolerance: VideoFormats.defaultTolerance(info, valuesName) }));
}

// The color spaces of the ImageBitmaps and 2D canvases of the pattern.
const imageColorSpaces = ["srgb", "display-p3"];

// The info of the pattern of an RGBA image of the color space, with alpha.
function imagePatternInfo(colorSpace)
{
    return VideoFormats.patternFrameInfo("RGBA", { colorSpace: { primaries: colorSpace == "display-p3" ? "smpte432" : "bt709", transfer: "iec61966-2-1" } });
}

// An ImageData of the color space with the pattern and its alpha.
function patternImageData(colorSpace)
{
    const layout = VideoFormats.manifest.layouts.v3;
    const imageData = new ImageData(layout.width, layout.height, { colorSpace });
    for (const cell of layout.cells) {
        // At frame 0 the counter bits are black.
        const color = VideoFormats.manifest.colors[cell.name] ?? VideoFormats.manifest.colors.black;
        const alpha = VideoFormats.manifest.alpha[cell.name] ?? 255;
        for (let y = cell.y; y < cell.y + cell.h; ++y) {
            for (let x = cell.x; x < cell.x + cell.w; ++x)
                imageData.data.set([...color, alpha], (y * layout.width + x) * 4);
        }
    }
    return imageData;
}

// The source of the frame of the variants that run one after the other with the same key, created by
// the first of them: { frame, close() }. A source is closed when a variant of another key or the end of
// the test needs it no more.
let sharedCopyToSource = null;

function releaseSharedCopyToSource()
{
    const source = sharedCopyToSource;
    sharedCopyToSource = null;
    if (!source)
        return Promise.resolve();
    return source.promise.then(value => value.close(), () => { }).then(collectGarbage);
}

async function sharedSource(key, create)
{
    if (sharedCopyToSource?.key !== key) {
        await releaseSharedCopyToSource();
        sharedCopyToSource = { key, promise: create() };
    }
    return sharedCopyToSource.promise;
}

add_completion_callback(releaseSharedCopyToSource);
