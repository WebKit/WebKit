// A realtime H.264 stream must be encoded and decoded one frame at a time:
// - Each frame's chunk is output by the encoder before the next frame is given to the encoder.
// - Each chunk's frame is output by the decoder before the next chunk is given to the decoder.

const frameCount = 10;
const frameDuration = 33333;
const outputTimeoutMs = 3000;

function waitForOutput(test, output, description)
{
    const timeout = new Promise((resolve, reject) => test.step_timeout(() => reject(`${description} within ${outputTimeoutMs} ms`), outputTimeoutMs));
    return Promise.race([output, timeout]);
}

async function createFrame(width, height, index)
{
    const img = new ImageData(width, height);
    const value = 40 + index * 20;
    for (let j = 0; j < img.data.length; j += 4) {
        img.data[j + 0] = value;
        img.data[j + 1] = 255 - value;
        img.data[j + 2] = 127;
        img.data[j + 3] = 255;
    }
    const bitmap = await createImageBitmap(img);
    const frame = new VideoFrame(bitmap, { timestamp: index * frameDuration });
    bitmap.close();
    return frame;
}

async function encodeRealtime(test, codec, width, height)
{
    const config = {
        codec,
        width,
        height,
        bitrate: 1_000_000,
        framerate: 30,
        latencyMode: "realtime",
    };
    const support = await VideoEncoder.isConfigSupported(config);
    assert_true(support.supported, `${codec} reported as supported by isConfigSupported`);

    const chunks = [];
    let decoderConfig;
    let outputReceived;
    let encoderError;
    const encoder = new VideoEncoder({
        output: (chunk, metadata) => {
            chunks.push(chunk);
            if (metadata?.decoderConfig)
                decoderConfig = metadata.decoderConfig;
            outputReceived?.();
        },
        error: e => {
            encoderError = e;
            outputReceived?.();
        },
    });
    test.add_cleanup(() => {
        if (encoder.state !== "closed")
            encoder.close();
    });
    encoder.configure(config);

    for (let i = 0; i < frameCount; ++i) {
        const frame = await createFrame(width, height, i);
        const output = new Promise(resolve => outputReceived = resolve);
        encoder.encode(frame, { keyFrame: !i });
        frame.close();
        await waitForOutput(test, output, `no chunk output by the encoder for frame ${i}`);

        assert_equals(encoderError, undefined, "no encoder error");
        assert_equals(chunks.length, i + 1, `chunk ${i} is output before frame ${i + 1} is encoded`);
    }
    await encoder.flush();
    encoder.close();

    assert_equals(encoderError, undefined, "no encoder error");
    assert_array_equals(chunks.map(chunk => chunk.timestamp), [...Array(frameCount).keys()].map(i => i * frameDuration), "chunks are output in order");
    assert_not_equals(decoderConfig, undefined, "encoder provides a decoder configuration");
    return { chunks, decoderConfig };
}

// Decoders hold frames unless the SPS signals that frames are not reordered.
// Some low-latency encoders do not do so for Main and High profiles, nor for small Constrained Baseline frames.
function canDecodeWithoutDelay(width, height, isMainOrHighProfile)
{
    if (!self.internals || self.internals.supportsH264LowLatencyEncodingForMainAndHighProfiles())
        return true;
    return !isMainOrHighProfile && width >= 320 && height >= 240;
}

async function testRealtimeEncodeAndDecode(test, codec, width, height, isMainOrHighProfile)
{
    const { chunks, decoderConfig } = await encodeRealtime(test, codec, width, height);

    if (!canDecodeWithoutDelay(width, height, isMainOrHighProfile))
        return;

    const outputs = [];
    let outputReceived;
    let decoderError;
    const decoder = new VideoDecoder({
        output: frame => {
            outputs.push(frame.timestamp);
            frame.close();
            outputReceived?.();
        },
        error: e => {
            decoderError = e;
            outputReceived?.();
        },
    });
    test.add_cleanup(() => {
        if (decoder.state !== "closed")
            decoder.close();
    });
    decoder.configure(decoderConfig);

    for (let i = 0; i < chunks.length; ++i) {
        const output = new Promise(resolve => outputReceived = resolve);
        decoder.decode(chunks[i]);
        await waitForOutput(test, output, `no frame output by the decoder for chunk ${i}`);

        assert_equals(decoderError, undefined, "no decoder error");
        assert_equals(outputs.length, i + 1, `frame ${i} is output before chunk ${i + 1} is decoded`);
    }
    await decoder.flush();
    decoder.close();

    assert_equals(decoderError, undefined, "no decoder error");
    assert_array_equals(outputs, chunks.map(chunk => chunk.timestamp), "frames are output in order");
}

const profiles = [
    { name: "Constrained Baseline", codec: "avc1.42E01F", isMainOrHighProfile: false },
    { name: "Main", codec: "avc1.4D0028", isMainOrHighProfile: true },
    { name: "High", codec: "avc1.640028", isMainOrHighProfile: true },
];
const sizes = [
    { width: 320, height: 240 },
    { width: 64, height: 64 },
];

for (const { width, height } of sizes) {
    for (const { name, codec, isMainOrHighProfile } of profiles)
        promise_test(t => testRealtimeEncodeAndDecode(t, codec, width, height, isMainOrHighProfile), `H.264 ${name} ${width}x${height} with latencyMode=realtime encodes and decodes without delay`);
}
