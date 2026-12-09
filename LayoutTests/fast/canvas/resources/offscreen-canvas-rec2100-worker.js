// Creates an OffscreenCanvas 2D context in each color space it is sent, draws SDR white in it, and sends back what it
// reports and what it reads back.
onmessage = event => {
    const results = {};
    for (const colorSpace of event.data) {
        const context = new OffscreenCanvas(4, 4).getContext("2d", { colorSpace });
        context.fillStyle = "white";
        context.fillRect(0, 0, 4, 4);
        results[colorSpace] = {
            colorSpace: context.getContextAttributes().colorSpace,
            imageDataColorSpace: context.getImageData(1, 1, 1, 1).colorSpace,
            pixel: Array.from(context.getImageData(1, 1, 1, 1).data),
        };
    }
    postMessage(results);
};
