TestPage.registerInitializer(function() {

// Poll until the expression evaluates to a truthy value in the target's RuntimeAgent.
// Useful for waiting on page content (scripts, DOM state) to become available.
window.waitForExpressionInTarget = async function waitForExpressionInTarget(target, expression, maxAttempts = 20) {
    for (let i = 0; i < maxAttempts; i++) {
        try {
            let response = await target.RuntimeAgent.evaluate.invoke({expression, objectGroup: "test", returnByValue: true});
            if (response.result.value)
                return response.result.value;
        } catch (e) {
            // Only suppress protocol errors that may indicate the backend
            // connection isn't fully established. Re-throw programming errors.
            if (e instanceof TypeError || e instanceof SyntaxError || e instanceof ReferenceError)
                throw e;
        }
        await new Promise((resolve) => setTimeout(resolve, 100));
    }
    return undefined;
};

// Evaluate document.location.href in each frame target and return a Map of {url => target}.
// Useful for identifying which frame target corresponds to a particular nested frame.
// Targets destroyed before they answer are left out: a frame that is being added can replace its first target,
// for example when a cross-origin iframe moves to another process.
window.fetchDocumentURLsForTargets = async function fetchDocumentURLsForTargets(targets) {
    let entries = await Promise.all(targets.map(async function (target) {
        try {
            let { result } = await target.RuntimeAgent.evaluate.invoke({
                expression: "document.location.href",
                objectGroup: "test",
                returnByValue: true,
            });
            return [result.value, target];
        } catch (e) {
            if (!target.isDestroyed)
                throw e;
            return null;
        }
    }));
    return new Map(entries.filter(Boolean));
};

// Find the frame target whose document URL contains `substring`. Useful for
// picking a specific cross-origin iframe's frame target by its resource path (e.g. when a
// page hosts several static cross-origin iframes). Returns null if none match.
window.frameTargetForURLContaining = async function frameTargetForURLContaining(substring) {
    let frameTargets = WI.targets.filter((t) => t.type === WI.TargetType.Frame);
    let urlTargetMap = await fetchDocumentURLsForTargets(frameTargets);
    for (let [url, target] of urlTargetMap) {
        if (url.includes(substring))
            return target;
    }
    return null;
};

// Wait for a committed frame target in which `expression` evaluates to true.
// Polls because a same-process frame keeps its target when its URL changes, and skips provisional targets
// whose replies are held until commit. Each target evaluation has a timeout, so a dead or stuck target
// cannot hold the loop. Accepts either a timeout in milliseconds or `{timeout, excluding}`.
window.waitForFrameTargetMatching = async function waitForFrameTargetMatching(expression, timeoutOrOptions = 5000) {
    let {timeout = 5000, excluding = null} = typeof timeoutOrOptions === "number" ? {timeout: timeoutOrOptions} : (timeoutOrOptions || {});
    let deadline = Date.now() + timeout;
    const attemptTimeout = 1000;

    async function raceWithTimeout(promise, onTimeout) {
        let timer;
        try {
            return await Promise.race([
                promise,
                new Promise((resolve) => {
                    timer = setTimeout(() => resolve(onTimeout()), attemptTimeout);
                }),
            ]);
        } finally {
            clearTimeout(timer);
        }
    }

    do {
        let frameTargets = WI.targets.filter((t) => t.type === WI.TargetType.Frame && !t.isProvisional && t !== excluding);
        let matchingTargets = await Promise.all(frameTargets.map(async (target) => {
            let timedOut = false;
            let evaluatePromise = target.RuntimeAgent.evaluate.invoke({
                expression,
                objectGroup: "test",
                returnByValue: true,
            }).catch((e) => {
                if (timedOut || target.isDestroyed)
                    return null;
                throw e;
            });
            let response = await raceWithTimeout(evaluatePromise, () => {
                timedOut = true;
                return null;
            });
            return response?.result?.value === true ? target : null;
        }));

        for (let target of matchingTargets.filter(Boolean)) {
            if (target.isProvisional || target.isDestroyed)
                continue;
            let hasContext = await raceWithTimeout(target.ensureTargetExecutionContext().then(() => true, () => false), () => false);
            if (hasContext && !target.isDestroyed)
                return target;
        }
        await new Promise((resolve) => setTimeout(resolve, 100));
    } while (Date.now() < deadline);
    return null;
};

// Wait for a committed frame target whose document URL contains `substring`. Takes the same options as
// waitForFrameTargetMatching().
window.waitForFrameTargetForURLContaining = function waitForFrameTargetForURLContaining(substring, timeoutOrOptions = 5000) {
    return waitForFrameTargetMatching(`document.location.href.includes(${JSON.stringify(substring)})`, timeoutOrOptions);
};

});
