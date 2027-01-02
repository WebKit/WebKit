const isDebug = false;

// Mock video presentation mode is required so tests that enter Picture-in-Picture
// (or otherwise transition presentation mode) do not compete for the singleton system
// PiP window when tests run in parallel.
if (window.internals && window.internals.setMockVideoPresentationModeEnabled)
    window.internals.setMockVideoPresentationModeEnabled(true);

function logDebug(msg) {
    if (isDebug)
        console.log(msg);
}

/**
 * Pause execution for the given duration.
 *
 * @param {Number} duration - Milliseconds
 * @returns Promise<undefined>
 */
function pause(duration) {
    return new Promise(resolve => {
        setTimeout(resolve, duration);
    });
}

/**
 * Compute the offset to add to an action's coordinates for the action's origin.
 *
 * For an element origin that is the center of the element's bounding box, in root-view
 * coordinates: events are dispatched from the top window, so an origin inside a subframe must be
 * shifted out of that frame's coordinate space. The shift ignores CSS transforms on an ancestor
 * <iframe> (webkit.org/b/318752). Any other origin ("viewport") contributes no offset.
 *
 * @param {Element | String | undefined} origin
 * @returns {{ x: Number, y: Number }}
 */
function originOffset(origin)
{
    const originWindow = origin?.ownerDocument?.defaultView;
    if (!originWindow || !(origin instanceof originWindow.Element))
        return { x: 0, y: 0 };

    const bounds = origin.getBoundingClientRect();
    logDebug(`${origin.id} [${bounds.left}, ${bounds.top}, ${bounds.width}, ${bounds.height}]`);

    const offset = {
        x: bounds.left + (bounds.width / 2.0),
        y: bounds.top + (bounds.height / 2.0),
    };

    if (originWindow !== originWindow.top && originWindow.internals) {
        const rootViewBounds = originWindow.internals.boundingBoxInMainFrameViewCoordinates(origin);
        offset.x += rootViewBounds.left - bounds.left;
        offset.y += rootViewBounds.top - bounds.top;
    }

    return offset;
}

/**
 *
 * @param {object[]} actions
 * @param {"pointerMove" | "pointerDown" | "pointerUp" | "pause"} pointerType
 * @returns Promise<undefined>
 */
async function dispatchMouseActions(actions, pointerType)
{
    await pause(0);

    eventSender.dragMode = false;

    for (let action of actions) {
        switch (action.type) {
        case "pointerMove":
            const origin = originOffset(action.origin);
            logDebug(`eventSender.mouseMoveTo(${action.x + origin.x}, ${action.y + origin.y})`);
            await eventSender.asyncMouseMoveTo(action.x + origin.x, action.y + origin.y, pointerType);
            break;
        case "pointerDown":
            logDebug(`eventSender.mouseDown()`);
            await eventSender.asyncMouseDown(action.button, [], pointerType);
            break;
        case "pointerUp":
            logDebug(`eventSender.mouseUp()`);
            await eventSender.asyncMouseUp(action.button, [], pointerType);
            break;
        case "pause":
            logDebug(`pause(${action.duration})`);
            await pause(action.duration);
            break;
        default:
            throw new Error(`Unknown action type "${action.type}".`);
        }
    }
}

/**
 *
 * @param {object[]} actions
 * @param {object} options
 * @param {boolean} options.insertPauseAfterPointerUp
 * @returns Promise<undefined>
 */
