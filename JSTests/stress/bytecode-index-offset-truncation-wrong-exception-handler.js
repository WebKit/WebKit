//@ skip if $secAccel4Removed
//@ skip if $buildType == "debug" or $addressBits <= 32
//@ memoryHog!
//@ slow!
//@ runDefault

// A throw at a bytecode offset at or above 2^30 must not be resolved to the wrong exception handler.
//
// BytecodeIndex packs a 2-bit checkpoint into a 32-bit word, so offsets above BytecodeIndex::maxOffset
// come back naming a different but entirely plausible position in the same stream: offset T reads as
// T - 2^30. Handler ranges are stored as full uint32 offsets, so the lookup matches an unrelated
// handler instead of failing, and the catch-liveness metadata read that follows goes out of bounds.
//
// The function is laid out as
//
//     try { filler }  catch (e) { return "wrong handler" }   // handler A
//     try { null.x }  catch (e) { return "caught" }          // handler B
//     return "escaped"
//
// with the filler sized so the throw in handler B sits past 2^30, which truncates to an offset inside
// handler A. The decoy handler A is what makes this a test for the truncation rather than merely for
// the existence of a size limit.

const NUM_VARS = 45000;  // above 32768, so x's register forces wide32 operands
const ADDS = 98;         // additions per filler element

const names = [];
for (let i = 0; i < NUM_VARS; i++)
    names.push("v" + i);
names.push("x");
const header = "var " + names.join(",") + ";x=0;";
const element = "x+".repeat(ADDS) + "x";

function bodyFor(elements) {
    return header
        + "try{\n" + (element + ";\n").repeat(elements) + "}catch(e){return 'wrong handler'}\n"
        + "try{null.x}catch(e){return 'caught'}\n"
        + "return 'escaped';";
}

// Stream size is affine in the element count: each element is ADDS wide32 op_adds, and the jumps
// around the two catch blocks are short and stay short however long the filler gets. Measuring the
// per-element cost rather than hard-coding it keeps the test correctly sized if op_add's encoding
// changes. The constant term is positive, so ignoring it can only overshoot the target.
//
// The size is read out of the short CodeBlock dump, which ends in it:
//   anonymous#A10Ov1:[0x1091e8580->0x1091b5380, LLIntFunctionCall, 4387]
function measure(elements) {
    const f = new Function(bodyFor(elements));
    f();  // bytecode is generated on first call, and $vm.codeBlockFor needs the linked CodeBlock
    const dump = String($vm.codeBlockFor(f));
    const match = /,\s*(\d+)\]\s*$/.exec(dump);
    if (!match)
        throw new Error("cannot read a bytecode size out of: " + dump);
    return parseInt(match[1]);
}
const stride = measure(4) - measure(3);
if (stride <= 0)
    throw new Error("bytecode size did not grow with the element count; stride came out " + stride);

// Overshoot 2^30 a little: the throw sits some dozens of bytes before the end of the stream, and it
// is the throw's offset that has to clear the boundary.
const elements = Math.ceil((0x40000000 + 4096) / stride);

let result;
let refused = null;
try {
    result = new Function(bodyFor(elements))();
} catch (e) {
    refused = e;
}

if (result === "wrong handler")
    throw new Error("a throw at a bytecode offset >= 2^30 was handled by an unrelated catch");
if (!refused)
    throw new Error("a stream over 2^30 bytes was compiled; the function returned " + result);
if (!(refused instanceof RangeError))
    throw new Error("Expected RangeError but got: " + refused);
