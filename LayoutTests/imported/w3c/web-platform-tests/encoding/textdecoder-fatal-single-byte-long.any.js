// META: global=window,worker
// META: script=resources/encodings.js
// META: script=resources/single-byte-decoder.js

// Inputs long enough that a decoder that handles many bytes at a time sees errors anywhere in a block.

for (const encoding of singleByteEncodings) {
  const index = singleByteIndexes[encoding.name == "ISO-8859-8-I" ? "ISO-8859-8" : encoding.name];
  const validBytes = [];
  for (let byte = 0; byte < 0x80; ++byte)
    validBytes.push(byte);
  const invalidBytes = [];
  index.forEach((codePoint, pointer) => (codePoint == null ? invalidBytes : validBytes).push(pointer + 0x80));

  test(() => {
    const input = new Uint8Array(3 * validBytes.length + 5);
    for (let i = 0; i < input.length; ++i)
      input[i] = validBytes[(i * 7) % validBytes.length];
    const decoded = new TextDecoder(encoding.name, { fatal: true }).decode(input);
    assert_equals(decoded, new TextDecoder(encoding.name).decode(input));
    assert_false(decoded.includes("�"));
  }, `${encoding.name}: long input without errors`);

  for (const byte of invalidBytes) {
    test(() => {
      for (const position of [0, 15, 16, 17, 31, 63, 99]) {
        const input = new Uint8Array(100).fill(0x61);
        input[position] = byte;
        assert_throws_js(TypeError, () => new TextDecoder(encoding.name, { fatal: true }).decode(input), `at ${position}`);
      }
    }, `${encoding.name}: long input with byte 0x${byte.toString(16).toUpperCase()}`);
  }
}