async function dispatchTouchActions(actions, options = { insertPauseAfterPointerUp: false })
{
    let x = 0;
    let y = 0;
    let timeOffset = 0;
    let pointerDown = false;
    let id = 1;

    const events = [];
    for (let action of actions) {
        const touch = {
            inputType : "finger",
            id,
            x : action.x,
            y : action.y,
            pressure : 0
        };

        const command = {
            inputType : "hand",
            coordinateSpace : "content",
            touches : [touch],
            timeOffset
        };

        let timeOffsetIncrease = 0;

        switch (action.type) {
        case "pointerMove":
            touch.phase = "moved";
            const offset = originOffset(action.origin);
            touch.x += offset.x;
            touch.y += offset.y;
            break;
        case "pointerDown":
            pointerDown = true;
            touch.phase = "began";
            if (action.x === undefined)
                touch.x = x;
            if (action.y === undefined)
                touch.y = y;
            break;
        case "pointerUp":
            pointerDown = false;
            touch.phase = "ended";
            touch.x = x;
            touch.y = y;
            id++;
            // We need to add a pause after a pointer up to ensure that a subsequent tap may be recognized as such.
            if (options.insertPauseAfterPointerUp)
                timeOffsetIncrease = 0.5;
            break;
        case "pause":
            timeOffsetIncrease = action.duration / 1000;
            break;
        default:
            throw new Error(`Unknown action type "${action.type}".`);
        }

        if (action.type !== "pause") {
            x = touch.x;
            y = touch.y;
        }

        if (!pointerDown && touch.phase == "moved")
            continue;

        timeOffset += timeOffsetIncrease;

        if (action.type !== "pause")
            events.push(command);
    }

    const stream = JSON.stringify({ events });
    logDebug(stream);

    return new Promise(resolve => testRunner.runUIScript(`(function() {
        uiController.sendEventStream('${stream}', function() {
            uiController.uiScriptComplete();
        });
    })();`, resolve));
}

function computeTickDuration(actions, sourceType)
{
    sourceToActionWithDurationMap = { "pointer": "pointerMove", "wheel": "scroll" };
    maxDuration = 0;
    for (let action of actions) {
        let duration;
        if (action.type === "pause" || action.type === sourceToActionWithDurationMap[sourceType])
            duration = action.duration;
        if (duration !== undefined) {
            if (duration > maxDuration)
                maxDuration = duration;
        }
    }
    return maxDuration;
}

async function renderingUpdate()
{
    await new Promise(requestAnimationFrame);
    await new Promise(resolve => setTimeout(resolve, 0));
}

async function waitForScrollCompletion()
{
    if (testRunner.isIOSFamily) {
        await new Promise(resolve => {
            testRunner.runUIScript(`
                (function() {
                    uiController.didEndScrollingCallback = function() {
                        uiController.uiScriptComplete();
                    }
                })()`, resolve);
        });
        return renderingUpdate();
    }

    return new Promise(resolve => {
        eventSender.callAfterScrollingCompletes(() => {
            requestAnimationFrame(resolve);
        });
    });
}

async function ensurePresentationUpdate()
{
    if (!testRunner.isWebKit2)
        return renderingUpdate();

    return new Promise(resolve => {
        testRunner.runUIScript(`
            uiController.doAfterPresentationUpdate(function() {
                uiController.uiScriptComplete();
            });`, resolve);
    });
}

/**
 *
 * @param {object[]} actions
 * @returns Promise<undefined>
 */
