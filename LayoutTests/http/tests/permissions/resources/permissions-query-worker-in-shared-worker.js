onconnect = (event) => {
    const port = event.ports[0];
    const worker = new Worker("permissions-query-nested-worker.js");
    worker.onmessage = (message) => port.postMessage(message.data);
    port.onmessage = () => worker.postMessage(1);
};
