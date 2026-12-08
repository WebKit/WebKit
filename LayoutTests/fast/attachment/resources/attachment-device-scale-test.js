// Checks that each <attachment> on the page requests a new icon when the device scale factor changes.
function waitForIconLoads(attachments) {
    return Promise.all(attachments.map(attachment => new Promise((resolve, reject) => {
        attachment.addEventListener("load", resolve, { once: true });
        attachment.addEventListener("loadingerror", () => reject("loadingerror"), { once: true });
    })));
}

function finish(message) {
    document.getElementById("result").textContent = message;
    testRunner.notifyDone();
}

function runDeviceScaleTest() {
    if (!window.testRunner)
        return;

    testRunner.dumpAsText();
    testRunner.waitUntilDone();

    const attachments = [...document.getElementsByTagName("attachment")];
    const timeout = setTimeout(() => finish("FAIL: Timed out waiting for attachment icons to load."), 5000);

    waitForIconLoads(attachments).then(() => {
        const reloads = waitForIconLoads(attachments);
        testRunner.setBackingScaleFactor(window.devicePixelRatio == 2 ? 3 : 2);
        return reloads;
    }).then(() => {
        clearTimeout(timeout);
        finish("PASS: Attachments requested new icons after the device scale factor changed.");
    }, error => {
        clearTimeout(timeout);
        finish("FAIL: " + error);
    });
}