async function dispatchWheelActions(actions)
{
    if (!window.eventSender)
        throw new Error("window.eventSender is undefined.");

    for (let action of actions) {
        switch (action.type) {
        case "pause":
            logDebug(`pause(${action.duration})`);
            await pause(action.duration);
            break;
        case "scroll":
            // https://w3c.github.io/webdriver/#dfn-perform-a-scroll
            let { x, y, origin, deltaX, deltaY, duration } = action;
            if ((x < 0) || (x > window.innerWidth) || (y < 0) || (y > window.innerHeight))
                throw new Error('Move target out of bounds');
            if (duration === undefined)
                duration = computeTickDuration(actions, "wheel");
 
            const offset = originOffset(origin);
            x += offset.x;
            y += offset.y;

            const eventInterval = 1000. / 60.; // Matches the hardcoded interval in sendEventStream()
            const eventCount = Math.ceil(duration / eventInterval);
            const scrollEvents = [];

            if (eventCount === 1 && deltaX && deltaY) {
                // Special-case single-event cases; separate out the X and Y deltas into different events,
                // to avoid the axis-locking code from zeroing out one of them.
                scrollEvents.push({
                        type : "wheel",
                        viewX : x,
                        viewY : y,
                        deltaX : 0,
                        deltaY : -deltaY,
                        phase : "began"
                    });
                scrollEvents.push({
                        type : "wheel",
                        deltaX : -deltaX,
                        deltaY : 0,
                        phase : "changed"
                    });
            } else {
                const perEventDeltaX = Math.floor(deltaX / eventCount);
                const perEventDeltaY = Math.floor(deltaY / eventCount);

                scrollEvents.push({
                        type : "wheel",
                        viewX : x,
                        viewY : y,
                        deltaX : -perEventDeltaX,
                        deltaY : -perEventDeltaY,
                        phase : "began"
                    });

                for (let i = 1; i < eventCount; ++i) {
                    scrollEvents.push({
                            type : "wheel",
                            deltaX : -perEventDeltaX,
                            deltaY : -perEventDeltaY,
                            phase : "changed"
                        });
                }

                const remainingDeltaX = deltaX - (eventCount * perEventDeltaX);
                const remainingDeltaY = deltaY - (eventCount * perEventDeltaY);

                if (remainingDeltaX || remainingDeltaY) {
                    scrollEvents.push({
                            type : "wheel",
                            deltaX : -remainingDeltaX,
                            deltaY : -remainingDeltaY,
                            phase : "changed"
                        });
                }
            }

            scrollEvents.push({
                    type : "wheel",
                    phase : "ended"
                });

            eventSender.monitorWheelEvents();
            await ensurePresentationUpdate();
            const eventStreamAsString = JSON.stringify({ events: scrollEvents });
            await new Promise(resolve => {
                testRunner.runUIScript(`
                    (function() {
                        uiController.sendEventStream(\`${eventStreamAsString}\`, () => {
                            uiController.uiScriptComplete();
                        });
                    })();
                `, resolve);
            });
            await waitForScrollCompletion();
            break;
        default:
            throw new Error(`Unrecognized wheel action type: ${action.type}`);
        }
    }
}

if (window.test_driver_internal === undefined)
    window.test_driver_internal = { };

// https://w3c.github.io/webdriver/#keyboard-actions
// FIXME: Add more cases.
const SeleniumCharCodeToEventSenderKey = {
    0xE003: { key: 'delete' },
    0XE004: { key: '\t' },
    0XE005: { key: 'clear' },
    0XE006: { key: '\r' },
    0XE007: { key: '\n' },
    0xE008: { key: 'leftShift', modifier: 'shiftKey' },
    0xE009: { key: 'leftControl', modifier: 'ctrlKey' },
    0xE00A: { key: 'leftAlt', modifier: 'altKey' },
    0XE00C: { key: 'escape' },
    0xE00D: { key: ' ' },
    0XE00E: { key: 'pageUp' },
    0XE00F: { key: 'pageDown' },
    0XE010: { key: 'end' },
    0XE011: { key: 'home' },
    0xE012: { key: 'leftArrow' },
    0xE013: { key: 'upArrow' },
    0xE014: { key: 'rightArrow' },
    0xE015: { key: 'downArrow' },
    0XE016: { key: 'insert' },
    0XE017: { key: 'delete' },
    0XE018: { key: ';' },
    0XE019: { key: '=' },
    0XE031: { key: 'F1' },
    0XE032: { key: 'F2' },
    0XE033: { key: 'F3' },
    0XE034: { key: 'F4' },
    0XE035: { key: 'F5' },
    0XE036: { key: 'F6' },
    0XE037: { key: 'F7' },
    0XE038: { key: 'F8' },
    0XE039: { key: 'F9' },
    0XE03A: { key: 'F10' },
    0XE03B: { key: 'F11' },
    0XE03C: { key: 'F12' },
    0xE03D: { key: 'leftMeta', modifier: 'metaKey' }, // a.k.a. commandKey
    0xE050: { key: 'rightShift', modifier: 'shiftKey' },
    0xE051: { key: 'rightControl', modifier: 'ctrlKey' },
    0xE052: { key: 'rightAlt', modifier: 'altKey' },
    0xE053: { key: 'rightMeta', modifier: 'metaKey' }, // a.k.a. commandKey
};

