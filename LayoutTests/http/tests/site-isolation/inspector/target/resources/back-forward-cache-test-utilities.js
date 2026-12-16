TestPage.registerInitializer(function() {

window.frameTargets = function frameTargets() {
    return WI.targets.filter((target) => target.type === WI.TargetType.Frame);
};

window.logFrameTargetURLs = async function logFrameTargetURLs(label) {
    let urls = Array.from((await fetchDocumentURLsForTargets(frameTargets())).keys()).sort();
    InspectorTest.log(`Frame URLs ${label}:`);
    InspectorTest.log(urls.join("\n"));
    return urls;
};

// The frames of the next page are created after its load event, so wait for the leaf frame's target. The new page's
// frames can have the same URLs as the previous page's, so only count targets that were not there before.
window.waitForNewFrameTargetWithURL = async function waitForNewFrameTargetWithURL(oldTargets, urlPart) {
    for (let attempt = 0; attempt < 30; ++attempt) {
        let newTargets = frameTargets().filter((target) => !oldTargets.has(target) && !target.isProvisional);
        try {
            let urls = await fetchDocumentURLsForTargets(newTargets);
            if (Array.from(urls.keys()).some((url) => url.includes(urlPart)))
                return true;
        } catch {
            // A target can go away while it is being asked for its URL.
        }
        await new Promise((resolve) => setTimeout(resolve, 100));
    }
    return false;
};

// Navigates the page, and waits until the new page and its leaf frame have loaded.
window.navigateAndWaitForLeafFrame = async function navigateAndWaitForLeafFrame(label, navigationExpression) {
    let targetsBeforeNavigation = new Set(frameTargets());
    InspectorTest.log(`${label}...`);
    InspectorTest.deferOutputUntilTestPageIsReloaded();
    InspectorTest.evaluateInPage(navigationExpression);
    await InspectorTest.awaitEvent(FrontendTestHarness.Event.TestPageDidLoad);
    InspectorTest.expectThat(await waitForNewFrameTargetWithURL(targetsBeforeNavigation, "leaf-iframe"), "The new page's leaf frame should have a frame target.");
};

window.countFrameTargetEvents = function countFrameTargetEvents() {
    let counts = {added: 0, committed: 0, removed: 0};
    let listeners = [
        [WI.TargetManager.Event.TargetAdded, "added"],
        [WI.TargetManager.Event.DidCommitProvisionalTarget, "committed"],
        [WI.TargetManager.Event.TargetRemoved, "removed"],
    ].map(([eventType, key]) => {
        let listener = (event) => {
            if (event.data.target.type === WI.TargetType.Frame)
                ++counts[key];
        };
        WI.targetManager.addEventListener(eventType, listener);
        return [eventType, listener];
    });
    counts.stop = () => {
        for (let [eventType, listener] of listeners)
            WI.targetManager.removeEventListener(eventType, listener);
        return `Frame targets added: ${counts.added}, committed: ${counts.committed}, removed: ${counts.removed}`;
    };
    return counts;
};

window.addBackForwardCacheFrameTargetsTestCase = function addBackForwardCacheFrameTargetsTestCase(suite, {name, navigationLabel, navigationExpression}) {
    suite.addTestCase({
        name,
        description: "After going back to a page restored from the back/forward cache, every frame of that page has a frame target, and no frame of the cached page has one.",
        async test() {
            InspectorTest.expectEqual(frameTargets().length, 3, "Should have main, middle, and leaf frame targets before navigation.");
            let originalURLs = await logFrameTargetURLs("before navigation");

            await navigateAndWaitForLeafFrame(navigationLabel, navigationExpression);
            InspectorTest.expectEqual(frameTargets().length, 3, "Should have only the new page's main, middle, and leaf frame targets after navigation.");
            await logFrameTargetURLs("after navigation");

            let events = countFrameTargetEvents();
            InspectorTest.log("Going back...");
            InspectorTest.deferOutputUntilTestPageIsReloaded();
            InspectorTest.evaluateInPage(`history.back();`);
            await InspectorTest.awaitEvent(FrontendTestHarness.Event.TestPageDidLoad);
            InspectorTest.log(events.stop());

            InspectorTest.expectEqual(frameTargets().length, 3, "Should have main, middle, and leaf frame targets after going back.");
            let restoredURLs = await logFrameTargetURLs("after going back");
            InspectorTest.expectShallowEqual(restoredURLs, originalURLs, "Frame targets after going back should match the ones before navigation.");
        },
    });
};

});
