//@ requireOptions("--useDollarVM=1")

function shouldBe(actual, expected) {
    if (actual !== expected)
        throw new Error(`bad value: ${String(actual)}, expected ${String(expected)}`);
}

let saved = new $vm.SimpleObject;
let snapshot;
async function takeSnapshot() {
    await 0;
    snapshot = generateHeapSnapshot();
}
await takeSnapshot();
shouldBe(typeof saved, "object");

let classNameForNode = new Map();
for (let i = 0; i < snapshot.nodes.length; i += 4)
    classNameForNode.set(snapshot.nodes[i], snapshot.nodeClassNames[snapshot.nodes[i + 2]]);

let savedNodes = [];
for (let [nodeId, className] of classNameForNode) {
    if (className === "SimpleObject")
        savedNodes.push(nodeId);
}
shouldBe(savedNodes.length, 1);

let edges = 0;
for (let i = 0; i < snapshot.edges.length; i += 4) {
    if (snapshot.edges[i + 1] === savedNodes[0] && classNameForNode.get(snapshot.edges[i]) === "JSModuleEnvironment")
        ++edges;
}
shouldBe(edges, 1);
