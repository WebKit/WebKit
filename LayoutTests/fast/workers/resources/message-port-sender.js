onmessage = event => {
    const port = event.ports[0];
    let sequence = 0;
    setInterval(() => port.postMessage(sequence++), 5);
};
