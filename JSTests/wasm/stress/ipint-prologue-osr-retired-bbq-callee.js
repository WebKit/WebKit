//@ skip unless $isOMGPlatform
//@ runDefaultWasm("--useDollarVM=1", "--useWasmIPIntLoopOSR=false", "--useConcurrentJIT=0", "--thresholdForBBQOptimizeAfterWarmUp=50", "--thresholdForBBQOptimizeSoon=10", "--thresholdForOMGOptimizeAfterWarmUp=200", "--thresholdForOMGOptimizeSoon=50")

// IPInt prologue OSR must not compile a new BBQCallee while a retired BBQCallee is alive,
// and must allow re-tiering once that retired BBQCallee has been destroyed.

const bytes = new Uint8Array([
    0x00, 0x61, 0x73, 0x6d, 0x01, 0x00, 0x00, 0x00,
    // types: (i32) -> (), (i32, i32) -> i32
    0x01, 0x0b, 0x02, 0x60, 0x01, 0x7f, 0x00, 0x60, 0x02, 0x7f, 0x7f, 0x01, 0x7f,
    // import: m.g : type 0
    0x02, 0x07, 0x01, 0x01, 0x6d, 0x01, 0x67, 0x00, 0x00,
    // func: A : type 1
    0x03, 0x02, 0x01, 0x01,
    // export: "A" -> func 1
    0x07, 0x05, 0x01, 0x01, 0x41, 0x00, 0x01,
    // code: if (p0) call g(p0); loop (p1 times); return 7
    0x0a, 0x23, 0x01, 0x21, 0x00,
    0x20, 0x00, 0x04, 0x40, 0x20, 0x00, 0x10, 0x00, 0x0b,
    0x02, 0x40, 0x03, 0x40,
    0x20, 0x01, 0x45, 0x0d, 0x01,
    0x20, 0x01, 0x41, 0x01, 0x6b, 0x21, 0x01, 0x0c, 0x00,
    0x0b, 0x0b,
    0x41, 0x07, 0x0b,
]);

let A, bbq1 = 0;
const ids = () => $vm.wasmCalleeIDs(A);

function drive(pred, label) {
    for (let i = 0; i < 1e5; ++i) {
        if (pred(ids()))
            return;
        A(0, 1);
    }
    throw new Error(`gave up waiting for ${label}`);
}

A = new WebAssembly.Instance(new WebAssembly.Module(bytes), {
    m: {
        g(depth) {
            if (depth === 2) {
                if (A(1, 200) !== 7)
                    throw new Error("bad inner result");
                const [bbq, omg, retired] = ids();
                if (bbq !== bbq1 || !omg || !retired)
                    throw new Error(`expected retired BBQ1 (${bbq1}) intact, got [${bbq}, ${omg}, ${retired}]`);
                for (let i = 0; i < 50 && ids()[0]; ++i)
                    fullGC();
                if (ids()[0])
                    throw new Error("retired BBQ1 was not collected");
                return;
            }
            drive(s => s[0], "BBQ1");
            bbq1 = ids()[0];
            drive(s => s[1] && s[2], "OMG with BBQ1 retired");
        }
    }
}).exports.A;

if (A(2, 200) !== 7)
    throw new Error("bad outer result");

const [bbq2, omg, retired] = ids();
if (!bbq2 || bbq2 === bbq1 || !omg || retired)
    throw new Error(`expected fresh BBQ2 after BBQ1 (${bbq1}) destruction, got [${bbq2}, ${omg}, ${retired}]`);
