// Helpers of the tests of a <model> hidden in a spatial portal.

// The controller tells the player that a model is hidden, and the model stays loaded, so a hide is not a reload.
const waitForHidden = async (model, expected, timeout = 5000) => {
    const startTime = Date.now();

    while (internals.spatialPortalChildIsHidden(model) !== expected) {
        if (Date.now() - startTime > timeout)
            throw new Error(`Timeout waiting for the nested model to be ${expected ? "hidden" : "shown"}`);

        await sleepForSeconds(0.05);
    }
};

// A model that is hidden or shown must stay loaded the whole time, or it would restart its animation and refit its portal.
const assertStaysLoaded = async models => {
    for (let i = 0; i < 6; ++i) {
        for (const model of models)
            assert_equals(internals.modelElementState(model), "Loaded", "the model stays loaded");
        await sleepForSeconds(0.05);
    }
};

const checkHiddenInPlace = async (setUp, model, hide, show) => {
    const { portal, following, models } = setUp;
    const layoutBefore = layoutSnapshot(portal, following);
    const loadsBefore = internals.spatialPortalChildLoadCount(model);

    hide();
    await waitForHidden(model, true);
    await assertStaysLoaded(models);
    assert_equals(layoutSnapshot(portal, following), layoutBefore, "the portal and the box after it do not move when the model is hidden");
    assert_equals(internals.numberOfHostedModelsInSpatialPortal(portal), models.length, "every model is still hosted");
    for (const other of models.filter(other => other !== model))
        assert_false(internals.spatialPortalChildIsHidden(other), "the other models are not hidden");

    show();
    await waitForHidden(model, false);
    await assertStaysLoaded(models);
    assert_equals(layoutSnapshot(portal, following), layoutBefore, "the portal and the box after it do not move when the model is shown again");
    assert_equals(internals.spatialPortalChildLoadCount(model), loadsBefore, "hiding and showing the model does not load it into the player again");
};

// The hidden attribute reaches the portal as display: none through its presentational hint, so it unloads the model; it is not an in-place hide.
const addTestStyle = (test, text) => {
    const style = document.createElement("style");
    style.textContent = text;
    document.head.appendChild(style);
    test.add_cleanup(() => style.remove());
};

const sameTransform = (a, b) => !!a && !!b && a.length === b.length && a.every((value, index) => Math.abs(value - b[index]) < 1e-6);

// The fit changes while models load and settle, so wait until it stops changing.
const waitForStableFit = async portal => {
    const startTime = Date.now();
    let last = null;
    let stableSamples = 0;

    while (stableSamples < 4) {
        const fit = internals.spatialPortalFittedTransform(portal);
        stableSamples = fit && sameTransform(fit, last) ? stableSamples + 1 : 0;
        last = fit;
        if (Date.now() - startTime > 10000)
            throw new Error("Timeout waiting for the portal's fit to settle");

        await sleepForSeconds(0.1);
    }
    return last;
};
