window.animations = [];

function createAnimation(selector, keyframes = [], options = {}) {
    setTimeout(() => {
        let animation = null;

        let target = document.querySelector(selector);
        if (target)
            animation = target.animate(keyframes, options);
        else
            animation = new Animation(new KeyframeEffect(null, keyframes, options));

        window.animations.push(animation);
    });
}

function destroyAnimations() {
    for (let animation of window.animations) {
        if (!animation)
            return;

        animation.cancel();

        if (animation.effect) {
            if (animation.effect.target) {
                animation.effect.target.remove();
                animation.effect.target = null;
            }

            animation.effect = null;
        }
    }

    window.animations = [];

    // Force GC to make sure the animation and it's target are both destroyed, as otherwise the
    // frontend will not receive Animation.animationDestroyed events.
    // Animations are garbage collected, so they are only destroyed by a GC that runs after the
    // last reference to them is dropped. Pending style changes (such as removing a class that
    // cancels a CSS transition) are resolved after requestAnimationFrame callbacks, and the
    // resulting cancel events keep the animation alive until they are dispatched on a later
    // frame. Collect on several consecutive frames so one of them runs after all of that.
    let remainingCollections = 5;
    function collectOnNextFrame() {
        requestAnimationFrame(() => {
            GCController.collect();
            if (--remainingCollections)
                collectOnNextFrame();
        });
    }
    collectOnNextFrame();
}

TestPage.registerInitializer(() => {
    function jsonKeyframeFilter(key, value) {
        if ((key === "easing" || key === "timingFunction") && (value instanceof WI.CubicBezierTimingFunction || value instanceof WI.StepsTimingFunction || value instanceof WI.LinearTimingFunction || value instanceof WI.SpringTimingFunction))
            return value.toString();
        return value;
    }

    InspectorTest.AnimationLifecycleUtilities = {};

    InspectorTest.AnimationLifecycleUtilities.awaitAnimationCreated = async function(animationType) {
        let animationCollectionItemAddedEvent = await WI.animationManager.animationCollection.awaitEvent(WI.Collection.Event.ItemAdded);
        let animation = animationCollectionItemAddedEvent.data.item;

        InspectorTest.pass(`Animation created '${animation.displayName}'.`);

        let async = false;
        let stackTrace = animation.stackTrace;
        while (stackTrace) {
            if (async)
                InspectorTest.log("  ---");

            for (let i = 0; i < stackTrace.callFrames.length; ++i) {
                let callFrame = stackTrace.callFrames[i];
                let traceText = `  ${i}: `;
                traceText += callFrame.functionName || "(anonymous function)";

                if (callFrame.programCode)
                    traceText += " - [program code]";
                else if (callFrame.nativeCode)
                    traceText += " - [native code]";
                else if (callFrame.sourceCodeLocation) {
                    let location = callFrame.sourceCodeLocation;
                    traceText += " - " + sanitizeURL(location.sourceCode.url) + `:${location.lineNumber}:${location.columnNumber}`;
                }

                InspectorTest.log(traceText);
            }

            if (stackTrace.truncated)
                InspectorTest.log("  (truncated)");

            stackTrace = stackTrace.parentStackTrace;
            async = true;
        }

        InspectorTest.expectEqual(animation.animationType, animationType, `Animation type should be ${WI.Animation.displayNameForAnimationType(animationType)}.`);

        await animation.ensureEffect();
        if (animation.startDelay)
            InspectorTest.log("startDelay: " + JSON.stringify(animation.startDelay));
        if (animation.endDelay)
            InspectorTest.log("endDelay: " + JSON.stringify(animation.endDelay));
        if (animation.iterationCount)
            InspectorTest.log("iterationCount: " + (animation.iterationCount === Infinity ? "Infinity" : JSON.stringify(animation.iterationCount)));
        if (animation.iterationStart)
            InspectorTest.log("iterationStart: " + JSON.stringify(animation.iterationStart));
        if (animation.iterationDuration)
            InspectorTest.log("iterationDuration: " + JSON.stringify(animation.iterationDuration));
        if (animation.timingFunction)
            InspectorTest.log("timingFunction: " + JSON.stringify(String(animation.timingFunction)));
        if (animation.playbackDirection)
            InspectorTest.log("playbackDirection: " + JSON.stringify(animation.playbackDirection));
        if (animation.fillMode)
            InspectorTest.log("fillMode: " + JSON.stringify(animation.fillMode));
        if (animation.keyframes.length) {
            InspectorTest.log("keyframes:");
            InspectorTest.json(animation.keyframes, jsonKeyframeFilter);
        }

        InspectorTest.newline();

        return animation
    };

    InspectorTest.AnimationLifecycleUtilities.awaitAnimationDestroyed = async function(animationIdentifier) {
        let animationCollectionItemRemovedEvent = await WI.animationManager.animationCollection.awaitEvent(WI.Collection.Event.ItemRemoved)

        InspectorTest.pass("Animation destroyed.");

        let animation = animationCollectionItemRemovedEvent.data.item;
        InspectorTest.expectEqual(animation.animationId, animationIdentifier, "Removed animation has expected ID.");
    };

    InspectorTest.AnimationLifecycleUtilities.createAnimation = async function(animationType, {selector, keyframes, options} = {}) {
        InspectorTest.log("Creating animation...\n");

        let stringifiedSelector = JSON.stringify(selector || null);
        let stringifiedKeyframes = JSON.stringify(keyframes || []);
        let stringifiedOptions = JSON.stringify(options || {});

        let [animation] = await Promise.all([
            InspectorTest.AnimationLifecycleUtilities.awaitAnimationCreated(animationType),
            InspectorTest.evaluateInPage(`createAnimation(${stringifiedSelector}, ${stringifiedKeyframes}, ${stringifiedOptions})`)
        ]);

        return animation;
    };

    InspectorTest.AnimationLifecycleUtilities.destroyAnimations = async function() {
        InspectorTest.log("Destroying animations...\n");
        await InspectorTest.evaluateInPage(`destroyAnimations()`);
    };
});
