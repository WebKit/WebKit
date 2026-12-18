"use strict";

let port = null;
let expected = 0;
let received = 0;

onmessage = event => {
    const command = event.data;
    if (event.ports.length)
        port = event.ports[0];

    switch (command.name) {
    case "echo":
        port.onmessage = message => port.postMessage(message.data);
        break;
    case "receive":
        expected = command.count;
        port.onmessage = () => {
            if (++received % expected === 0)
                postMessage("done");
        };
        break;
    case "send":
        for (let i = 0; i < command.count; ++i)
            port.postMessage(i);
        break;
    case "ping": {
        let remaining = command.count;
        const start = performance.now();
        port.onmessage = () => {
            if (--remaining)
                port.postMessage(0);
            else
                postMessage(performance.now() - start);
        };
        port.postMessage(0);
        break;
    }
    }
};