function convertSeleniumKeyCode(key)
{
    const code = key.charCodeAt(0);
    return SeleniumCharCodeToEventSenderKey[code] || { key: key };
}

/**
 *
 * @param {Element} element
 * @param {string[]} keys
 * @returns Promise<undefined>
 */
window.test_driver_internal.send_keys = async function(element, keys)
{
    element.focus();

    const keyList = [];
    const modifiers = [];
    for (const key of keys) {
        let convertedKey = convertSeleniumKeyCode(key);
        keyList.push(convertedKey.key);
        if (convertedKey.modifier)
          modifiers.push(convertedKey.modifier);
    }

    if (testRunner.isIOSFamily && testRunner.isWebKit2) {
        await new Promise((resolve) => {
            testRunner.runUIScript(`
                const keyList = JSON.parse('${JSON.stringify(keyList)}');
                for (const key of keyList)
                    uiController.keyDown(key, modifiers);`, resolve);
        });
        return;
    }

    for (const key of keyList)
        await eventSender.asyncKeyDown(key, modifiers);
}

/**
 *
 * @param {Element} element
 * @param {DOMRect} coords
 * @returns Promise<undefined>
 */
window.test_driver_internal.click = async function (element, coords)
{
    // Use the eventSender from the element's window so that events are
    // dispatched to the correct view (e.g. a popup opened via window.open).
    const targetWindow = element.ownerDocument.defaultView || window;
    const targetEventSender = targetWindow.eventSender || eventSender;

    // coords are frame-local; when the element is in a subframe, shift them to main-frame-view
    // coordinates (which, unlike root-view coordinates, cross process boundaries under site
    // isolation) since the click is hit-tested from the top window. A top-level element needs no
    // shift. The shift ignores CSS transforms on an ancestor <iframe> (webkit.org/b/318752).
    let point = coords;
    const elementWindow = element.ownerDocument.defaultView;
    if (elementWindow && elementWindow !== elementWindow.top) {
        // Under site isolation, the offsets of ancestor frames in other processes come from frame
        // geometry each process broadcasts during its rendering update. runUIScript waits for a
        // presentation update in every web process, so that geometry is current before we use it.
        if (testRunner?.isWebKit2 && testRunner?.runUIScript)
            await new Promise((resolve) => testRunner.runUIScript(`uiController.uiScriptComplete()`, resolve));
        const rootView = targetWindow.internals.boundingBoxInMainFrameViewCoordinates(element);
        const frameLocal = element.getBoundingClientRect();
        point = {
            x: coords.x + rootView.left - frameLocal.left,
            y: coords.y + rootView.top - frameLocal.top,
        };
    }

    if (testRunner?.isIOSFamily && testRunner?.isWebKit2) {
        await new Promise((resolve) => {
            testRunner.runUIScript(`
                uiController.singleTapAtPoint(${point.x}, ${point.y}, function() {
                    uiController.uiScriptComplete();
                });`, resolve);
        });
        return;
    }

    await targetEventSender.asyncMouseMoveTo(point.x, point.y);
    await targetEventSender.asyncMouseDown();
    await targetEventSender.asyncMouseUp();
}

/**
 *
 * @param {object[]} sources
 * @returns Promise<undefined>
 */
