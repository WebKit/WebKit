// Shared by the tests of copyTo() of a VideoFrame. Reads the frame with copyTo() and names the test
// variants, in a window or in a worker. For the tests of copyTo() and drawing of the VideoFrame of a
// canvas filled with one color, also computes the values that copyTo() and drawing the frame give.

// The color is in the gamut of both sRGB and Display P3 when it is in any of the color spaces of the
// canvases, so that no conversion clips it.
const canvasFrameColor = [0.8, 0.5, 0.3];
// The least tolerance of the values of the frames, for the differences of the conversions of the
// platforms. canvasFramePixelTolerance() widens it per channel by the error of the stored 8-bit values.
const canvasFrameTolerance = 2;
const copyToContents = ["opaque", "translucent"];
const copyToContentsAlpha = { "opaque": 1, "translucent": 0.6 };
const copyToFormats = [undefined, "RGBA", "BGRA"];
const copyToColorSpaces = ["srgb", "display-p3"];
// The canvas kinds of the variants that run in this context. The test page runs the window variants,
// and runs the worker variants with videoframe-copyto-worker.js.
const copyToCanvasKinds = self.document ? ["canvas element", "OffscreenCanvas"] : ["worker OffscreenCanvas"];

const xyzFromLinear = {
    "srgb": [
        [0.41239079926595934, 0.357584339383878, 0.1804807884018343],
        [0.21263900587151027, 0.715168678767756, 0.07219231536073371],
        [0.01933081871559182, 0.11919477979462598, 0.9505321522496607],
    ],
    "display-p3": [
        [0.4865709486482162, 0.26566769316909306, 0.1982172852343625],
        [0.2289745640697488, 0.6917385218365064, 0.079286914093745],
        [0, 0.04511338185890264, 1.043944368900976],
    ],
};
const linearFromXYZ = {
    "srgb": [
        [3.2409699419045226, -1.537383177570094, -0.4986107602930034],
        [-0.9692436362808796, 1.8759675015077202, 0.04155505740717559],
        [0.05563007969699366, -0.20397695888897652, 1.0569715142428786],
    ],
    "display-p3": [
        [2.4934969119414254, -0.9313836179191239, -0.40271078445071684],
        [-0.8294889695615747, 1.7626640603183463, 0.023624685841943577],
        [0.03584583024378447, -0.07617238926804182, 0.9568845240076872],
    ],
};

function srgbToLinear(value)
{
    return value <= 0.04045 ? value / 12.92 : Math.pow((value + 0.055) / 1.055, 2.4);
}

function linearToSRGB(value)
{
    return value <= 0.0031308 ? value * 12.92 : 1.055 * Math.pow(value, 1 / 2.4) - 0.055;
}

function multiply(matrix, vector)
{
    return matrix.map(row => row[0] * vector[0] + row[1] * vector[1] + row[2] * vector[2]);
}

// Converts a color of a canvas color space, such as "display-p3-linear", to "srgb" or "display-p3".
function convertColor(rgb, sourceColorSpace, destinationColorSpace)
{
    const isLinear = sourceColorSpace.endsWith("-linear");
    const sourcePrimaries = sourceColorSpace.startsWith("display-p3") ? "display-p3" : "srgb";
    let linear = isLinear ? rgb : rgb.map(srgbToLinear);
    if (sourcePrimaries != destinationColorSpace)
        linear = multiply(linearFromXYZ[destinationColorSpace], multiply(xyzFromLinear[sourcePrimaries], linear));
    return linear.map(linearToSRGB);
}

function to8Bit(value)
{
    return Math.round(Math.min(Math.max(value, 0), 1) * 255);
}

// The values the canvas is filled with: canvasFrameColor with the alpha of the contents,
// premultiplied when the canvas stores premultiplied colors.
function canvasFillColor(contents, isPremultiplied)
{
    const alpha = copyToContentsAlpha[contents];
    const color = canvasFrameColor.map(value => isPremultiplied ? value * alpha : value);
    return [...color, alpha];
}

