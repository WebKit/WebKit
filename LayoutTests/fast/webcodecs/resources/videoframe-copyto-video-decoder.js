// copyTo() of the first output frame of VideoDecoder, for every video of the video-formats manifest
// that has a chunk table to decode, with prefer-hardware and prefer-software decoding: the frame copied
// to its own format gives the code values of the video, and copied to RGBA or BGRA gives the values of
// the video color-managed to the requested color space. The decoder is not given the rotation of the
// track, so the frames are shown without a transform. A video that the platform cannot decode fails
// its variants.

// The configuration of VideoDecoder that decodeFrames() gives the decoder of the video, whose file
// contents are data.
function decoderConfig(info, data, hardwareAcceleration)
{
    const config = { codec: info.codecString, hardwareAcceleration };
    if (info.decoderDescription && (info.codec == "h264" || info.codec == "hevc"))
        config.description = data.slice(info.decoderDescription[0], info.decoderDescription[0] + info.decoderDescription[1]);
    return config;
}

const slices = {
    "smpte240m": ({ video }) => video.includes("smpte240m"),
    "hevc-alpha": ({ video }) => video.startsWith("hevcvt-alpha"),
    // The H.264 High 4:2:2 and High 4:4:4 Predictive videos.
    "h264-422-444": ({ video }) => ["h264-422-bt709-videorange.mp4", "h264-rgb.mp4"].includes(video),
    "hevc-12bit": ({ video }) => video.startsWith("hevc-420-12bit"),
    "p3d65": ({ video }) => video.includes("p3d65"),
};

async function testCopyTo(t, { video, hardwareAcceleration, format, colorSpace })
{
    const info = VideoFormats.videoInfo(video);
    const { frame } = await sharedSource(`${video} ${hardwareAcceleration}`, async () => {
        const data = await VideoFormats.fetchArrayBuffer(VideoFormats.videoURL(video));
        const support = await VideoDecoder.isConfigSupported(decoderConfig(info, data, hardwareAcceleration));
        assert_true(support.supported, `${info.codecString} with ${hardwareAcceleration} can be decoded on this platform`);
        const frames = await VideoFormats.decodeFrames(video, { hardwareAcceleration }, { chunks: 1, data });
        assert_greater_than(frames.length, 0, "number of output frames");
        frames.slice(1).forEach(frame => frame.close());
        return { frame: frames[0], close() { frames[0].close(); } };
    });
    await assertPatternFrameCopyTo(frame, info, "none", format, colorSpace);
}

// VideoDecoder needs the chunks of the video, which the manifest lists for the videos it can extract
// them from.
for (const video of VideoFormats.videoNames(info => info.decoderChunks)) {
    for (const hardwareAcceleration of ["prefer-hardware", "prefer-software"]) {
        for (const format of copyToFormats) {
            for (const colorSpace of copyToColorSpaces) {
                const params = { video, hardwareAcceleration, format, colorSpace };
                if (isInCopyToSlice(params, slices))
                    promise_test(t => testCopyTo(t, params), copyToTestName(params));
            }
        }
    }
}