window.test_driver_internal.action_sequence = async function(sources)
{
    // https://w3c.github.io/webdriver/#processing-actions
    let noneSource;
    let pointerSource;
    let keySource;
    let wheelSource;
    for (let source of sources) {
        switch (source.type) {
        case "none":
            noneSource = source;
            break;
        case "pointer":
            pointerSource = source;
            break;
        case "key":
            keySource = source;
            break;
        case "wheel":
            wheelSource = source;
            break;
        default:
            throw new Error(`Unknown source type "${source.type}".`);
        }
    }

    if (keySource && pointerSource)
        throw new Error("testdriver-vendor.js for WebKit does not yet support mixing key and pointer sources");

    if (keySource) {
        let modifiersInEffect = [];
        const events = [];
        for (const action of keySource.actions) {
            switch (action.type) {
            case 'keyDown': {
                const key = convertSeleniumKeyCode(action.value);
                if (key.modifier)
                    modifiersInEffect.push(key.modifier);
                else
                    events.push({type: 'rawKeyDown', arguments: [key.key, modifiersInEffect.slice(0)]});
                break;
            }
            case 'keyUp': {
                const key = convertSeleniumKeyCode(action.value);
                if (key.modifier)
                    modifiersInEffect = modifiersInEffect.filter((modifier) => modifier != key.modifier);
                else
                    events.push({type: 'rawKeyUp', arguments: [key.key, modifiersInEffect.slice(0)]});
                break;
            }
            case 'pause':
                // A tick in which the key source has no action of its own is serialized by
                // testdriver-actions.js as a pause with no duration, so there is nothing to wait for.
                if (action.duration > 0)
                    events.push({type: 'leapForward', arguments: [action.duration]});
                break;
            default:
                throw new Error(`Unknown key action type "${action.type}" encountered in testdriver-vendor.js`);
            }
        }

        if (noneSource) {
            let injectedActions = 0;
            noneSource.actions.forEach((action, index) => {
                if (action.duration > 0) {
                    events.splice(index + injectedActions + 1, 0, {type: 'leapForward', arguments: [action.duration]});
                    injectedActions++;
                }
            });
        }

        if (testRunner.isIOSFamily && testRunner.isWebKit2) {
            return await new Promise((resolve) => {
                testRunner.runUIScript(`
                    const events = JSON.parse('${JSON.stringify(events)}');
                    for (const event of events)
                        eventSender[event.type](...event.arguments);`, resolve);
            });
        }

        for (const event of events)
            eventSender[event.type](...event.arguments);

        return;
    }

    // If we have a "none" source, let's inject any pause with non-zero durations into the pointer source
    // after the matching action in the pointer source.
    if (noneSource) {
        let injectedActions = 0;
        noneSource.actions.forEach((action, index) => {
            if (action.duration > 0) {
                if (pointerSource)
                    pointerSource.actions.splice(index + injectedActions + 1, 0, action);
                if (wheelSource)
                    wheelSource.actions.splice(index + injectedActions + 1, 0, action);
                injectedActions++;
            }
        });
    }

    if (wheelSource)
        await dispatchWheelActions(wheelSource.actions);

    if (pointerSource) {
        const { pointerType } = pointerSource.parameters;
        if (!["mouse", "touch", "pen"].includes(pointerType))
            throw new Error(`Unknown pointer type "${pointerType}".`);

        logDebug(JSON.stringify(pointerSource));

        if (pointerType === "touch")
            await dispatchTouchActions(pointerSource.actions);
        else if (testRunner.isIOSFamily && "createTouch" in document)
            await dispatchTouchActions(pointerSource.actions, { insertPauseAfterPointerUp: true });
        else if (pointerType === "mouse" || pointerType === "pen")
            await dispatchMouseActions(pointerSource.actions, pointerType);
    }
};

/**
 *
 * @param {Object} permission_params
 * @param {PermissionDescriptor} permission_params.descriptor
 * @param {PermissionState} permission_params.state
 * @returns Promise<undefined>
 */
