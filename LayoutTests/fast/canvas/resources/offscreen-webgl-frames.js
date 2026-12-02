// Draws the given WebGL frames, one per animation frame, on a canvas whose control was transferred to an
// OffscreenCanvas on this thread, then waits for the last frame to reach the placeholder and calls done,
// which ends the test when not given.
function runOffscreenWebGLFrames(canvas, steps, done)
{
    if (window.testRunner)
        testRunner.waitUntilDone();
    done ??= () => {
        if (window.testRunner)
            testRunner.notifyDone();
    };

    const offscreen = canvas.transferControlToOffscreen();
    const gl = offscreen.getContext("webgl", { antialias: false });
    let index = 0;
    const runStep = () => {
        if (index == steps.length) {
            requestAnimationFrame(() => requestAnimationFrame(done));
            return;
        }
        steps[index++](offscreen, gl);
        requestAnimationFrame(runStep);
    };
    requestAnimationFrame(runStep);
}

// Fills the top half of the canvas with green and the bottom half with blue, so that a flipped frame shows.
function fillTopGreenBottomBlue(canvas, gl)
{
    gl.viewport(0, 0, canvas.width, canvas.height);
    gl.disable(gl.SCISSOR_TEST);
    gl.clearColor(0, 0, 1, 1);
    gl.clear(gl.COLOR_BUFFER_BIT);
    gl.enable(gl.SCISSOR_TEST);
    gl.scissor(0, canvas.height / 2, canvas.width, canvas.height / 2);
    gl.clearColor(0, 128 / 255, 0, 1);
    gl.clear(gl.COLOR_BUFFER_BIT);
}

function fillRed(canvas, gl)
{
    gl.disable(gl.SCISSOR_TEST);
    gl.clearColor(1, 0, 0, 1);
    gl.clear(gl.COLOR_BUFFER_BIT);
}

function waitForAnimationFrames(count)
{
    return new Promise(resolve => {
        const step = () => --count ? requestAnimationFrame(step) : resolve();
        requestAnimationFrame(step);
    });
}
