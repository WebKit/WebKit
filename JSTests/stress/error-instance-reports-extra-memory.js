//@ runDefault

// ErrorInstance reports its off-heap StackFrame vectors as GC extra memory, and releases that accounting once collected or materialized.

function shouldBeAtLeast(actual, expected, description)
{
    if (actual < expected)
        throw new Error(`${description}: ${actual} < ${expected}`);
}

const count = 4000;
const minStackTraceBytes = 512;

let live = [];
function allocateErrors(capture)
{
    for (let i = 0; i < count; ++i) {
        let error = new Error("x");
        if (capture)
            Error.captureStackTrace(error);
        live.push(error);
    }
}
noInline(allocateErrors);

fullGC();
let baseline = $vm.heapExtraMemorySize();

allocateErrors(false);
edenGC();
let afterErrors = $vm.heapExtraMemorySize();
shouldBeAtLeast(afterErrors - baseline, count * minStackTraceBytes, "ErrorInstance stack trace extra memory after Eden GC");

fullGC();
let afterErrorsFull = $vm.heapExtraMemorySize();
shouldBeAtLeast(afterErrorsFull - baseline, count * minStackTraceBytes, "ErrorInstance stack trace extra memory after Full GC");

live.length = 0;
fullGC();
let afterRelease = $vm.heapExtraMemorySize();
shouldBeAtLeast(afterErrorsFull - afterRelease, count * minStackTraceBytes / 2, "ErrorInstance extra memory reclaimed after Full GC");

allocateErrors(true);
fullGC();
let afterCapture = $vm.heapExtraMemorySize();
shouldBeAtLeast(afterCapture - afterRelease, count * minStackTraceBytes * 2, "Error.captureStackTrace extra memory after Full GC");

live.length = 0;
fullGC();
let afterCaptureRelease = $vm.heapExtraMemorySize();
shouldBeAtLeast(afterCapture - afterCaptureRelease, count * minStackTraceBytes, "captured stack trace extra memory reclaimed after Full GC");