// Returns the straight alpha 8-bit RGBA values of the frame of a canvas filled by canvasFillColor(), in
// destinationColorSpace. The colors of an opaque canvas are what it stores, as its alpha is ignored.
function expectedCanvasFramePixel(canvas, contents, destinationColorSpace)
{
    const alpha = to8Bit(copyToContentsAlpha[contents]);
    const stored = canvasFillColor(contents, canvas.isPremultiplied).slice(0, 3).map(to8Bit);
    let rgb;
    if (canvas.isOpaque || !canvas.isPremultiplied)
        rgb = stored.map(value => value / 255);
    else
        rgb = stored.map(value => Math.min(Math.round(value * 255 / alpha), 255) / 255);
    const converted = convertColor(rgb, canvas.colorSpace, destinationColorSpace).map(to8Bit);
    return [...converted, canvas.isOpaque ? 255 : alpha];
}

// Returns the per channel tolerance of the values of expectedCanvasFramePixel(). The canvas stores a
// component of the fill color as either of the two 8-bit codes nearest to it, as the conversion to
// fixed point of OpenGL ES 3.0 section 2.1.6.2, which clearing uses (section 4.2.3), allows. When the
// frame is unpremultiplied, the stored codes are scaled by 255 / alpha, and the unpremultiplied values
// are rounded to 8 bits. The tolerance is the largest difference of these values converted to
// destinationColorSpace from the expected value, plus half a code for the rounding of the result, and
// at least canvasFrameTolerance. So it is canvasFrameTolerance for opaque contents, and wider where
// unpremultiplying and the conversion amplify the error of the stored values.
function canvasFramePixelTolerance(canvas, contents, destinationColorSpace)
{
    const alpha = to8Bit(copyToContentsAlpha[contents]);
    const exact = canvasFillColor(contents, canvas.isPremultiplied).slice(0, 3).map(value => value * 255);
    const isUnpremultiplied = !canvas.isOpaque && canvas.isPremultiplied && alpha < 255;
    const scale = isUnpremultiplied ? 255 / alpha : 1;
    const rounding = isUnpremultiplied ? 0.5 : 0;
    const ranges = exact.map(value => [Math.floor(value) * scale - rounding, Math.ceil(value) * scale + rounding].map(value => Math.min(Math.max(value, 0), 255)));
    const expected = expectedCanvasFramePixel(canvas, contents, destinationColorSpace);
    const tolerance = [canvasFrameTolerance, canvasFrameTolerance, canvasFrameTolerance];
    // Each converted channel is monotonic in each channel, so its extremes are at the corners of the ranges.
    for (let corner = 0; corner < 8; ++corner) {
        const rgb = ranges.map((range, i) => range[(corner >> i) & 1] / 255);
        const converted = convertColor(rgb, canvas.colorSpace, destinationColorSpace).map(value => Math.min(Math.max(value, 0), 1) * 255);
        converted.forEach((value, i) => tolerance[i] = Math.max(tolerance[i], Math.abs(value - expected[i]) + 0.5));
    }
    return [...tolerance, canvasFrameTolerance];
}

// The options of copyTo() for the format, or for the format of the frame when format is undefined.
function copyToOptions(format, colorSpace)
{
    const options = { colorSpace };
    if (format)
        options.format = format;
    return options;
}

// Copies the visible rectangle of the frame with copyTo() to an RGB format, or to the format of the
// frame when format is undefined and it is an RGB format. Returns the copy as a readback, { width,
// height, data } with the pixels as RGBA, and the layout copyTo() returned. Fails when the layout is
// not that of one plane of the size of the visible rectangle within the buffer.
async function copyToReadback(frame, format, colorSpace)
{
    const options = copyToOptions(format, colorSpace);
    const buffer = new Uint8Array(frame.allocationSize(options));
    const layout = await frame.copyTo(buffer, options);
    const width = frame.visibleRect.width;
    const height = frame.visibleRect.height;
    assert_equals(layout.length, 1, "number of planes");
    assert_greater_than_equal(layout[0].stride, width * 4, "stride");
    assert_less_than_equal(layout[0].offset + layout[0].stride * (height - 1) + width * 4, buffer.byteLength, "end of the plane");
    const isBGR = (format ?? frame.format).startsWith("BGR");
    const data = new Uint8Array(width * height * 4);
    for (let y = 0; y < height; ++y) {
        for (let x = 0; x < width; ++x) {
            const source = layout[0].offset + y * layout[0].stride + x * 4;
            const destination = (y * width + x) * 4;
            data[destination] = buffer[source + (isBGR ? 2 : 0)];
            data[destination + 1] = buffer[source + 1];
            data[destination + 2] = buffer[source + (isBGR ? 0 : 2)];
            data[destination + 3] = buffer[source + 3];
        }
    }
    return { width, height, data, layout };
}

