import * as assert from '../assert.js';
import Builder from '../Builder.js';

const Section = { Type: 1, Import: 2, Function: 3, Start: 8, Element: 9, Code: 10, Data: 11 };
const Type = { Func: 0x60, FuncRef: 0x70 };
const Op = { End: 0x0b, I32Const: 0x41 };

function testLazyBodyFailureCachedAndSiblingUnaffected() {
    const bytes = new Builder()
        .setChecked(false)
        .Type().End()
        .Function().End()
        .Export()
            .Function("bad")
            .Function("good")
        .End()
        .Code()
            .Function("bad", { params: [], ret: "i32" })
            .End()
            .Function("good", { params: [], ret: "i32" })
                .I32Const(42)
            .End()
        .End()
        .WebAssembly().get();

    assert.falsy(WebAssembly.validate(bytes));

    const instance = new WebAssembly.Instance(new WebAssembly.Module(bytes));
    assert.eq(instance.exports.good(), 42);

    let firstMessage;
    for (let i = 0; i < 10; ++i) {
        const caught = assert.throws(() => instance.exports.bad(), WebAssembly.CompileError, "block with type");
        assert.truthy(caught.message.includes("in function at index 0"),
            `expected failing function index, got: ${caught.message}`);
        if (firstMessage === undefined)
            firstMessage = caught.message;
        else
            assert.eq(caught.message, firstMessage);
    }

    const eagerError = assert.compileError(bytes, "block with type");
    assert.truthy(eagerError.message.includes("in function at index 0"));
}

function testZeroLengthFunctionBodyRejectedAtCompileTime() {
    const emptyBody = new Uint8Array([
        0x00, 0x61, 0x73, 0x6d, 0x01, 0x00, 0x00, 0x00,
        Section.Type, 4, 1, Type.Func, 0, 0,
        Section.Function, 2, 1, 0,
        Section.Code, 2, 1, 0,
    ]);
    assert.falsy(WebAssembly.validate(emptyBody));
    assert.throws(() => new WebAssembly.Module(emptyBody), WebAssembly.CompileError, "");
}

function testInvalidHelperReportsHelperIndex() {
    const bytes = new Builder()
        .setChecked(false)
        .Type().End()
        .Function().End()
        .Export().Function("caller").End()
        .Code()
            .Function("caller", { params: [], ret: "i32" })
                .Call(1)
            .End()
            .Function("helper", { params: [], ret: "i32" })
            .End()
        .End()
        .WebAssembly().get();

    const instance = new WebAssembly.Instance(new WebAssembly.Module(bytes));
    assert.throws(() => instance.exports.caller(), WebAssembly.CompileError, "in function at index 1");
}

async function testInvalidStartFunctionRejectedBeforeMutatingImports() {
    function makeStartModule(startBody) {
        return new Uint8Array([
            0x00, 0x61, 0x73, 0x6d, 0x01, 0x00, 0x00, 0x00,
            Section.Type, 4, 1, Type.Func, 0, 0,
            Section.Import, 24, 2,
                3, 0x65, 0x6e, 0x76, 3, 0x6d, 0x65, 0x6d, 0x02, 0x00, 1,
                3, 0x65, 0x6e, 0x76, 3, 0x74, 0x62, 0x6c, 0x01, Type.FuncRef, 0x00, 1,
            Section.Function, 3, 2, 0, 0,
            Section.Start, 1, 1,
            Section.Element, 7, 1, 0, Op.I32Const, 0, Op.End, 1, 0,
            Section.Code, 5 + startBody.length, 2,
                2, 0, Op.End,
                startBody.length, ...startBody,
            Section.Data, 7, 1, 0, Op.I32Const, 0, Op.End, 1, 0xbb,
        ]);
    }

    assert.truthy(WebAssembly.validate(makeStartModule([0, Op.End])));

    const invalidStartBytes = makeStartModule([0, Op.I32Const, 0, Op.End]);
    assert.falsy(WebAssembly.validate(invalidStartBytes));

    const mem = new WebAssembly.Memory({ initial: 1 });
    const view = new Uint8Array(mem.buffer);
    view[0] = 0xaa;
    const tbl = new WebAssembly.Table({ initial: 1, element: "anyfunc" });

    assert.throws(() => new WebAssembly.Module(invalidStartBytes), WebAssembly.CompileError, "in function at index 1");

    let caught;
    try {
        await WebAssembly.instantiate(invalidStartBytes, { env: { mem, tbl } });
    } catch (e) {
        caught = e;
    }
    assert.instanceof(caught, WebAssembly.CompileError);
    assert.truthy(caught.message.includes("in function at index 1"),
        `expected failing start function index 1, got: ${caught.message}`);
    assert.eq(view[0], 0xaa);
    assert.eq(tbl.get(0), null);
}

testLazyBodyFailureCachedAndSiblingUnaffected();
testZeroLengthFunctionBodyRejectedAtCompileTime();
testInvalidHelperReportsHelperIndex();
await assert.asyncTest(testInvalidStartFunctionRejectedBeforeMutatingImports());
