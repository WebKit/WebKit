// copyTo() of new VideoFrame(video) for a paused <video> showing the first frame, for every video of the
// video-formats manifest played from the file, and through MediaSource for the videos in a MediaSource
// format: the frame copied to its own format gives the code values of the video, and copied to RGBA or
// BGRA gives the values of the video color-managed to the requested color space. copyTo() does not
// apply the rotation and flip of the frame. A video that the platform cannot play fails its variants.

// The videos whose frames have no VideoFrame format: 12 bits, 8-bit 4:2:2 and 4:4:4 of an aligned size,
// ProRes, 2vuy and RGB-coded H.264.
const formatNullVideos = [
    "h264-422-bt709-videorange.mp4",
    "h264-rgb.mp4",
    "hevc-420-12bit-bt709-videorange.mp4",
    "hevc-444-8bit-bt709-videorange.mp4",
    "prores-422-bt709-videorange.mov",
    "prores-4444-alpha-bt709-videorange.mov",
    "raw-2vuy-bt709-videorange.mov",
];

const slices = {
    "smpte240m": ({ video }) => video.includes("smpte240m"),
    "hevc-alpha-fragmented-file": ({ video, playback }) => video == "hevcvt-alpha-bt709-videorange-frag.mp4" && playback == "file",
    "hevc-alpha-file": ({ video, playback }) => video.startsWith("hevcvt-alpha") && playback == "file",
    "hevc-alpha-mediasource": ({ video, playback }) => video.startsWith("hevcvt-alpha") && playback == "MediaSource",
    "format-null": ({ video }) => formatNullVideos.includes(video),
    "raw-bgra": ({ video }) => video == "raw-bgra.mov",
    "mediasource": ({ playback }) => playback == "MediaSource",
    "hevc-10bit": ({ video }) => /^hevc-42[02]-10bit/.test(video),
    "av1": ({ video }) => video.startsWith("av1"),
    // The 4:4:4 HEVC video of an unaligned size.
    "hevc-444": ({ video }) => video == "hevc-444-8bit-bt709-videorange-321x193.mp4",
    "p3d65": ({ video }) => video.includes("p3d65"),
};

// MediaSource takes fragmented MP4 and WebM.
function playbacks(info)
{
    return info.fragmented || info.container == "webm" ? ["file", "MediaSource"] : ["file"];
}

// Checks that MediaSource can play the video, so that a video it cannot play fails with the reason
// instead of an error of loadVideo().
function assertMediaSourceSupport(info)
{
    assert_not_equals(window.MediaSource, undefined, "MediaSource");
    assert_true(MediaSource.isTypeSupported(info.mimeType), `MediaSource.isTypeSupported("${info.mimeType}")`);
}

// Fails instead of waiting for a video that does not show its first frame.
function withTimeout(promise, description)
{
    return Promise.race([promise, new Promise((resolve, reject) => setTimeout(() => reject(new Error(`timed out: ${description}`)), 10000))]);
}

async function testCopyTo(t, { video, playback, format, colorSpace })
{
    const info = VideoFormats.videoInfo(video);
    const { frame } = await sharedSource(`${video} ${playback}`, async () => {
        if (playback == "MediaSource")
            assertMediaSourceSupport(info);
        const element = document.createElement("video");
        try {
            await withTimeout(VideoFormats.loadVideo(video, { video: element, mse: playback == "MediaSource" }), "loading the video");
        } catch (e) {
            VideoFormats.releaseVideo(element);
            const type = info.mimeType ?? `video/${info.container}`;
            assert_unreached(`${video} did not play, canPlayType("${type}") is "${element.canPlayType(type)}": ${e.message}`);
        }
        let frame;
        try {
            frame = new VideoFrame(element);
        } catch (e) {
            VideoFormats.releaseVideo(element);
            throw e;
        }
        return {
            frame,
            close() {
                frame.close();
                VideoFormats.releaseVideo(element);
            },
        };
    });
    await assertPatternFrameCopyTo(frame, info, info.transform, format, colorSpace);
}

for (const video of VideoFormats.videoNames()) {
    for (const playback of playbacks(VideoFormats.videoInfo(video))) {
        for (const format of copyToFormats) {
            for (const colorSpace of copyToColorSpaces) {
                const params = { video, playback, format, colorSpace };
                if (isInCopyToSlice(params, slices))
                    promise_test(t => testCopyTo(t, params), copyToTestName(params));
            }
        }
    }
}
