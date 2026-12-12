// A realtime H.264 stream must decode one chunk at a time: each chunk's frame is output before the next chunk is given to the decoder.

const width = 320;
const height = 240;
const frameCount = 10;
const frameDuration = 33333;

async function encodeRealtime(codec)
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
    let encoderError;
    const encoder = new VideoEncoder({
        output: (chunk, metadata) => {
            chunks.push(chunk);
            if (metadata?.decoderConfig)
                decoderConfig = metadata.decoderConfig;
        },
        error: e => encoderError = e,
    });
    encoder.configure(config);

    const img = new ImageData(width, height);
    for (let i = 0; i < frameCount; ++i) {
        const value = 40 + i * 20;
        for (let j = 0; j < img.data.length; j += 4) {
            img.data[j + 0] = value;
            img.data[j + 1] = 255 - value;
            img.data[j + 2] = 127;
            img.data[j + 3] = 255;
        }
        const bitmap = await createImageBitmap(img);
        const frame = new VideoFrame(bitmap, { timestamp: i * frameDuration });
        encoder.encode(frame, { keyFrame: !i });
        frame.close();
        bitmap.close();
    }
    await encoder.flush();
    encoder.close();

    assert_equals(encoderError, undefined, "no encoder error");
    assert_equals(chunks.length, frameCount, "every frame is encoded");
    assert_not_equals(decoderConfig, undefined, "encoder provides a decoder configuration");
    return { chunks, decoderConfig };
}

async function testRealtimeDecode(codec)
{
    const { chunks, decoderConfig } = await encodeRealtime(codec);

    const outputs = [];
    let outputReceived;
    let decoderError;
    const decoder = new VideoDecoder({
        output: frame => {
            outputs.push(frame.timestamp);
            frame.close();
            outputReceived?.();
        },
        error: e => decoderError = e,
    });
    decoder.configure(decoderConfig);

    for (let i = 0; i < chunks.length; ++i) {
        const output = new Promise(resolve => outputReceived = resolve);
        decoder.decode(chunks[i]);
        const result = await Promise.race([
            output.then(() => "output"),
            new Promise(resolve => setTimeout(() => resolve("timeout"), 2000)),
        ]);
        assert_equals(result, "output", `frame ${i} is output before the next chunk is decoded`);
    }
    await decoder.flush();
    decoder.close();

    assert_equals(decoderError, undefined, "no decoder error");
    assert_array_equals(outputs, chunks.map(chunk => chunk.timestamp), "frames are output in order");
}

promise_test(() => testRealtimeDecode("avc1.42E01F"), "H.264 Constrained Baseline with latencyMode=realtime decodes without delay");
promise_test(() => testRealtimeDecode("avc1.4D0028"), "H.264 Main with latencyMode=realtime decodes without delay");
promise_test(() => testRealtimeDecode("avc1.640028"), "H.264 High with latencyMode=realtime decodes without delay");
