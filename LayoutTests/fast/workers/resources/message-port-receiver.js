let measuring = false;
let lastArrival = 0;
let maxGap = 0;
let lastSequence = -1;
let inOrder = true;

onmessage = event => {
    if (event.data == "stop") {
        measuring = false;
        maxGap = Math.max(maxGap, performance.now() - lastArrival);
        postMessage({ maxGap, inOrder });
        return;
    }

    event.ports[0].onmessage = event => {
        if (event.data != lastSequence + 1)
            inOrder = false;
        lastSequence = event.data;

        const now = performance.now();
        if (measuring)
            maxGap = Math.max(maxGap, now - lastArrival);
        else if (event.data == 20) {
            // By now the messages no longer take the first, main thread dependent, path.
            measuring = true;
            postMessage("ready");
        }
        lastArrival = now;
    };
};
