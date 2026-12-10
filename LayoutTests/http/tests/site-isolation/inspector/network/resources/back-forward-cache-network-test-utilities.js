TestPage.registerInitializer(function() {

function childFrameWithURLContaining(frame, urlPart) {
    return Array.from(frame?.childFrameCollection ?? []).find((childFrame) => childFrame.url.includes(urlPart)) || null;
}

// Nothing reports when the frame model has caught up with the backend, so poll.
async function waitForLeafFrameWithScript() {
    for (let attempt = 0; attempt < 30; ++attempt) {
        let middleFrame = childFrameWithURLContaining(WI.networkManager.mainFrame, "back-forward-cache-middle-iframe");
        let leafFrame = childFrameWithURLContaining(middleFrame, "back-forward-cache-leaf-iframe");
        if (leafFrame && Array.from(leafFrame.resourceCollection).some((resource) => resource.url.endsWith("/iframe-script.js")))
            return;
        await Promise.delay(100);
    }
}

// The main frame's own subresources are the test harness's scripts, so list only the subframes' subresources.
function frameTreeDescription(frame, indent = "") {
    let lines = [`${indent}Frame: ${frame.url}`];
    if (!frame.isMainFrame()) {
        for (let url of Array.from(frame.resourceCollection).map((resource) => resource.url).sort())
            lines.push(`${indent}  Resource: ${url}`);
    }
    for (let childFrame of Array.from(frame.childFrameCollection).sort((a, b) => a.url.localeCompare(b.url)))
        lines.push(...frameTreeDescription(childFrame, indent + "  "));
    return lines;
}

async function logFrameTree(label) {
    await waitForLeafFrameWithScript();
    let description = frameTreeDescription(WI.networkManager.mainFrame);
    InspectorTest.log(`Frame tree ${label}:`);
    InspectorTest.log(description.join("\n"));
    return description;
}

window.addBackForwardCacheNetworkTestCase = function addBackForwardCacheNetworkTestCase(suite, {name, navigationLabel, navigationExpression}) {
    suite.addTestCase({
        name,
        description: "After going back to a page restored from the back/forward cache, the restored subframes are attached to the frame tree with their subresources.",
        async test() {
            let originalTree = await logFrameTree("before navigation");

            await navigateAndWaitForLeafFrame(navigationLabel, navigationExpression);

            // The previous page's subframes went into the back/forward cache, so they should not be in the new page's tree.
            await logFrameTree("after navigation");

            InspectorTest.log("Going back...");
            InspectorTest.deferOutputUntilTestPageIsReloaded();
            InspectorTest.evaluateInPage(`history.back();`);
            await InspectorTest.awaitEvent(FrontendTestHarness.Event.TestPageDidLoad);

            let restoredTree = await logFrameTree("after going back");
            InspectorTest.expectShallowEqual(restoredTree, originalTree, "The frame tree after going back should match the one before navigation.");

            let mainFrame = WI.networkManager.mainFrame;
            InspectorTest.expectEqual(mainFrame.resourceCollection.resourcesForURL(mainFrame.mainResource.url).size, 0, "The main frame should not list its own document as a subresource.");
        },
    });
};

});
