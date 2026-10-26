//@ skip if $secAccel4Removed
//@ slow!
//@ runDefault("--maxPerThreadStackUsage=1073741824")

// Yarr's recursion limit comes from the thread's real stack, not maxPerThreadStackUsage, and its size
// depends on how the process was launched. Lift the JavaScript limit to the real one so the recursion
// below can use up nearly all of it, and size the pattern from the deepest nesting Yarr can parse here.
const captureCount = 40;
function makePattern(nestingDepth) {
    return '(?:'.repeat(nestingDepth) + '(a)'.repeat(captureCount) + ')'.repeat(nestingDepth) + '|x{2147483647}x{2}';
}
function parses(nestingDepth) {
    try { new RegExp(makePattern(nestingDepth)); return true; } catch { return false; }
}
let parseableDepth = 1000;
while (parses(parseableDepth * 2))
    parseableDepth *= 2;
const pattern = makePattern(parseableDepth);

// Valid at shallow depth, which is the state that gets serialized.
let holder = new RegExp(pattern);

function probe(n) { if (n <= 0) return 0; return probe(n - 1) + 1; }
let low = 0;
let high = 1 << 20;
while (low < high) {
    let mid = (low + high + 1) >> 1;
    try { probe(mid); low = mid; } catch { high = mid - 1; }
}
const maxDepth = low;

// Collect from getters that run after the RegExp has been serialized, so that the weak RegExpCache
// entry for the pattern is gone by the time the deserializer re-parses it and it has to build a
// fresh cell.
function scrub(n) { if (n <= 0) { gc(); return 0; } return scrub(n - 1) + 1; }

let result;
function clone() {
    let source = {
        get a() { let regExp = holder; holder = null; return regExp; },
        b: { get c() { scrub(300); scrub(300); return 1; } },
        d: { get e() { scrub(300); return 2; } },
    };
    result = structuredClone(source);
    return 0;
}
function recurse(n) { if (n <= 0) return clone(); return recurse(n - 1) + 1; }

// Deep enough that Yarr's offset setup runs out of native stack, shallow enough that the JavaScript
// recursion itself still fits. The exact fraction depends on the build's stack budget, so try several
// until one of them works.
let rejected = false;
for (let fraction of [0.85, 0.8, 0.75, 0.7, 0.65, 0.6]) {
    holder = holder || new RegExp(pattern);
    result = null;
    try {
        recurse(Math.floor(maxDepth * fraction));
    } catch (error) {
        if (error.message.includes("could not be cloned")) {
            // The deserializer refused the construction-failed RegExp, which is the fix.
            rejected = true;
            break;
        }
        // The JavaScript stack overflowed before we got to the RegExp; try a shallower frame.
        continue;
    }

    // Deserialization succeeded, so the RegExp has to be usable. Before the fix this is where a
    // construction-failed cell showed up: the first match throws the construction error and resets
    // the cell, and the second one recompiles it and overflows the caller's result buffer.
    let deserialized = result.a;
    let first;
    let firstError = null;
    try { first = deserialized.test("a"); } catch (error) { firstError = error; }
    let second = deserialized.test("a");
    if (firstError)
        throw new Error(`deserializer handed out a construction-failed RegExp: ${firstError.message}`);
    if (first !== second)
        throw new Error(`deserialized RegExp matched inconsistently: ${first} then ${second}`);
    break;
}

if (!rejected)
    throw new Error(`never reached a stack depth where deserializing the pattern fails (maxDepth ${maxDepth})`);
