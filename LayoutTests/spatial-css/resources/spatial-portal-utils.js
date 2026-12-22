const modelResourcesURL = new URL("../../model-element/resources/", document.currentScript.src);

const createPortal = (test, { width, height, portalTransform, portalAction, transformStyle } = {}) => {
    const portal = document.createElement("div");
    portal.className = "portal";
    if (width)
        portal.style.width = width;
    if (height)
        portal.style.height = height;
    if (portalTransform)
        portal.style.portalTransform = portalTransform;
    if (portalAction)
        portal.style.portalAction = portalAction;
    if (transformStyle)
        portal.style.transformStyle = transformStyle;
    document.body.appendChild(portal);
    test.add_cleanup(() => portal.remove());
    return portal;
};

const appendModel = (portal, asset, stageMode) => {
    const model = document.createElement("model");
    if (stageMode)
        model.stageMode = stageMode;
    portal.appendChild(model);
    const source = document.createElement("source");
    source.src = new URL(asset, modelResourcesURL).href;
    model.appendChild(source);
    return model;
};

// Wraps the internals values back into a DOMMatrix.
const resolvedPortalTransform = portal => {
    const values = internals.spatialPortalResolvedTransform(portal);
    return values ? new DOMMatrixReadOnly(values) : null;
};

const portalTransformsApproxEqual = (a, b) => {
    if (!a || !b)
        return false;

    const aValues = a.toFloat64Array();
    const bValues = b.toFloat64Array();
    return aValues.every((value, index) => Math.abs(value - bValues[index]) <= epsilon);
};

const portalTransformScaleIsUnit = transform => {
    return !!transform
        && Math.abs(transform.m11 - 1) < epsilon
        && Math.abs(transform.m22 - 1) < epsilon
        && Math.abs(transform.m33 - 1) < epsilon;
};

const portalTransformIsResolved = transform => !!transform;
const portalTransformIsCleared = transform => transform === null;

const resolvedTransformForPortal = async (test, asset, portalTransform, portalOptions = { }) => {
    const portal = createPortal(test, { ...portalOptions, portalTransform });
    const model = appendModel(portal, asset);
    await model.ready;
    return await waitForPortalTransform(portal, portalTransformIsResolved, `portal-transform: ${portalTransform ?? "auto"}`);
};

async function waitForPortalTransform(portal, predicate, description, timeout = 5000) {
    const startTime = Date.now();

    while (true) {
        const transform = resolvedPortalTransform(portal);
        if (predicate(transform))
            return transform;

        if (Date.now() - startTime > timeout)
            throw new Error(`Timeout waiting for the portal's resolved transform: ${description}`);

        await sleepForSeconds(0.1);
    }
}

async function waitForEntityTransform(model, predicate, description, timeout = 5000) {
    const startTime = Date.now();

    while (true) {
        const transform = model.entityTransform;
        if (predicate(transform))
            return transform;

        if (Date.now() - startTime > timeout)
            throw new Error(`Timeout waiting for the child's entity transform: ${description}`);

        await sleepForSeconds(0.1);
    }
}

async function waitForHostedPromotedChildren(portal, count, timeout = 5000) {
    const startTime = Date.now();

    while (internals.numberOfHostedPromotedChildrenInSpatialPortal(portal) !== count) {
        if (Date.now() - startTime > timeout)
            throw new Error(`Timeout waiting for ${count} promoted children to be hosted in the portal`);

        await new Promise(resolve => setTimeout(resolve, 50));
    }
}

async function snapshotOnceModelsRender(afterReady, hostedPromotedChildren = 0)
{
    window.testRunner?.waitUntilDone();
    window.internals?.disableModelLoadDelaysForTesting();

    await Promise.all([...document.querySelectorAll("model")].map(model => model.ready));
    await UIHelper.ensureStablePresentationUpdate();

    if (afterReady) {
        await afterReady();
        await UIHelper.ensureStablePresentationUpdate();
    }

    if (hostedPromotedChildren) {
        await waitForHostedPromotedChildren(document.querySelector(".portal"), hostedPromotedChildren);
        await UIHelper.ensureStablePresentationUpdate();
        await UIHelper.ensureStablePresentationUpdate();
    }

    await UIHelper.renderingUpdate();
    window.testRunner?.notifyDone();
}

// The 3D matrix assertions reject a 2D argument outright, and DOMMatrix stays 2D until an operation touches z.
const as3d = matrix => new DOMMatrixReadOnly(matrix.toFloat64Array());

const effectiveEnvironmentMap = element => internals.effectiveEnvironmentMap(element);

const declareEnvironmentMap = (test, { name, format = "equirectangular", src } = {}) => {
    const descriptors = [];
    if (name !== undefined)
        descriptors.push(`name: "${name}"`);
    if (format !== undefined)
        descriptors.push(`format: ${format}`);
    if (src !== undefined)
        descriptors.push(`src: url("${src}")`);

    const text = `@environment-map { ${descriptors.join("; ")} }`;

    const style = document.createElement("style");
    style.textContent = text;
    document.head.appendChild(style);
    test.add_cleanup(() => style.remove());
    return style;
};

async function waitForEnvironmentMap(element, predicate, description, timeout = 5000) {
    const startTime = Date.now();

    while (true) {
        const value = effectiveEnvironmentMap(element);
        if (predicate(value))
            return value;

        if (Date.now() - startTime > timeout)
            throw new Error(`Timeout waiting for the effective environment map: ${description}`);

        await sleepForSeconds(0.1);
    }
}

