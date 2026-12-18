import * as assert from "../../assert.js";
import { NARGS, EXPECT_FTL_CALLER, CLOBBERED, RETURNED, THREW, uleb, vecSection, str, callFromFTLCaller, warmUpFTLCaller, caught, inFTL } from "./prologue-stack-overflow.js";

const MAX_FRAMES_ABOVE_DEEPEST = 256;
const STACK_ARGS = 40; // More than fit in argument registers.
const MARK_A = 0xa00000;
const MARK_B = 0xb000000;

const I32 = 0x7f;
const I64 = 0x7e;
const V128 = 0x7b;

const hasSIMD = WebAssembly.validate(new Uint8Array([0x00, 0x61, 0x73, 0x6d, 0x01, 0x00, 0x00, 0x00, ...vecSection(1, [[0x60, 0x01, V128, 0x00]])]));

function funcType(params, results) {
    return [0x60, ...uleb(params.length), ...params, ...uleb(results.length), ...results];
}

// Every module's type section, where each T_* below is its entry's index.
const TYPES = {
    T_I32: funcType([], [I32]),
    T_SINK: funcType(new Array(NARGS).fill(I64), []),
    T_STACK_ARGS: funcType(new Array(STACK_ARGS).fill(I64), [I32]),
    T_SIMD: funcType(hasSIMD ? [V128] : [], [I32]),
    T_I32_I32: funcType([I32], [I32]),
    T_WIDE: funcType(new Array(NARGS).fill(I32), [I32]),
    T_VOID: funcType([], []),
};
const { T_I32, T_SINK, T_STACK_ARGS, T_SIMD, T_I32_I32, T_WIDE, T_VOID } = Object.fromEntries(Object.keys(TYPES).map((name, i) => [name, i]));

// OMG turns a return_call in an inlined function into a call, which leaves the tail caller's inlined frame below its callee.
const OMG_MAY_INLINE = jscOptions().useOMGJIT && jscOptions().wasmInliningMaximumDepth > 0;
const TAIL_CALLERS = ["tailCallBig", "tailCallImport", "tailCallIndirect", "tailCallStackArgs"];
// A prologue that overflows is zombified, and a tail call replaces its caller's frame, so the stack never starts at one of these.
const NEVER_ON_TOP = ["sink", "big", "bigWithHandler", "bigStackArgs", "bigSIMD", "wide", ...(OMG_MAY_INLINE ? [] : TAIL_CALLERS)];
// The JS frames between the sweep's recursion and a shape's entry.
const BELOW_ENTRY = ["recurse", "callFromFTLCaller", "liveAcrossCall", "catchAll", "callEntry", "entry"];

function i32Load(address) {
    return [0x41, address, 0x28, 0x02, 0x00];
}

function thenAddLoad(code) {
    return [...code, ...i32Load(0), 0x6a];
}

// (if (i32.load (i32.const 4)) (call $sink (i64.const 0) x NARGS)), which never calls $sink but makes the frame big in every tier.
function bigFrame(index) {
    return [...i32Load(4), 0x04, 0x40, ...new Array(NARGS).fill([0x42, 0x00]).flat(), 0x10, ...index("sink"), 0x0b];
}

// Yields -1 if code, which produces an i32, throws.
function withCatchAll(eh, code) {
    if (eh === "legacy")
        return [0x06, I32, ...code, 0x19, 0x41, 0x7f, 0x0b];
    return [0x02, I32, 0x02, 0x40, 0x1f, 0x40, 0x01, 0x02, 0x00, ...code, 0x0c, 0x02, 0x0b, 0x0b, 0x41, 0x7f, 0x0b];
}

// Apart from live, these call nothing, so the big ones can only throw from their prologues.
function calleeFunctions(eh) {
    const bigSIMD = { name: "bigSIMD", type: T_SIMD, locals: [[1, V128]], body: index => [...bigFrame(index), 0x20, 0, 0x20, 0, 0xfd, 0xae, 0x01, 0x21, 1, ...i32Load(0), 0x20, 1, 0xfd, 0x1b, 3, 0x6a] };
    return [
        { name: "sink", type: T_SINK, body: () => [] },
        { name: "big", type: T_I32, body: index => [...bigFrame(index), ...i32Load(0)] },
        { name: "bigWithHandler", type: T_I32, body: index => withCatchAll(eh, [...bigFrame(index), ...i32Load(0)]) },
        { name: "bigStackArgs", type: T_STACK_ARGS, body: index => [...bigFrame(index), ...i32Load(0), 0x20, 0, 0x20, STACK_ARGS - 1, 0x7c, 0xa7, 0x6a] },
        ...(hasSIMD ? [bigSIMD] : []),
        { name: "wide", type: T_WIDE, body: () => i32Load(0) },
        { name: "load", type: T_I32, body: () => i32Load(0) },
        { name: "live", type: T_I32, body: index => [0x10, ...index("hook"), ...i32Load(0)] },
    ];
}

