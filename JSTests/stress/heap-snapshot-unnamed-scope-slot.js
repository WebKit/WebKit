function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error(`bad value: ${actual}, expected ${expected}`);
}

// The function declaration takes the parameter's name, so the parameter's scope slot has no
// SymbolTable entry. The object is reachable only through that slot, via arguments[0].
function shadowedParameter(a, b) {
    function a() { }
    return [arguments, () => b];
}

function duplicateParameter(c, c) {
    return [arguments, () => c];
}

let keep = [
    shadowedParameter(new $vm.SimpleObject, 1),
    duplicateParameter(new $vm.SimpleObject, 2),
];

let snapshot = generateHeapSnapshot();

let classNameForNode = new Map();
for (let i = 0; i < snapshot.nodes.length; i += 4)
    classNameForNode.set(snapshot.nodes[i], snapshot.nodeClassNames[snapshot.nodes[i + 2]]);

let simpleObjects = [];
for (let [nodeId, className] of classNameForNode) {
    if (className === "SimpleObject")
        simpleObjects.push(nodeId);
}
shouldBe(simpleObjects.length, 2);

for (let nodeId of simpleObjects) {
    let retainedByEnvironment = false;
    for (let i = 0; i < snapshot.edges.length; i += 4) {
        if (snapshot.edges[i + 1] === nodeId && classNameForNode.get(snapshot.edges[i]) === "JSLexicalEnvironment")
            retainedByEnvironment = true;
    }
    shouldBe(retainedByEnvironment, true);
}