window.test_driver_internal.set_permission = async function(permission_params)
{
    switch (permission_params.descriptor.name) {
    case "camera":
        if (window.testRunner && testRunner.setCameraPermission)
            testRunner.setCameraPermission(permission_params.state === "granted");
        break;
    case "background-fetch":
        if (window.testRunner && testRunner.setBackgroundFetchPermission)
            testRunner.setBackgroundFetchPermission(permission_params.state === "granted");
        break;
    case "geolocation":
        const granted = permission_params.state === "granted";
        testRunner.setGeolocationPermission(granted);
        if (granted) {
            await pause(10);
            window.testRunner.setMockGeolocationPosition(51.478, -0.166, 100);
        }
        break;
    case "microphone":
        if (window.testRunner && testRunner.setMicrophonePermission)
            testRunner.setMicrophonePermission(permission_params.state === "granted");
        break;
    case "screen-wake-lock":
        testRunner.setScreenWakeLockPermission(permission_params.state == "granted");
        break;
    case "local-network":
        await testRunner.setLocalNetworkAccessPermission(permission_params.state === "granted", false);
        break;
    case "loopback-network":
        await testRunner.setLocalNetworkAccessPermission(permission_params.state === "granted", true);
        break;
    case "storage-access":
        await testRunner.setStorageAccessPermission(permission_params.state === "granted", location.href);
        break;
    case "notifications":
        if (permission_params.state === "granted")
            testRunner.grantWebNotificationPermission(location.origin);
        else if (permission_params.state === "denied")
            testRunner.denyWebNotificationPermission(location.origin);
        else
            testRunner.removeAllWebNotificationPermissions();
        break;
    default:
        throw new Error(`Unsupported permission name "${permission_params.descriptor.name}".`);
    }
};

// There is no virtual authenticator in WebKitTestRunner. Reject with the
// WebDriver unknown-command string so web-platform-tests/webauthn/helpers.js
// falls back to running without one.
window.test_driver_internal.add_virtual_authenticator = function(config, context = null)
{
    return Promise.reject("error: Action add_virtual_authenticator not implemented");
};

// Digital Credentials virtual wallet actuation; see webkit.org/b/306292.
window.test_driver_internal.set_virtual_wallet_behavior = async function(action, protocol = null, response = null, context = null)
{
    context = context ?? window;
    if (!context.testRunner || !context.testRunner.setVirtualWalletBehavior)
        throw new Error("set_virtual_wallet_behavior is not supported.");
    context.testRunner.setVirtualWalletBehavior(String(action), protocol != null ? String(protocol) : "", response != null ? JSON.stringify(response) : "");
};

/**
 *
 * @param {Window?} context
 * @returns Promise<undefined>
 */
window.test_driver_internal.delete_all_cookies = async function(context=null)
{
    context = context ?? window;

    return new Promise(r => context.testRunner.removeAllCookies(r));
}

/**
 *
 * @param {Window?} context
 * @returns Promise<sequence<WebDriverCookieData>>
 */
window.test_driver_internal.get_all_cookies = async function(context=null)
{
    context = context ?? window;

    return internals.webDriverGetCookies(context.document);
}

/**
 *
 * @param DOMString name
 * @param {Window?} context
 * @returns Promise<WebDriverCookieData?>
 */
window.test_driver_internal.get_named_cookie = async function(name, context=null)
{
    context = context ?? window;

    const cookies = internals.webDriverGetCookies(context.document);
    for (const cookie of cookies) {
        if (cookie.name == name)
            return cookie;
    }
    return null;
}

window.test_driver_internal.generate_test_report = async function(message, context=null)
{
    context = context ?? window;

    context.testRunner.generateTestReport(message);
}

/**
 *
 * @param {Window?} context
 * @returns {Promise<boolean>} - if activation was consumed for the given context
 */
