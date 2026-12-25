const rab = new ArrayBuffer(16, {maxByteLength: 32});
const dv = new DataView(rab, 8, 8);

function byteLength() {
    dv.byteLength;
}
noInline(byteLength);

for (let i = 0; i < testLoopCount; i++)
    byteLength();

rab.resize(4);
byteLength(); // Must not throw.
