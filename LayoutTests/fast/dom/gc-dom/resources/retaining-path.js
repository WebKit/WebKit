// Leak debugging: prints the shortest retaining paths from GC roots to the documents that are still alive.
// Usage: await printRetainingPaths(identifiers) (identifiers: internals.documentIdentifier() values).
// Uses internals.gcDebuggingHeapSnapshot(), internals.gcCellAddressOfDocument() and internals.gcDOMPinnedCells().

function retainingPathsInSnapshot(json, targetAddresses, maxPaths)
{
    var snapshot = JSON.parse(json);
    var nodes = snapshot.nodes;
    var fields = 7;
    var count = nodes.length / fields;
    var idToIndex = new Map();
    var address = [];
    var className = [];
    var label = [];
    for (var i = 0; i < count; ++i) {
        idToIndex.set(nodes[i * fields], i);
        className.push(snapshot.nodeClassNames[nodes[i * fields + 2]]);
        label.push(snapshot.labels[nodes[i * fields + 4]] || "");
        address.push(nodes[i * fields + 5]);
    }
    var incoming = new Map();
    var edges = snapshot.edges;
    for (var e = 0; e < edges.length; e += 4) {
        var from = idToIndex.get(edges[e]);
        var to = idToIndex.get(edges[e + 1]);
        if (from === undefined || to === undefined)
            continue;
        var type = snapshot.edgeTypes[edges[e + 2]];
        var extra = edges[e + 3];
        var name = (type == "Property" || type == "Variable") ? snapshot.edgeNames[extra] : (type == "Index" ? "[" + extra + "]" : "");
        if (!incoming.has(to))
            incoming.set(to, []);
        incoming.get(to).push([from, type + (name ? " " + name : "")]);
    }
    var rootReason = new Map();
    var roots = snapshot.roots;
    for (var r = 0; r < roots.length; r += 3) {
        var index = idToIndex.get(roots[r]);
        if (index === undefined)
            continue;
        var reason = snapshot.labels[roots[r + 1]] + (roots[r + 2] ? " (" + snapshot.labels[roots[r + 2]] + ")" : "");
        rootReason.set(index, (rootReason.has(index) ? rootReason.get(index) + ", " : "") + reason);
    }
    var pinned = new Map();
    for (var line of internals.gcDOMPinnedCells()) {
        var parts = line.split(" ");
        pinned.set(parts[0], parts[1] + " pins=" + parts[2]);
    }
    function describe(i) {
        var text = className[i] + "@" + address[i];
        if (label[i])
            text += " '" + label[i].substring(0, 60) + "'";
        if (pinned.has(address[i]))
            text += " [PINNED " + pinned.get(address[i]) + "]";
        return text;
    }
    var output = [];
    for (var target of targetAddresses) {
        var targetIndex = address.indexOf(target);
        if (targetIndex < 0) {
            output.push("target " + target + " not in snapshot");
            continue;
        }
        // Backward BFS from the target until a root is found; collect up to maxPaths roots.
        var parent = new Map();
        parent.set(targetIndex, null);
        var queue = [targetIndex];
        var found = [];
        for (var q = 0; q < queue.length && found.length < maxPaths; ++q) {
            var current = queue[q];
            // Conservative roots are not recorded in the snapshot: a marked cell that nothing references was
            // most likely found on a stack.
            if (!rootReason.has(current) && !(incoming.get(current) || []).length)
                rootReason.set(current, "no recorded root (conservative scan?)");
            if (rootReason.has(current)) {
                found.push(current);
                continue;
            }
            for (var [from, edgeName] of (incoming.get(current) || [])) {
                if (parent.has(from))
                    continue;
                parent.set(from, [current, edgeName]);
                queue.push(from);
            }
        }
        output.push("Retaining paths of " + describe(targetIndex) + ": " + found.length);
        for (var root of found) {
            var lines = ["  ROOT " + rootReason.get(root)];
            for (var i = root; i !== undefined && i !== null; ) {
                var step = parent.get(i);
                lines.push("    " + describe(i) + (step ? "  --" + step[1] + "-->" : ""));
                i = step ? step[0] : null;
            }
            output.push(lines.join("\n"));
        }
    }
    return output.join("\n");
}

function printRetainingPaths(identifiers, maxPaths)
{
    var addresses = [];
    for (var identifier of identifiers) {
        if (internals.isDocumentAlive(identifier)) {
            try {
                addresses.push(internals.gcCellAddressOfDocument(identifier));
            } catch (e) { }
        }
    }
    if (!addresses.length)
        return;
    var text = retainingPathsInSnapshot(internals.gcDebuggingHeapSnapshot(), addresses, maxPaths || 3);
    var pre = document.createElement("pre");
    pre.textContent = "RETAINING PATHS\n" + text + "\nPINNED: " + internals.gcDOMPinnedObjects().join(", ");
    document.body.appendChild(pre);
    if (window.console)
        console.log(pre.textContent);
}
