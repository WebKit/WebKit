const exifHeaderSize = 6;
const ifdOffset = 8;
const exifIFDOffset = ifdOffset + 2 + 4 * 12 + 4;
const rationalsOffset = exifIFDOffset + 2 + 2 * 12 + 4;
const tiffSize = rationalsOffset + 16;
const SHORT = 3;
const LONG = 4;
const RATIONAL = 5;

function createEXIF(littleEndian, options)
{
    const { firstIFD = ifdOffset, entryCount, resolutionOffset = rationalsOffset, exifIFD = exifIFDOffset, resolution = [144, 1], preferredSize = 50, size = tiffSize } = options;
    const bytes = new Uint8Array(exifHeaderSize + tiffSize);
    bytes.set([0x45, 0x78, 0x69, 0x66, 0, 0]);
    const view = new DataView(bytes.buffer, exifHeaderSize);
    let position = 0;
    const append16 = value => { view.setUint16(position, value, littleEndian); position += 2; };
    const append32 = value => { view.setUint32(position, value, littleEndian); position += 4; };
    const appendEntry = (tag, type, value) => {
        append16(tag);
        append16(type);
        append32(1);
        if (type === SHORT) {
            append16(value);
            append16(0);
        } else
            append32(value);
    };

    append16(littleEndian ? 0x4949 : 0x4d4d);
    append16(42);
    append32(firstIFD);

    append16(entryCount ?? 4);
    appendEntry(0x11a, RATIONAL, resolutionOffset);
    appendEntry(0x11b, RATIONAL, resolutionOffset);
    appendEntry(0x128, SHORT, 2);
    appendEntry(0x8769, LONG, exifIFD);
    append32(0);

    append16(entryCount ?? 2);
    appendEntry(0xa002, LONG, preferredSize);
    appendEntry(0xa003, LONG, preferredSize);
    append32(0);

    append32(resolution[0]);
    append32(resolution[1]);
    return bytes.subarray(0, exifHeaderSize + size);
}

async function loadImage(sourceSize, exif)
{
    const canvas = document.createElement("canvas");
    canvas.width = sourceSize;
    canvas.height = sourceSize;
    canvas.getContext("2d").fillRect(0, 0, sourceSize, sourceSize);
    const jpeg = await new Promise(resolve => canvas.toBlob(resolve, "image/jpeg"));

    const markerSize = exif.length + 2;
    const image = new Image;
    image.src = URL.createObjectURL(new Blob([jpeg.slice(0, 2), new Uint8Array([0xff, 0xe1, markerSize >> 8, markerSize & 0xff]), exif, jpeg.slice(2)]));
    await image.decode();
    return image;
}

function testSize(name, options, { sourceSize = 100, expectedSize = sourceSize } = {})
{
    for (const littleEndian of [true, false]) {
        promise_test(async () => {
            const image = await loadImage(sourceSize, createEXIF(littleEndian, options));
            assert_equals(image.naturalWidth, expectedSize);
            assert_equals(image.naturalHeight, expectedSize);

            const context = document.createElement("canvas").getContext("2d");
            context.drawImage(image, 0, 0);
            assert_equals(context.getImageData(0, 0, 1, 1).data[3], 255);
        }, `${name} (${littleEndian ? "little" : "big"} endian)`);
    }
}
