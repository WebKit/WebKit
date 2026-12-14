async function encoderTest(testConfig)
{
    const width = 200;
    const height = 200;
    const img = new ImageData(width, height);

    for (let i = 0; i < img.data.length; i += 4) {
        img.data[i + 0] = 127;
        img.data[i + 1] = 127;
        img.data[i + 2] = 127;
        img.data[i + 3] = 255;
    }
    const bitmap = await createImageBitmap(img);

    let framesCount = 0;
    let errorCount = 0;
    const encoder = new VideoEncoder({
        output: () => { ++framesCount; },
        error: () => { ++errorCount; },
    });

    const encoderConfig = {
        codec: "hvc1.1.6.L93.B0", // Main profile, level 3.1
        width,
        height,
        latencyMode: "realtime",
    };
    if (testConfig.framerate)
        encoderConfig.framerate = testConfig.framerate;
    if (testConfig.bitrate)
        encoderConfig.bitrate = testConfig.bitrate;

    const support = await VideoEncoder.isConfigSupported(encoderConfig);
    assert_true(support.supported, "configuration is supported");

    encoder.configure(encoderConfig);

    for (let i = 0; i < 20; i++) {
        const frame = new VideoFrame(bitmap, { timestamp: i });
        encoder.encode(frame, { keyFrame: !i });
        frame.close();
    }

    bitmap.close();

    await encoder.flush();
    encoder.close();

    assert_greater_than(framesCount, 0, "frames count");
    assert_equals(errorCount, 0, "error count");
}

promise_test(() => encoderTest({ }), "Realtime HEVC encoding without framerate and bitrate");
promise_test(() => encoderTest({ framerate: 10 }), "Realtime HEVC encoding without bitrate");
promise_test(() => encoderTest({ bitrate: 1000 }), "Realtime HEVC encoding without framerate");
