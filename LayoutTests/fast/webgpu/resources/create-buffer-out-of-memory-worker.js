let device;

self.onmessage = async ({ data }) => {
    try {
        if (!device) {
            const adapter = await navigator.gpu.requestAdapter();
            device = await adapter.requestDevice();
        }

        device.pushErrorScope("out-of-memory");
        const buffer = device.createBuffer({
            size: data.size,
            usage: GPUBufferUsage.STORAGE,
        });
        const error = await device.popErrorScope();
        if (!error)
            buffer.destroy();

        self.postMessage({
            errorType: error ? error.constructor.name : null,
            errorMessage: error ? error.message : null,
        });
    } catch (e) {
        self.postMessage({ exception: String(e) });
    }
};
