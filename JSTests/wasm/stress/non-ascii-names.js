import * as assert from '../assert.js';

function uleb128(value) {
    const bytes = [];
    do {
        let byte = value & 0x7f;
        value >>>= 7;
        if (value !== 0)
            byte |= 0x80;
        bytes.push(byte);
    } while (value !== 0);
    return bytes;
}

function encodeUTF8(str) {
    const bytes = [];
    for (let i = 0; i < str.length; ++i) {
        let cp = str.codePointAt(i);
        if (cp > 0xffff)
            ++i;
        if (cp <= 0x7f) {
            bytes.push(cp);
        } else if (cp <= 0x7ff) {
            bytes.push(0xc0 | (cp >> 6), 0x80 | (cp & 0x3f));
        } else if (cp <= 0xffff) {
            bytes.push(0xe0 | (cp >> 12), 0x80 | ((cp >> 6) & 0x3f), 0x80 | (cp & 0x3f));
        } else {
            bytes.push(
                0xf0 | (cp >> 18),
                0x80 | ((cp >> 12) & 0x3f),
                0x80 | ((cp >> 6) & 0x3f),
                0x80 | (cp & 0x3f)
            );
        }
    }
    return bytes;
}

function encodeName(str) {
    const utf8 = encodeUTF8(str);
    return [...uleb128(utf8.length), ...utf8];
}

function encodeSection(id, payload) {
    return [id, ...uleb128(payload.length), ...payload];
}

function encodeCustomSection(name, payload) {
    return encodeSection(0, [...encodeName(name), ...payload]);
}

function encodeNameSubsection(id, payload) {
    return [id, ...uleb128(payload.length), ...payload];
}

const importModule = "mod_caf\u00e9";
const importField = "imp_\u65e5\u672c\u8a9e_\ud83d\ude80";
const exportEntry = "exp_entry_\u00fc\u03b1\u3042";
const exportHelper = "exp_helper_\ud83d\ude80";
const customLatin1 = "sec_caf\u00e9";
const customBMP = "sec_\u65e5\u672c\u8a9e";
const customAstral = "sec_\ud83d\ude80";
const moduleDebugName = "wasm_mod_\u30c6\u30b9\u30c8";
const helperDebugName = "fn_helper_caf\u00e9_\u3042";
const entryDebugName = "fn_entry_\u65e5\u672c\u8a9e_\ud83d\ude80";

const wasmMagic = [0x00, 0x61, 0x73, 0x6d, 0x01, 0x00, 0x00, 0x00];

// Type 0: () -> i32
const typeSection = encodeSection(1, [1, 0x60, 0x00, 0x01, 0x7f]);
// Import 0: func of type 0
const importSection = encodeSection(2, [1, ...encodeName(importModule), ...encodeName(importField), 0x00, 0]);
// Two defined functions (indices 1 and 2) of type 0
const functionSection = encodeSection(3, [2, 0, 0]);
// Exports
const exportSection = encodeSection(7, [
    2,
    ...encodeName(exportEntry), 0x00, 2,
    ...encodeName(exportHelper), 0x00, 1,
]);
// Code bodies: func 1 calls func 0; func 2 calls func 1
const body1 = [0x00, 0x10, 0x00, 0x0b];
const body2 = [0x00, 0x10, 0x01, 0x0b];
const codeSection = encodeSection(10, [
    2,
    ...uleb128(body1.length), ...body1,
    ...uleb128(body2.length), ...body2,
]);

const customPayload1 = [1, 2, 3];
const customPayload2 = [4, 5, 6, 7];
const customPayload3 = [8, 9];

const nameSectionPayload = [
    ...encodeNameSubsection(0, encodeName(moduleDebugName)),
    ...encodeNameSubsection(1, [
        2,
        1, ...encodeName(helperDebugName),
        2, ...encodeName(entryDebugName),
    ]),
];