window.test_driver_internal.consume_user_activation = async function(context)
{
    context = context ?? window;

    return context.internals.consumeTransientActivation();
}

/**
 *
 * @param {Window?} context
 * @returns {Promise<DOMRect>}
 * @returns {Promise<void>}
 */
window.test_driver_internal.minimize_window = async function (context=null)
{
    context = context ?? window;

    if (context.document?.fullscreenElement)
        await context.document.exitFullscreen();

    const rect = internals.visualViewportRect();

    if (context.document.visibilityState === "visible") {
        await new Promise(resolve => {
            context.addEventListener("visibilitychange", resolve, { once: true });
            testRunner.setPageVisibility("hidden");
        });
    }

    return rect;
}

/**
 *
 * @param {DOMRect} rect
 * @param {Window?} context
 * @returns {Promise<void>}
 */
window.test_driver_internal.set_window_rect = async function (rect, context=null)
{
    if (!rect || typeof rect !== "object" || typeof rect.width !== "number" || typeof rect.height !== "number")
        throw new Error("Invalid rect");

    context = context ?? window;

    if (context.document?.fullscreenElement)
        await context.document.exitFullscreen();

    context.testRunner.setViewSize(rect.width, rect.height);

    if (context.document.visibilityState === "visible")
        return;

    await new Promise(resolve => {
        context.addEventListener("visibilitychange", resolve, { once: true });
        testRunner.setPageVisibility("visible");
    });
}

function waitFor(condition)
{
    return new Promise((resolve, reject) => {
        let interval = setInterval(() => {
            if (condition()) {
                clearInterval(interval);
                resolve();
            }
        }, 0);
    });
}

/**
 *
 * @param {Element} element
 * @returns {Promise<string>}
 */
window.test_driver_internal.get_computed_label = async function (element, context=null) {
    if (!element)
        return "";
    context = context ?? window;

    return context.internals.getComputedLabel(element);
}

/**
 *
 * @param {Element} element
 * @returns {Promise<string>}
 */
window.test_driver_internal.get_computed_role = async function (element, context=null) {
    if (!element)
        return "";
    context = context ?? window;

    return context.internals.getComputedRole(element);
}

function parseAccessibilityProperties(properties)
{
    if (properties === null)
        throw new Error("no such accessibility node");
    return JSON.parse(properties);
}

/**
 *
 * @param {Element} element
 * @returns {Promise<Object>}
 */
window.test_driver_internal.get_accessibility_properties_for_element = async function (element, context=null) {
    context = context ?? window;

    return parseAccessibilityProperties(context.internals.getAccessibilityPropertiesForElement(element));
}

/**
 *
 * @param {string} accId
 * @returns {Promise<Object>}
 */
window.test_driver_internal.get_accessibility_properties_for_accessibility_node = async function (accId, context=null) {
    context = context ?? window;

    return parseAccessibilityProperties(context.internals.getAccessibilityPropertiesForAccessibilityNode(accId));
}

/**
 *
 * @param {string} origin
 * @param {string} embedding_origin
 * @param {boolean} blocked
 * @returns {Promise<void>}
 */
window.test_driver_internal.set_storage_access = async function (origin, embedding_origin, blocked, context=null) {
    // FIXME: This function should support setting storage access for specific origins.
    if (origin != "*" || embedding_origin != "*")
        throw new Error("Unsupported value for origin or embedding_origin");

    context = context ?? window;
    await context.testRunner.setStorageAccess(blocked);
}

/**
 *
 * @returns {Promise<boolean>}
 */
window.test_driver_internal.get_global_privacy_control = function() {
    return Promise.resolve({ gpc: testRunner.getGlobalPrivacyControl() });
}

/**
 *
 * @param {value} bool
 * @returns {Promise<void>}
 */
window.test_driver_internal.set_global_privacy_control = function(value) {
    testRunner.setGlobalPrivacyControl(value);
    return Promise.resolve({ gpc: value });
}
