//@ requireOptions("--useWasmIPIntLazyParsing=true")
import * as assert from '../assert.js';

const Section = { Custom: 0, Type: 1, Function: 3, Memory: 5, Global: 6, Export: 7, Code: 10, Data: 11 };
const Type = { Func: 0x60, I32: 0x7f };
const Op = { End: 0x0b, I32Load: 0x28, I32Const: 0x41, I32Add: 0x6a };

const bytes = new Uint8Array([
    0x00, 0x61, 0x73, 0x6d, 0x01, 0x00, 0x00, 0x00,
    Section.Type, 5, 1, Type.Func, 0, 1, Type.I32,
    Section.Function, 2, 1, 0,
    Section.Memory, 3, 1, 0x00, 1,
    Section.Global, 9, 1, Type.I32, 0x00, Op.I32Const, 1, Op.I32Const, 2, Op.I32Add, Op.End,
    Section.Export, 21, 3,
        6, 0x6d, 0x65, 0x6d, 0x6f, 0x72, 0x79, 0x02, 0,
        1, 0x67, 0x03, 0,
        4, 0x6c, 0x6f, 0x61, 0x64, 0x00, 0,
    Section.Code, 9, 1, 7, 0, Op.I32Const, 0, Op.I32Load, 0x02, 0, Op.End,
    Section.Data, 10, 1, 0, Op.I32Const, 0, Op.End, 4, 0xde, 0xad, 0xbe, 0xef,
    Section.Custom, 8, 4, 0x6d, 0x65, 0x74, 0x61, 0x01, 0x02, 0x03,
]);

function checkModuleDataAndCustomSection(module) {
    const instance = new WebAssembly.Instance(module);
    assert.eq(instance.exports.load(), 0xefbeadde | 0);
    assert.eq(instance.exports.g.value, 3);

    const sections = WebAssembly.Module.customSections(module, "meta");
    assert.eq(sections.length, 1);
    assert.eq(Array.from(new Uint8Array(sections[0])).join(","), "1,2,3");
}

function testShortTrailingCustomSectionReassembledFromRemaining() {
    const trailing = new Uint8Array([
        0x00, 0x61, 0x73, 0x6d, 0x01, 0x00, 0x00, 0x00,
        Section.Type, 4, 1, Type.Func, 0, 0,
        Section.Custom, 3, 1, 0x78, 0xaa,
    ]);
    const module = new WebAssembly.Module(trailing);
    const sections = WebAssembly.Module.customSections(module, "x");
    assert.eq(sections.length, 1);
    assert.eq(new Uint8Array(sections[0])[0], 0xaa);
}

async function testStreamedOneByteAtATime() {
    const module = await $vm.createWasmStreamingCompilerForCompile(function (compiler) {
        for (const byte of bytes)
            compiler.addBytes(new Uint8Array([byte]));
    });
    checkModuleDataAndCustomSection(module);
}

checkModuleDataAndCustomSection(new WebAssembly.Module(bytes));
testShortTrailingCustomSectionReassembledFromRemaining();
await assert.asyncTest(testStreamedOneByteAtATime());
