function runTest(childOrigin)
{
    if (window.testRunner) {
        testRunner.dumpAsText();
        testRunner.waitUntilDone();
    }

    const token = "rt" + Date.now() + Math.floor(Math.random() * 1e9);
    const heldDocumentPath = "/misc/resources/resource-timing-held-document.py?token=" + token;
    const childFrameURL = childOrigin + "/misc/resources/resource-timing-self-navigating-frame.html?token=" + token;
    const blockedURL = "http://web-platform.test:8080/misc/resources/success.html";

    function log(message)
    {
        document.getElementById("result").textContent += message + "\n";
    }

    async function waitForChildNavigationToReachServer()
    {
        while (true) {
            const response = await fetch(heldDocumentPath + "&mode=arrived", { cache: "no-store" });
            if (await response.text() === "yes")
                return;
            await new Promise((resolve) => setTimeout(resolve, 50));
        }
    }

    document.addEventListener("securitypolicyviolation", () => {
        fetch(heldDocumentPath + "&mode=release", { cache: "no-store" });
    });

    window.addEventListener("message", (event) => {
        if (event.data !== "child-done")
            return;

        const names = performance.getEntriesByType("resource").map((entry) => entry.name);
        const hasSelfNavigationEntry = names.some((name) => name.includes("navigation=self"));
        log(hasSelfNavigationEntry ? "FAIL: the child frame's own navigation is in this document's resource timing buffer."
            : "PASS: the child frame's own navigation is not in this document's resource timing buffer.");
        log(names.includes(childFrameURL) ? "PASS: the child frame load this document requested is in its resource timing buffer."
            : "FAIL: the child frame load this document requested is not in its resource timing buffer.");

        if (window.testRunner)
            testRunner.notifyDone();
    });

    const frame = document.createElement("iframe");
    frame.onload = async () => {
        frame.onload = null;
        await waitForChildNavigationToReachServer();
        frames[0].location = blockedURL;
    };
    frame.src = childFrameURL;
    document.body.appendChild(frame);
}