// Reads the pixel at (1, 1) with copyTo(), as RGBA.
async function copyToPixel(frame, format, colorSpace)
{
    const readback = await copyToReadback(frame, format, colorSpace);
    const offset = (readback.width + 1) * 4;
    return Array.from(readback.data.subarray(offset, offset + 4));
}

// Reads the pixel at (1, 1) of the frame drawn into a 2D canvas of the color space.
function drawnPixel(frame, colorSpace)
{
    const canvas = new OffscreenCanvas(frame.displayWidth, frame.displayHeight);
    const context = canvas.getContext("2d", { colorSpace });
    context.drawImage(frame, 0, 0);
    return Array.from(context.getImageData(1, 1, 1, 1, { colorSpace }).data);
}

function pixelMatches(actual, expected, tolerance)
{
    return actual.length == expected.length && actual.every((value, i) => Math.abs(value - expected[i]) <= tolerance[i]);
}

// Checks that copyTo() of the frame, with every format and color space, and drawing the frame into a
// 2D canvas of every color space give the values of the canvas. canvas is { colorSpace, isOpaque,
// isPremultiplied }. Fails with all the reads that do not give the expected values.
async function assertCanvasFrameValues(frame, canvas, contents)
{
    const mismatches = [];
    for (const colorSpace of copyToColorSpaces) {
        const expected = expectedCanvasFramePixel(canvas, contents, colorSpace);
        const tolerance = canvasFramePixelTolerance(canvas, contents, colorSpace);
        for (const format of copyToFormats) {
            const actual = await copyToPixel(frame, format, colorSpace);
            if (!pixelMatches(actual, expected, tolerance))
                mismatches.push(`copyTo({ format: ${format ?? "default"}, colorSpace: ${colorSpace} }) gave ${actual}, expected ${expected}`);
        }
        const actual = drawnPixel(frame, colorSpace);
        if (!pixelMatches(actual, expected, tolerance))
            mismatches.push(`drawImage() to a ${colorSpace} canvas gave ${actual}, expected ${expected}`);
    }
    assert_equals(mismatches.join("; "), "");
}

// Returns a 4x4 canvas of the kind. A canvas element is attached to the document.
function createTestCanvas(canvasKind)
{
    if (canvasKind != "canvas element")
        return new OffscreenCanvas(4, 4);
    const canvas = document.createElement("canvas");
    canvas.width = 4;
    canvas.height = 4;
    document.body.appendChild(canvas);
    return canvas;
}

// Detaches a canvas element from the document. The caller drops its references to the canvas and its
// context before it calls collectGarbage().
function detachTestCanvas(canvas)
{
    if (canvas?.remove)
        canvas.remove();
}

function collectGarbage()
{
    if (self.gc)
        self.gc();
}

// A test whose variants have known failures of different causes is split into pages that each run a
// slice of its variants, so that each cause fails its own pages. slices is { name: isInSlice(params) }.
// A slice page sets copyToSlice to the name of its slice before the scripts of the test, and runs the
// variants of the first slice that has them. The page of the test that sets no slice runs the variants
// that are in no slice. So every variant runs in exactly one page.
function copyToSliceName(params, slices)
{
    return Object.keys(slices).find(name => slices[name](params)) ?? null;
}

function isInCopyToSlice(params, slices)
{
    if (self.copyToSlice && !(self.copyToSlice in slices))
        throw new Error(`unknown slice ${self.copyToSlice}`);
    return copyToSliceName(params, slices) === (self.copyToSlice ?? null);
}

// Names a variant by its parameters, the first one as the label: { canvasKind: "canvas element",
// format: "bgra8unorm", alphaMode: "opaque" } is "canvas element: format bgra8unorm, alphaMode opaque".
// An undefined value is "default".
function copyToTestName(params)
{
    const [[, label], ...variant] = Object.entries(params);
    return `${label}: ${variant.map(([name, value]) => `${name} ${value ?? "default"}`).join(", ")}`;
}
