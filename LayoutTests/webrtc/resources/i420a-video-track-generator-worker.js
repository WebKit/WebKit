// Writes solid-colour frames to a VideoTrackGenerator and transfers the resulting track to the
// page. The page asks for frames by posting { format: "I420" | "I420A", count, width, height }.
// The worker replies with { written } once all of them have been written to the generator.
const luma = 0x40;
const chroma = 0x80;

function createFrame(format, width, height, timestamp)
{
    const ySize = width * height;
    const uvSize = (width / 2) * (height / 2);
    const hasAlpha = format === "I420A";
    const data = new Uint8Array(ySize + 2 * uvSize + (hasAlpha ? ySize : 0));
    data.fill(luma, 0, ySize);
    data.fill(chroma, ySize, ySize + 2 * uvSize);
    if (hasAlpha)
        data.fill(0xFF, ySize + 2 * uvSize);
    return new VideoFrame(data, { format, codedWidth: width, codedHeight: height, timestamp });
}

const generator = new VideoTrackGenerator();
const writer = generator.writable.getWriter();
self.postMessage({ track: generator.track }, [generator.track]);

let frameIndex = 0;
self.onmessage = async event => {
    const { format, count, width, height } = event.data;
    for (let index = 0; index < count; ++index) {
        await writer.write(createFrame(format, width, height, frameIndex * 33333));
        ++frameIndex;
    }
    self.postMessage({ written: count });
};