const binary = new Uint8Array([
    ...wasmMagic,
    ...typeSection,
    ...importSection,
    ...functionSection,
    ...exportSection,
    ...codeSection,
    ...encodeCustomSection(customLatin1, customPayload1),
    ...encodeCustomSection(customBMP, customPayload2),
    ...encodeCustomSection(customAstral, customPayload3),
    ...encodeCustomSection("name", nameSectionPayload),
]);

const module = new WebAssembly.Module(binary);

const imports = WebAssembly.Module.imports(module);
assert.eq(imports.length, 1);
assert.eq(imports[0].module, importModule);
assert.eq(imports[0].name, importField);
assert.eq(imports[0].kind, "function");

const exportsList = WebAssembly.Module.exports(module);
assert.eq(exportsList.length, 2);
assert.eq(exportsList[0].name, exportEntry);
assert.eq(exportsList[0].kind, "function");
assert.eq(exportsList[1].name, exportHelper);
assert.eq(exportsList[1].kind, "function");

function assertBytesEqual(actualBuffer, expectedBytes) {
    const view = new Uint8Array(actualBuffer);
    assert.eq(view.length, expectedBytes.length);
    for (let i = 0; i < expectedBytes.length; ++i)
        assert.eq(view[i], expectedBytes[i]);
}

const sec1 = WebAssembly.Module.customSections(module, customLatin1);
assert.eq(sec1.length, 1);
assertBytesEqual(sec1[0], customPayload1);

const sec2 = WebAssembly.Module.customSections(module, customBMP);
assert.eq(sec2.length, 1);
assertBytesEqual(sec2[0], customPayload2);

const sec3 = WebAssembly.Module.customSections(module, customAstral);
assert.eq(sec3.length, 1);
assertBytesEqual(sec3[0], customPayload3);

assert.eq(WebAssembly.Module.customSections(module, "missing_\u3042").length, 0);
assert.eq(WebAssembly.Module.customSections(module, "\ud800").length, 0);
assert.eq(WebAssembly.Module.customSections(module, "sec_\ud83d").length, 0);

let capturedStack = null;
const importObject = {
    [importModule]: {
        [importField]() {
            capturedStack = (new Error()).stack;
            return 77;
        }
    }
};

const instance = new WebAssembly.Instance(module, importObject);
assert.eq(instance.exports[exportEntry](), 77);
assert.isString(capturedStack);
assert.truthy(capturedStack.includes(helperDebugName));
assert.truthy(capturedStack.includes(entryDebugName));

const lines = capturedStack.split("\n");
assert.truthy(lines.some(line => line.includes(helperDebugName) && line.includes("wasm-function[1]")));
assert.truthy(lines.some(line => line.includes(entryDebugName) && line.includes("wasm-function[2]")));

// Invalid UTF-8 in import, export, and custom section names must fail validation.
const badUTF8Import = new Uint8Array([
    ...wasmMagic,
    ...typeSection,
    ...encodeSection(2, [1, 2, 0xff, 0xfe, ...encodeName("ok"), 0x00, 0]),
]);
assert.throws(() => new WebAssembly.Module(badUTF8Import), WebAssembly.CompileError, "WebAssembly.Module doesn't parse");

const badUTF8Export = new Uint8Array([
    ...wasmMagic,
    ...typeSection,
    ...encodeSection(3, [1, 0]),
    ...encodeSection(7, [1, 2, 0xc0, 0xaf, 0x00, 0]),
    ...encodeSection(10, [1, 4, 0x00, 0x41, 0x01, 0x0b]),
]);
assert.throws(() => new WebAssembly.Module(badUTF8Export), WebAssembly.CompileError, "WebAssembly.Module doesn't parse");

const badUTF8Custom = new Uint8Array([
    ...wasmMagic,
    ...encodeSection(0, [2, 0xed, 0xa0, 0x80]),
]);
assert.throws(() => new WebAssembly.Module(badUTF8Custom), WebAssembly.CompileError, "WebAssembly.Module doesn't parse");
