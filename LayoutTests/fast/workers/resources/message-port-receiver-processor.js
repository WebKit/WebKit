class MessagePortReceiver extends AudioWorkletProcessor {
    constructor()
    {
        super();
        let measuring = false;
        let lastArrival = 0;
        let maxGap = 0;
        let lastSequence = -1;
        let inOrder = true;

        this.port.onmessage = event => {
            if (event.data == "stop") {
                maxGap = Math.max(maxGap, Date.now() - lastArrival);
                this.port.postMessage({ maxGap, inOrder });
                return;
            }

            event.ports[0].onmessage = event => {
                if (event.data != lastSequence + 1)
                    inOrder = false;
                lastSequence = event.data;

                const now = Date.now();
                if (measuring)
                    maxGap = Math.max(maxGap, now - lastArrival);
                else if (event.data == 20) {
                    // By now the messages no longer take the first, main thread dependent, path.
                    measuring = true;
                    this.port.postMessage("ready");
                }
                lastArrival = now;
            };
        };
    }

    process()
    {
        return true;
    }
}

registerProcessor("message-port-receiver", MessagePortReceiver);
