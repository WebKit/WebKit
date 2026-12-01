// Runs the given draw steps in a dedicated worker on a canvas transferred to it, one per worker animation
// frame, then waits for the last frame to reach the placeholder and ends the test. Each step gets the
// OffscreenCanvas and its 2D context. The optional afterFrames runs on the page once the worker is done,
// instead of ending the test.
function runOffscreenWorkerFrames(canvas, steps, afterFrames)
{
    if (window.testRunner)
        testRunner.waitUntilDone();

    const workerSource = `
        const steps = [${steps.map(step => step.toString()).join(",")}];
        onmessage = (event) => {
            const canvas = event.data.canvas;
            const context = canvas.getContext("2d");
            let index = 0;
            const runStep = () => {
                if (index == steps.length) {
                    // Two more frames, so that the last one is committed to the placeholder.
                    requestAnimationFrame(() => requestAnimationFrame(() => postMessage("done")));
                    return;
                }
                steps[index++](canvas, context);
                requestAnimationFrame(runStep);
            };
            requestAnimationFrame(runStep);
        };`;
    const worker = new Worker(URL.createObjectURL(new Blob([workerSource], { type: "text/javascript" })));
    const offscreen = canvas.transferControlToOffscreen();
    worker.postMessage({ canvas: offscreen }, [offscreen]);
    const finish = () => {
        requestAnimationFrame(() => requestAnimationFrame(() => {
            if (window.testRunner)
                testRunner.notifyDone();
        }));
    };
    worker.onmessage = afterFrames ?? finish;
    // An error ends the test right away, with the message on the page, instead of timing it out.
    worker.onerror = (event) => {
        document.body.append(`Worker error: ${event.message}`);
        if (window.testRunner)
            testRunner.notifyDone();
    };
}
