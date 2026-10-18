//@ skip if $secAccel4Removed
//@ skip if $buildType == "debug"
//@ slow!
//@ runDefault("--thresholdForJITAfterWarmUp=10", "--thresholdForJITSoon=10", "--thresholdForOptimizeAfterWarmUp=100000", "--thresholdForOptimizeSoon=100000", "--thresholdForOptimizeAfterLongWarmUp=100000")

// pin() runs on the mutator while a concurrent DFG compile is replaying the same structure's
// transition chain. If the compiler misses the accessor attribute change, it folds x.t into a
// plain load and the GetterSetter cell itself leaks to script.

const attempts = 400;
const sitesPerFunction = 3;
const propertyCount = 200;
const deletedPropertyCount = 99;

var g0 = 0, g1 = 0, g2 = 0;
var baselineProbe = {};

function makeF(iteration) {
    let body = "// " + iteration + "\nif (x === baselineProbe) return $vm.baselineJITTrue();\n";
    for (let i = 0; i < sitesPerFunction; ++i) {
        body += "x.q;\n";
        body += "g" + i + " = x.t;\n";
    }
    body += "return 0;";
    return new Function("x", body);
}

function check() {
    for (let value of [g0, g1, g2]) {
        if (value !== 999 && value !== 2)
            throw new Error("bad value: " + describe(value));
    }
}
noInline(check);

// Calls from a function this large clear f's ShouldAlwaysBeInlined, so f gets its own DFG compile.
const bigCaller = (function () {
    let source = "if (o === null) {\n";
    for (let i = 0; i < 3000; ++i)
        source += "o = o + " + i + ";\n";
    source += "}\nreturn f(o);";
    return new Function("f", "o", source);
})();

function makeTestObject() {
    let object = {};
    for (let i = 0; i < propertyCount; ++i)
        object["p" + i] = i;
    object.q = 1;
    object.t = 2;
    // The delete IC would flatten the dictionary; Reflect.deleteProperty keeps the deletion chain.
    for (let i = 0; i < deletedPropertyCount; ++i)
        Reflect.deleteProperty(object, "p" + i);
    return object;
}

function spin(n) {
    let x = 0;
    for (let i = 0; i < n; ++i)
        x += i;
    return x;
}
noInline(spin);

function addProperty(object) { object.fresh = 1; }
noInline(addProperty);

function attempt(iteration, delay) {
    let object = makeTestObject();
    let f = makeF(iteration);

    for (let i = 0; i < 25; ++i)
        f(object);
    for (let i = 0; i < 400 && !f(baselineProbe); ++i)
        spin(20000);
    for (let i = 0; i < 25; ++i)
        f(object);
    bigCaller(f, object);

    Object.defineProperty(object, "t", { get() { return 999; }, configurable: true });
    for (let i = 0; i < 25; ++i)
        f(object);

    // Drop the unpinned property table so the compiler has to replay the transition chain.
    edenGC();

    optimizeNextInvocation(f);
    f(object);

    spin(delay);
    addProperty(object);

    let compiled = false;
    for (let i = 0; i < 200000; ++i) {
        f(object);
        check();
        if (!compiled && !(i & 63) && numberOfDFGCompiles(f) >= 1)
            compiled = true;
        if (compiled && (i & 63) === 40)
            break;
    }
}

let spinUnitsPerMs;
{
    let start = Date.now();
    let units = 0;
    while (Date.now() - start < 50) {
        spin(100000);
        units += 100000;
    }
    spinUnitsPerMs = units / (Date.now() - start);
}

const sweepMs = 8;
const sweepSteps = 1600;
for (let iteration = 0; iteration < attempts; ++iteration) {
    let step = (iteration * 1237) % sweepSteps;
    let delay = Math.floor(step * sweepMs * spinUnitsPerMs / sweepSteps) + ((iteration * 7919) % 97);
    attempt(iteration, delay);
}
