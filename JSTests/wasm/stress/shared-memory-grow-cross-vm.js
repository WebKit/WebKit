//@ skip if $secAccel4Removed
//@ skip if $memoryLimited
//@ requireOptions("--useConcurrentGC=0")

const PAD = 20000;

// (module (import "env" "mem" (memory 1 60000 shared)))
const importBytes = [0x00,0x61,0x73,0x6d,0x01,0x00,0x00,0x00,0x02,0x0f,0x01,0x03,0x65,0x6e,0x76,0x03,0x6d,0x65,0x6d,0x02,0x03,0x01,0xe0,0xd4,0x03];
// (module (func))
const emptyBytes = [0x00,0x61,0x73,0x6d,0x01,0x00,0x00,0x00,0x01,0x04,0x01,0x60,0x00,0x00,0x03,0x02,0x01,0x00,0x0a,0x04,0x01,0x02,0x00,0x0b];

const mem = new WebAssembly.Memory({ initial: 1, maximum: 4096, shared: true });
const sig = new Int32Array(mem.buffer);

const worker = `
    const mImport = new WebAssembly.Module(new Uint8Array([${importBytes}]));
    const mEmpty  = new WebAssembly.Module(new Uint8Array([${emptyBytes}]));
    let shared = null;
    $.agent.receiveBroadcast(function (m) { shared = m; });
    let sig = new Int32Array(shared.buffer);

    (function setup() {
        let pad = [];
        for (let i = 0; i < ${PAD}; i++)
            pad.push(new WebAssembly.Instance(mEmpty));
        let target = new WebAssembly.Instance(mImport, { env: { mem: shared } });
        target = null;
        pad = null;
    })();

    Atomics.store(sig, 0, 1);
    shared = null;
    sig = null;

    fullGC();
    fullGC();
    $.agent.report("done");
`;

$.agent.start(worker);
$.agent.broadcast(mem, 0);

while (Atomics.load(sig, 0) === 0) { }

let full = false;
while ($.agent.getReport() === null) {
    for (let k = 0; k < 200 && !full; k++) {
        try {
            mem.grow(1);
        } catch (e) {
            if (!(e instanceof RangeError))
                throw e;
            full = true;
        }
    }
}