function callerFunctions(eh) {
    const stackArgs = Array.from({ length: STACK_ARGS }, (_, i) => [0x42, i + 1]).flat();
    const lanes = [0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 7, 0, 0, 0];
    const callBigSIMD = { name: "callBigSIMD", type: T_I32, body: index => thenAddLoad([0xfd, 0x0c, ...lanes, 0x10, ...index("bigSIMD")]) };
    return [
        { name: "callImport", type: T_I32, body: index => thenAddLoad([0x10, ...index("importedBig")]) },
        { name: "tailCallBig", type: T_I32, body: index => [0x12, ...index("big")] },
        { name: "callTailCallBig", type: T_I32, body: index => thenAddLoad([0x10, ...index("tailCallBig")]) },
        { name: "tailCallImport", type: T_I32, body: index => [0x12, ...index("importedBig")] },
        { name: "callTailCallImport", type: T_I32, body: index => thenAddLoad([0x10, ...index("tailCallImport")]) },
        { name: "callIndirect", type: T_I32_I32, body: () => thenAddLoad([0x20, 0, 0x11, T_I32, 0x00]) },
        { name: "tailCallIndirect", type: T_I32_I32, body: () => [0x20, 0, 0x13, T_I32, 0x00] },
        { name: "callTailCallIndirect", type: T_I32_I32, body: index => thenAddLoad([0x20, 0, 0x10, ...index("tailCallIndirect")]) },
        { name: "tailCallStackArgs", type: T_I32, body: index => [...stackArgs, 0x12, ...index("bigStackArgs")] },
        { name: "callTailCallStackArgs", type: T_I32, body: index => thenAddLoad([0x10, ...index("tailCallStackArgs")]) },
        { name: "callWithHandler", type: T_I32, body: index => thenAddLoad(withCatchAll(eh, [0x10, ...index("big")])) },
        { name: "callBigWithHandler", type: T_I32, body: index => thenAddLoad([0x10, ...index("bigWithHandler")]) },
        ...(hasSIMD ? [callBigSIMD] : []),
    ];
}

// Every function is exported under its name, which the name section also gives it, and memory[0] holds marker.
function moduleBytes({ name, marker, imports, functions, table = null }) {
    const names = [...imports.map(i => i.name), ...functions.map(f => f.name)];
    const index = n => {
        assert.truthy(names.includes(n), n);
        return uleb(names.indexOf(n));
    };
    const code = functions.map(({ locals = [], body }) => {
        const bytes = [...uleb(locals.length), ...locals.flatMap(([count, type]) => [...uleb(count), type]), ...body(index), 0x0b];
        return [...uleb(bytes.length), ...bytes];
    });
    const subsection = (id, bytes) => [id, ...uleb(bytes.length), ...bytes];
    const nameSection = [...str("name"), ...subsection(0, str(name)), ...subsection(1, [...uleb(names.length), ...names.flatMap((n, i) => [...uleb(i), ...str(n)])])];
    return new Uint8Array([
        0x00, 0x61, 0x73, 0x6d, 0x01, 0x00, 0x00, 0x00,
        ...vecSection(1, Object.values(TYPES)),
        ...vecSection(2, imports.map(({ module, field, type }) => [...str(module), ...str(field), 0x00, type])),
        ...vecSection(3, functions.map(f => [f.type])),
        ...(table ? vecSection(4, [[0x70, 0x00, ...uleb(table.length)]]) : []),
        ...vecSection(5, [[0x00, 0x01]]),
        ...vecSection(7, functions.map((f, i) => [...str(f.name), 0x00, ...uleb(imports.length + i)])),
        ...(table ? vecSection(9, [[0x00, 0x41, 0x00, 0x0b, ...uleb(table.length), ...table.flatMap(index)]]) : []),
        ...vecSection(10, code),
        ...vecSection(11, [[0x00, 0x41, 0x00, 0x0b, 0x04, marker & 0xff, (marker >> 8) & 0xff, (marker >> 16) & 0xff, marker >>> 24]]),
        0x00, ...uleb(nameSection.length), ...nameSection,
    ]);
}

