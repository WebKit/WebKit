let inSyncLoad = 0;
let reentered = false;

const registry = new FinalizationRegistry(function () {
    if (inSyncLoad > 0)
        reentered = true;
});

function dropTargets(count)
{
    for (let i = 0; i < count; ++i) {
        (function () {
            const target = { i: i, pad: [i, i, i, i, i, i, i, i] };
            registry.register(target, i);
        })();
    }
}

function churnHeap(iterations)
{
    let sink = null;
    for (let i = 0; i < iterations; ++i)
        sink = { i: i, a: [i, i + 1, i + 2], s: "garbage" };
    return sink;
}

onmessage = function (event) {
    const config = event.data || {};
    const rounds = config.rounds || 6;
    const delay = config.delay || 800;

    for (let round = 0; round < rounds && !reentered; ++round) {
        dropTargets(64);
        churnHeap(200000);

        ++inSyncLoad;
        try {
            importScripts("/resources/slow-script.pl?delay=" + delay + "&round=" + round);
        } catch (e) {
        } finally {
            --inSyncLoad;
        }
    }

    postMessage({ type: "done", reentered: reentered });
};
