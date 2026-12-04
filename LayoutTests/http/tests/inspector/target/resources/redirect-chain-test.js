TestPage.registerInitializer(() => {
    window.navigate = async function(expression, expectedURL) {
        let pageLoadedPromise = InspectorTest.awaitEvent(FrontendTestHarness.Event.TestPageDidLoad);
        WI.mainTarget.RuntimeAgent.evaluate(expression);
        await pageLoadedPromise;
        while (WI.networkManager.mainFrame?.mainResource.url !== expectedURL)
            await WI.networkManager.awaitEvent(WI.NetworkManager.Event.MainFrameDidChange);
    };

    window.navigateToURL = function(url, expectedURL = url) {
        return navigate(`location.href = ${JSON.stringify(url)}`, expectedURL);
    };

    // Returns the resource and the URL of the request that the page target sends first, the count of the
    // provisional page targets, and the main resource after the navigation.
    window.recordNavigation = async function(callback) {
        let initialResource = null;
        let initialRequestURL = null;
        let provisionalTargetCount = 0;
        let provisionalLoadStartedListener = WI.Frame.addEventListener(WI.Frame.Event.ProvisionalLoadStarted, (event) => {
            if (!event.target.isMainFrame() || initialResource)
                return;
            initialResource = event.target.provisionalMainResource;
            initialRequestURL = initialResource.url;
        });
        let targetAddedListener = WI.targetManager.addEventListener(WI.TargetManager.Event.TargetAdded, (event) => {
            if (event.data.target.type === WI.TargetType.Page && event.data.target.isProvisional)
                ++provisionalTargetCount;
        });
        try {
            await callback();
        } finally {
            WI.Frame.removeEventListener(WI.Frame.Event.ProvisionalLoadStarted, provisionalLoadStartedListener);
            WI.targetManager.removeEventListener(WI.TargetManager.Event.TargetAdded, targetAddedListener);
        }

        let mainResource = WI.networkManager.mainFrame.mainResource;
        if (!mainResource.finished)
            await mainResource.awaitEvent(WI.Resource.Event.LoadingDidFinish);
        return {initialResource, initialRequestURL, provisionalTargetCount, mainResource};
    };

    window.describeRedirects = function(resource) {
        return resource.redirects.map((redirect) => `${new URL(redirect.url).hostname} ${redirect.responseStatusCode}`).join(", ");
    };

    window.expectContent = async function(resource) {
        let {content} = await resource.requestContent();
        InspectorTest.expectThat(content?.includes("runTest()"), "Should have the content of the main resource.");
    };
});