function instantiate(eh) {
    const hooks = { A: null, B: null };
    const hook = { module: "js", field: "hook", type: T_VOID, name: "hook" };
    const B = new WebAssembly.Instance(new WebAssembly.Module(moduleBytes({ name: "B", marker: MARK_B, imports: [hook], functions: calleeFunctions(eh) })),
        { js: { hook: () => hooks.B() } }).exports;
    const A = new WebAssembly.Instance(new WebAssembly.Module(moduleBytes({
        name: "A",
        marker: MARK_A,
        imports: [hook, { module: "b", field: "big", type: T_I32, name: "importedBig" }],
        functions: [...calleeFunctions(eh), ...callerFunctions(eh)],
        table: ["big", "importedBig"],
    })), { js: { hook: () => hooks.A() }, b: { big: B.big } }).exports;
    return { eh, A, B, hooks };
}

function shapes({ eh, A, B }) {
    const AA = MARK_A + MARK_A;
    const AB = MARK_A + MARK_B;
    const getter = get => Object.defineProperty({ }, "x", { get, enumerable: true });
    const viaGetter = { big: getter(B.big), wide: getter(B.wide), load: getter(B.load) };
    const all = [
        { name: "cross-instance call", entry: A.callImport, expected: AB, top: "callImport@" },
        { name: "return_call", entry: A.callTailCallBig, expected: AA, top: "callTailCallBig@", inlinedTop: "tailCallBig@" },
        { name: "cross-instance return_call", entry: A.callTailCallImport, expected: AB, top: "callTailCallImport@", inlinedTop: "tailCallImport@" },
        { name: "call_indirect", entry: () => A.callIndirect(0), expected: AA, top: "callIndirect@" },
        { name: "cross-instance call_indirect", entry: () => A.callIndirect(1), expected: AB, top: "callIndirect@" },
        { name: "return_call_indirect", entry: () => A.callTailCallIndirect(0), expected: AA, top: "callTailCallIndirect@", inlinedTop: "tailCallIndirect@" },
        { name: "cross-instance return_call_indirect", entry: () => A.callTailCallIndirect(1), expected: AB, top: "callTailCallIndirect@", inlinedTop: "tailCallIndirect@" },
        { name: "return_call with stack arguments", entry: A.callTailCallStackArgs, expected: AA + 1 + STACK_ARGS, top: "callTailCallStackArgs@", inlinedTop: "tailCallStackArgs@" },
        { name: `${eh} handler in the caller`, entry: A.callWithHandler, expected: AA, top: "callWithHandler@", handlers: true },
        { name: `${eh} handler in the callee`, entry: A.callBigWithHandler, expected: AA, top: "callBigWithHandler@", handlers: true },
        ...(hasSIMD ? [{ name: "SIMD callee", entry: A.callBigSIMD, expected: AA + 14, top: "callBigSIMD@" }] : []),
        // A host function's own stack check also starts the stack at it, so only count heights where the same call into a small wasm function fit.
        { name: "JSON.parse reviver", entry: () => JSON.parse("0", B.big), control: () => JSON.parse("0", B.load), expected: MARK_B, top: "parse@" },
        { name: "JSON.parse reviver with NARGS params", entry: () => JSON.parse("0", B.wide), control: () => JSON.parse("0", B.load), expected: MARK_B, top: "parse@" },
        { name: "getter from JSON.stringify", entry: () => JSON.stringify(viaGetter.big), control: () => JSON.stringify(viaGetter.load), expected: `{"x":${MARK_B}}`, top: "stringify@" },
        { name: "getter with NARGS params from JSON.stringify", entry: () => JSON.stringify(viaGetter.wide), control: () => JSON.stringify(viaGetter.load), expected: `{"x":${MARK_B}}`, top: "stringify@" },
    ];
    return eh === "legacy" ? all : all.filter(s => s.handlers);
}

const ESCAPED = 2;