const parseSceneGraph = text => {
    const entities = [];
    const openEntities = [];
    for (const line of text.split("\n")) {
        const depth = line.search(/\S/);
        const entityMatch = /^\s*\(entity(?: (.+))?$/.exec(line);
        if (entityMatch) {
            while (openEntities.length && openEntities.at(-1).depth >= depth)
                openEntities.pop();
            const entity = { name: entityMatch[1] ?? "", element: null, scale: [1, 1, 1], rotation: [0, 0, 0, 1], translation: [0, 0, 0], parent: openEntities.at(-1) ?? null, depth };
            entities.push(entity);
            openEntities.push(entity);
            continue;
        }

        const elementMatch = /^\s*\(element (.+)\)$/.exec(line);
        if (elementMatch && openEntities.length)
            openEntities.at(-1).element = elementMatch[1];

        const rotationMatch = /^\s*\(rotation (.+)\)$/.exec(line);
        if (rotationMatch && openEntities.length)
            openEntities.at(-1).rotation = rotationMatch[1].split(" ").map(Number);

        const scaleMatch = /^\s*\(scale (.+)\)$/.exec(line);
        if (scaleMatch && openEntities.length)
            openEntities.at(-1).scale = scaleMatch[1].split(" ").map(Number);

        const translationMatch = /^\s*\(translation (.+)\)$/.exec(line);
        if (translationMatch && openEntities.length)
            openEntities.at(-1).translation = translationMatch[1].split(" ").map(Number);
    }
    return entities;
};

const parentOfElement = (entities, label) => entities.find(entity => entity.element === label)?.parent;

const multiplyQuaternions = ([x1, y1, z1, w1], [x2, y2, z2, w2]) => [
    w1 * x2 + x1 * w2 + y1 * z2 - z1 * y2,
    w1 * y2 - x1 * z2 + y1 * w2 + z1 * x2,
    w1 * z2 + x1 * y2 - y1 * x2 + z1 * w2,
    w1 * w2 - x1 * x2 - y1 * y2 - z1 * z2,
];

const isIdentityRotation = ([x, y, z, w]) => Math.abs(Math.abs(w) - 1) < epsilon;

const rotationInAncestor = (entity, ancestor) => {
    let rotation = [0, 0, 0, 1];
    for (let current = entity; current && current !== ancestor; current = current.parent)
        rotation = multiplyQuaternions(current.rotation, rotation);
    return rotation;
};

const layerTreeAsTextOptions = {
    includeLayerClasses: 1 << 2,
    includeNames: 1 << 3,
    includeTransforms: 1 << 4,
};

const layerTreeProperties = {
    "layer sublayer transform": "sublayerTransform",
    "layer transform": "transform",
    "layer bounds": "bounds",
    "layer position": "position",
    "layer anchorPoint": "anchorPoint",
    "layer class": "className",
    "layer name": "name",
    "separated": "separated",
    "type": "type",
};

const parseLayerTree = text => {
    const layers = [];
    const openLayers = [];
    for (const line of (text ?? "").split("\n")) {
        const depth = line.search(/\S/);
        if (depth < 0)
            continue;

        while (openLayers.length && openLayers.at(-1).depth >= depth)
            openLayers.pop();

        const content = line.trim().replace(/\)+$/, "");
        if (content === "(" || content === "(CALayer tree root") {
            const layer = { depth, parent: openLayers.at(-1) ?? null, sublayers: [] };
            layer.parent?.sublayers.push(layer);
            layers.push(layer);
            openLayers.push(layer);
            continue;
        }

        const property = Object.keys(layerTreeProperties).find(name => content.startsWith(`(${name} `));
        if (property && openLayers.length)
            openLayers.at(-1)[layerTreeProperties[property]] = content.slice(property.length + 2);
    }
    return layers;
};

const layerDescendants = layer => layer.sublayers.flatMap(sublayer => [sublayer, ...layerDescendants(sublayer)]);

const layerTransformValues = layer => layer.transform ? layer.transform.replace(/[\[\]]/g, "").trim().split(/\s+/).map(Number) : [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1];

const portalLayerTreeOptions = layerTreeAsTextOptions.includeLayerClasses | layerTreeAsTextOptions.includeNames | layerTreeAsTextOptions.includeTransforms;

const uiProcessLayerTree = async element => parseLayerTree(await UIHelper.getCALayerTreeForCompositedElement(element, portalLayerTreeOptions));

const modelProcessLayerTree = async element => parseLayerTree(await internals.modelLayerTreeAsText(element, portalLayerTreeOptions));

const modelSceneGraph = async element => parseSceneGraph(await internals.modelSceneGraphAsText(element));

// The entities of hosted layers follow them as Core Animation commits, so a test waits for the scene graph it expects.
async function waitForSceneGraph(element, predicate, description, timeout = 5000) {
    const startTime = Date.now();

    while (true) {
        const entities = await modelSceneGraph(element);
        if (predicate(entities))
            return entities;

        if (Date.now() - startTime > timeout)
            throw new Error(`Timeout waiting for the scene graph: ${description}`);

        await sleepForSeconds(0.1);
    }
}

const parsesAsTypedOM = (name, value) => {
    const accepts = operation => {
        try {
            operation();
            return true;
        } catch (error) {
            if (error instanceof TypeError)
                return false;
            throw error;
        }
    };
    return accepts(() => CSSStyleValue.parse(name, value)) || accepts(() => CSSStyleValue.parseAll(name, value));
};

const presentationMode = element => internals.volumetricScenePresentationMode(element);

const requestVolumetricScene = element => {
    let promise;
    internals.withUserGesture(() => { promise = element.requestVolumetricScene(); });
    return promise;
};

const presentVolumetrically = async (test, portal) => {
    test.add_cleanup(() => portal.exitVolumetricScene());
    await requestVolumetricScene(portal);
    await waitFor(() => presentationMode(portal) === "volumetric", "the portal to be presented volumetrically");
};
