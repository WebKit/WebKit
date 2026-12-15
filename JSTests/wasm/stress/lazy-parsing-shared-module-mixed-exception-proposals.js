//@ requireOptions("--useWasmIPIntLazyParsing=true")
import * as assert from '../assert.js';

const Section = { Type: 1, Function: 3, Export: 7, Code: 10 };
const Type = { Void: 0x40, Func: 0x60, I32: 0x7f };
const Op = {
    Block: 0x02,
    Try: 0x06,
    End: 0x0b,
    CatchAll: 0x19,
    TryTable: 0x1f,
    I32Const: 0x41,
};
const CatchKind = { CatchAll: 0x02 };
const mixedProposalMessage = "Module uses both legacy exceptions and try_table";

function leb(value) {
    const result = [];
    do {
        let byte = value & 0x7f;
        value >>>= 7;
        if (value)
            byte |= 0x80;
        result.push(byte);
    } while (value);
    return result;
}

function section(id, payload) {
    return [id, ...leb(payload.length), ...payload];
}

function functionBody(code) {
    const withLocals = [0x00, ...code];
    return [...leb(withLocals.length), ...withLocals];
}

function exportEntry(name, index) {
    const utf8 = [...name].map(c => c.charCodeAt(0));
    return [...leb(utf8.length), ...utf8, 0x00, ...leb(index)];
}

const legacyBody = [Op.Try, Type.Void, Op.CatchAll, Op.End, Op.End];
const modernBody = [Op.Block, Type.Void, Op.TryTable, Type.Void, 1, CatchKind.CatchAll, 0, Op.End, Op.End, Op.End];
const plainBody = [Op.I32Const, 7, Op.End];

const mixedBytes = new Uint8Array([
    0x00, 0x61, 0x73, 0x6d, 0x01, 0x00, 0x00, 0x00,
    ...section(Section.Type, [2, Type.Func, 0, 0, Type.Func, 0, 1, Type.I32]),
    ...section(Section.Function, [5, 0, 0, 0, 0, 1]),
    ...section(Section.Export, [
        5,
        ...exportEntry("legacy", 0),
        ...exportEntry("modern", 1),
        ...exportEntry("legacy2", 2),
        ...exportEntry("modern2", 3),
        ...exportEntry("plain", 4),
    ]),
    ...section(Section.Code, [
        5,
        ...functionBody(legacyBody),
        ...functionBody(modernBody),
        ...functionBody(legacyBody),
        ...functionBody(modernBody),
        ...functionBody(plainBody),
    ]),
]);

const rounds = 12;
const Slot = { Ready: 0, Go: 1, Finished: 2, LegacyOutcome: 3, ModernOutcome: 4, Count: 5 };
const Outcome = { Pending: 0, Succeeded: 1, ExpectedCompileError: 2, UnexpectedError: 3 };
const sab = new SharedArrayBuffer(Slot.Count * Int32Array.BYTES_PER_ELEMENT);
const control = new Int32Array(sab);

function makeWorkerScript(firstName, secondName, outcomeSlot) {
    return `
const Slot = ${JSON.stringify(Slot)};
const Outcome = ${JSON.stringify(Outcome)};
let control;
$262.agent.receiveBroadcast((value) => { control = new Int32Array(value); });

for (let round = 0; round < ${rounds}; ++round) {
    let mod;
    $262.agent.receiveBroadcast((value) => { mod = value; });
    const instance = new WebAssembly.Instance(mod);

    if (Atomics.add(control, Slot.Ready, 1) + 1 === 2)
        Atomics.notify(control, Slot.Ready, 1);

    while (Atomics.load(control, Slot.Go) <= round)
        Atomics.wait(control, Slot.Go, round, 10);

    let outcome = Outcome.UnexpectedError;
    try {
        instance.exports.${firstName}();
        instance.exports.${secondName}();
        if (instance.exports.plain() === 7)
            outcome = Outcome.Succeeded;
    } catch (e) {
        if (e instanceof WebAssembly.CompileError && e.message.includes(${JSON.stringify(mixedProposalMessage)})) {
            try {
                instance.exports.${firstName}();
            } catch (e2) {
                if (e2 instanceof WebAssembly.CompileError && e2.message === e.message && instance.exports.plain() === 7)
                    outcome = Outcome.ExpectedCompileError;
            }
        }
    }

    Atomics.store(control, ${outcomeSlot}, outcome);
    if (Atomics.add(control, Slot.Finished, 1) + 1 === 2)
        Atomics.notify(control, Slot.Finished, 1);
}
$262.agent.leaving();
`;
}

$262.agent.start(makeWorkerScript("legacy", "legacy2", Slot.LegacyOutcome));
$262.agent.start(makeWorkerScript("modern", "modern2", Slot.ModernOutcome));
$262.agent.broadcast(sab);

for (let round = 0; round < rounds; ++round) {
    const sharedModule = new WebAssembly.Module(mixedBytes);
    Atomics.store(control, Slot.Ready, 0);
    Atomics.store(control, Slot.Finished, 0);
    Atomics.store(control, Slot.LegacyOutcome, Outcome.Pending);
    Atomics.store(control, Slot.ModernOutcome, Outcome.Pending);

    $262.agent.broadcast(sharedModule);

    while (Atomics.load(control, Slot.Ready) < 2)
        Atomics.wait(control, Slot.Ready, Atomics.load(control, Slot.Ready), 10);

    Atomics.store(control, Slot.Go, round + 1);
    Atomics.notify(control, Slot.Go, 2);

    while (Atomics.load(control, Slot.Finished) < 2)
        Atomics.wait(control, Slot.Finished, Atomics.load(control, Slot.Finished), 10);

    const legacyOutcome = Atomics.load(control, Slot.LegacyOutcome);
    const modernOutcome = Atomics.load(control, Slot.ModernOutcome);
    assert.truthy(
        (legacyOutcome === Outcome.Succeeded && modernOutcome === Outcome.ExpectedCompileError)
        || (legacyOutcome === Outcome.ExpectedCompileError && modernOutcome === Outcome.Succeeded),
        `round ${round}: expected exactly one winner and one loser, got legacy=${legacyOutcome}, modern=${modernOutcome}`
    );

    const mainExports = new WebAssembly.Instance(sharedModule).exports;
    const winner = legacyOutcome === Outcome.Succeeded ? "legacy" : "modern";
    const loser = legacyOutcome === Outcome.Succeeded ? "modern" : "legacy";
    mainExports[winner]();
    mainExports[winner + "2"]();
    assert.throws(() => mainExports[loser](), WebAssembly.CompileError, mixedProposalMessage);
    assert.throws(() => mainExports[loser + "2"](), WebAssembly.CompileError, mixedProposalMessage);
    assert.eq(mainExports.plain(), 7);
}