// Calls entry from liveAcrossCall at every height above the deepest point of a JS recursion, recording what happened for checkSweep.
function sweep(entry, control) {
    const size = MAX_FRAMES_ABOVE_DEEPEST + 1;
    const outcomes = new Int32Array(size);
    const controlOutcomes = new Int32Array(size).fill(RETURNED);
    const errors = new Array(size).fill(null);
    const results = new Array(size).fill(null);
    const ftl = new Uint8Array(size);
    const intact = new Uint8Array(size);
    let result = null;
    const callEntry = () => { result = entry(); };
    const callControl = () => { control(); };
    // Compile these while there is stack left to compile them with.
    callEntry();
    if (control)
        callControl();
    let height = -1;
    function recurse(a, b, c, d) {
        try {
            recurse(a + 1, b + 2, c + 3, d + 4);
        } catch (e) {
            if (!(e instanceof RangeError))
                throw e;
        }
        if (++height >= size)
            return;
        const x = a * 7, y = b * 11, z = c * 13, w = d * 17;
        if (control) {
            try {
                controlOutcomes[height] = callFromFTLCaller(callControl);
            } catch {
                controlOutcomes[height] = ESCAPED;
            }
        }
        result = null;
        try {
            const outcome = callFromFTLCaller(callEntry);
            outcomes[height] = outcome;
            ftl[height] = inFTL;
            if (outcome === THREW)
                errors[height] = caught;
        } catch (e) {
            outcomes[height] = ESCAPED;
            errors[height] = e;
        }
        results[height] = result;
        intact[height] = x === a * 7 && y === b * 11 && z === c * 13 && w === d * 17 && b === 2 * a && c === 3 * a && d === 4 * a;
    }
    recurse(0, 0, 0, 0);
    return { outcomes, controlOutcomes, errors, results, ftl, intact };
}

function checkSweep(shape, { outcomes, controlOutcomes, errors, results, ftl, intact }) {
    let overflowsInCallee = 0;
    for (let k = 0; k < outcomes.length; ++k) {
        const where = `${shape.name}, k=${k}`;
        assert.truthy(intact[k], `${where}: values live across the call were clobbered`);
        // A callee save the overflowing prologue failed to restore surfaces in FTL code as a clobbered value or a crash.
        assert.truthy(outcomes[k] !== CLOBBERED, `${where}: a value live across the call was clobbered`);
        assert.truthy(controlOutcomes[k] !== CLOBBERED, `${where}: a value live across the control call was clobbered`);
        if (outcomes[k] === RETURNED) {
            // Memory loads in both instances still see their own memories after an overflow.
            assert.eq(results[k], shape.expected, `${where}: wrong result`);
            continue;
        }
        assert.truthy(errors[k] instanceof RangeError, `${where}: ${errors[k]}`);
        const top = errors[k].stack.split("\n")[0];
        assert.falsy(NEVER_ON_TOP.some(name => top.startsWith(name + "@")), `${where}: ${top}`);
        // Otherwise the stack starts at the shape's caller or, if that overflowed first, below it.
        const atCaller = top.startsWith(shape.top) || (OMG_MAY_INLINE && shape.inlinedTop && top.startsWith(shape.inlinedTop));
        assert.truthy(atCaller || BELOW_ENTRY.some(name => top.startsWith(name + "@")), `${where}: ${top}`);
        if (outcomes[k] === THREW && atCaller && controlOutcomes[k] === RETURNED && (ftl[k] || !EXPECT_FTL_CALLER))
            ++overflowsInCallee;
    }
    // A prologue that overflows is zombified, so the stack starts at its caller, here under liveAcrossCall in FTL.
    assert.truthy(overflowsInCallee, `${shape.name}: no overflow started the stack at ${shape.top}`);
}

// With the JIT, wasm frames of both instances are live below the sweep and load from their memories after it.
function underLiveFrames({ A, B, hooks }, run) {
    // The live frames need wasm-to-JS calls, which crash in ASan builds with --useJIT=0.
    if (!jscOptions().useJIT) {
        run();
        return;
    }
    hooks.B = run;
    hooks.A = () => assert.eq(B.live(), MARK_B, "B's memory after the sweep");
    assert.eq(A.live(), MARK_A, "A's memory after the sweep");
}

export function test() {
    warmUpFTLCaller(callFromFTLCaller);
    for (const instances of [instantiate("legacy"), instantiate("try_table")]) {
        for (const shape of shapes(instances)) {
            assert.eq(shape.entry(), shape.expected, `${shape.name}: wrong result`);
            underLiveFrames(instances, () => checkSweep(shape, sweep(shape.entry, shape.control)));
            assert.eq(instances.A.load(), MARK_A, `${shape.name}: A's memory`);
            assert.eq(instances.B.load(), MARK_B, `${shape.name}: B's memory`);
        }
    }
}
