onmessage = async (event) => {
    const outcome = await fetch('http://127.0.0.1:8800/resources/testharness.js', { mode: 'no-cors' })
        .then(() => 'loaded', () => 'blocked');
    event.source.postMessage(outcome);
};
