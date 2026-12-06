function drawFrame(image, canvasId, interval) {
    return new Promise((resolve) => {
        let canvas = document.getElementById(canvasId);
        let context = canvas.getContext("2d");
        context.drawImage(image, 0, 0, canvas.width, canvas.height);
        setTimeout(() => {
            resolve();
        }, interval);
    });
}

function drawImage(image, canvasIds, frameCount, interval) {
    let promise = drawFrame(image, canvasIds[0], interval);
    for (let frame = 1; frame < frameCount; ++frame) {
        promise = promise.then(() => {
            var index = Math.min(frame, canvasIds.length - 1);
            return drawFrame(image, canvasIds[index], interval);
        });
    }
    return promise;
}

function loadImage(src, canvasIds, frameCount, interval) {
    return new Promise((resolve) => {
        let image = new Image;
        image.onload = (() => {
            drawImage(image, canvasIds, frameCount, interval).then(resolve);
        });
        image.src = src;
    });
}

function runTest(images) {
    if (window.internals) {
        internals.clearMemoryCache();
        internals.settings.setAnimatedImageDebugCanvasDrawingEnabled(true);
    }

    if (window.testRunner)
        testRunner.waitUntilDone();

    var promises = [];

    for (let image of images)
        promises.push(loadImage(image.src, image.canvasIds, image.frameCount, image.interval ?? 30));
            
    Promise.all(promises).then(() => {
        if (window.testRunner)
            testRunner.notifyDone();
    });
}
