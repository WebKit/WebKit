// META: timeout=long
// META: global=window,dedicatedworker
// META: variant=?h265_hevc
// META: variant=?h265_annexb
// META: variant=?h265_main10_hevc
// META: variant=?h265_main10_annexb
// META: variant=?h265_main42210_hevc
// META: variant=?h265_main42210_annexb
// META: variant=?vp8
// META: variant=?vp9_p0
// META: variant=?vp9_p2
// META: variant=?av1

const CONFIGS = {
  '?h265_hevc': {codec: 'hvc1.1.6.L93.B0', hevc: true},
  '?h265_annexb': {codec: 'hvc1.1.6.L93.B0', hevc: true, annexB: true},
  '?h265_main10_hevc': {codec: 'hvc1.2.4.L93.B0', hevc: true},
  '?h265_main10_annexb': {codec: 'hvc1.2.4.L93.B0', hevc: true, annexB: true},
  '?h265_main42210_hevc': {codec: 'hvc1.4.10.L93.9D.08', hevc: true},
  '?h265_main42210_annexb': {codec: 'hvc1.4.10.L93.9D.08', hevc: true, annexB: true},
  '?vp8': {codec: 'vp8', alphaSideData: true},
  '?vp9_p0': {codec: 'vp09.00.10.08', alphaSideData: true},
  '?vp9_p2': {codec: 'vp09.02.10.10', alphaSideData: true},
  '?av1': {codec: 'av01.0.04M.08'},
};
const CONFIG = CONFIGS[location.search];

// Flat BT.709 video-range frames (Y'CbCr 403/507/516 on the 10-bit scale, RGB 100/99/96), transparent on
// the left half and opaque on the right half.
const width = 128;
const height = 96;
const eightBitSamples = [101, 127, 129];
const tenBitSamples = [403, 507, 516];
const rgb = [100, 99, 96];
const transparentPoint = [16, 48];
const opaquePoint = [112, 48];

const inputFormats = ['I420A', 'I420AP10', 'I422AP10', 'I444AP10', 'RGBA', 'I420'];

const bitDepth = format => format.includes('P10') ? 10 : 8;
const hasAlpha = format => format === 'RGBA' || format.includes('A');

function chromaSize(format) {
  if (format.startsWith('I420') || format === 'NV12')
    return [width / 2, height / 2];
  if (format.startsWith('I422'))
    return [width / 2, height];
  return [width, height];
}

function createFrame(format, timestamp = 0) {
  if (format === 'RGBA') {
    const data = new Uint8Array(width * height * 4);
    for (let y = 0; y < height; ++y) {
      for (let x = 0; x < width; ++x)
        data.set([...rgb, x < width / 2 ? 0 : 255], (y * width + x) * 4);
    }
    return new VideoFrame(data, {format, codedWidth: width, codedHeight: height, timestamp});
  }

  const tenBit = bitDepth(format) === 10;
  const samples = tenBit ? tenBitSamples : eightBitSamples;
  const [chromaWidth, chromaHeight] = chromaSize(format);
  const chromaPlaneSize = chromaWidth * chromaHeight;
  const planeSizes = [width * height, chromaPlaneSize, chromaPlaneSize];
  if (hasAlpha(format))
    planeSizes.push(width * height);
  const data = new (tenBit ? Uint16Array : Uint8Array)(planeSizes.reduce((total, size) => total + size));
  let offset = 0;
  for (let plane = 0; plane < 3; ++plane) {
    data.fill(samples[plane], offset, offset + planeSizes[plane]);
    offset += planeSizes[plane];
  }
  if (hasAlpha(format)) {
    const opaque = tenBit ? 1023 : 255;
    for (let y = 0; y < height; ++y)
      data.fill(opaque, offset + y * width + width / 2, offset + (y + 1) * width);
  }
  return new VideoFrame(data, {
    format,
    codedWidth: width,
    codedHeight: height,
    timestamp,
    colorSpace: {primaries: 'bt709', transfer: 'bt709', matrix: 'bt709', fullRange: false},
  });
}

async function encode(t, frames) {
  const config = {codec: CONFIG.codec, width, height, bitrate: 2000000, framerate: 30, alpha: 'keep'};
  if (CONFIG.annexB)
    config.hevc = {format: 'annexb'};
  const support = await VideoEncoder.isConfigSupported(config);
  assert_true(support.supported, `${CONFIG.codec} encoding with alpha is supported`);
  assert_equals(support.config.alpha, 'keep', 'supported config alpha');

  const outputs = [];
  const encoder = new VideoEncoder({
    output: (chunk, metadata) => outputs.push({chunk, metadata}),
    error: t.unreached_func('encoder error'),
  });
  encoder.configure(config);
  frames.forEach((frame, index) => encoder.encode(frame, {keyFrame: !index}));
  await encoder.flush();
  encoder.close();
  assert_equals(outputs.length, frames.length, 'chunk count');
  assert_not_equals(outputs[0].metadata?.decoderConfig, undefined, 'decoderConfig');
  return outputs;
}

async function decode(t, outputs) {
  const frames = [];
  t.add_cleanup(() => frames.forEach(frame => frame.close()));
  const decoder = new VideoDecoder({output: frame => frames.push(frame), error: t.unreached_func('decoder error')});
  for (const {chunk, metadata} of outputs) {
    if (metadata?.decoderConfig) {
      assert_equals(chunk.type, 'key', 'type of a chunk with a new decoderConfig');
      if (decoder.state === 'configured')
        await decoder.flush();
      decoder.configure(metadata.decoderConfig);
    }
    decoder.decode(chunk);
  }
  await decoder.flush();
  decoder.close();
  assert_equals(frames.length, outputs.length, 'decoded frame count');
  return frames;
}

const SPS = 33;
const PPS = 34;

function nalUnitHeader(bytes, offset) {
  return {type: (bytes[offset] >> 1) & 0x3f, layerId: ((bytes[offset] & 1) << 5) | (bytes[offset + 1] >> 3)};
}

function hvcCNalUnitHeaders(description) {
  const hvcC = ArrayBuffer.isView(description)
      ? new Uint8Array(description.buffer, description.byteOffset, description.byteLength)
      : new Uint8Array(description);
  const headers = [];
  let offset = 23;
  for (let array = 0; array < hvcC[22]; ++array) {
    const count = (hvcC[offset + 1] << 8) | hvcC[offset + 2];
    offset += 3;
    for (let i = 0; i < count; ++i) {
      const length = (hvcC[offset] << 8) | hvcC[offset + 1];
      headers.push(nalUnitHeader(hvcC, offset + 2));
      offset += 2 + length;
    }
  }
  return headers;
}

function annexBNalUnitHeaders(chunk) {
  const data = new Uint8Array(chunk.byteLength);
  chunk.copyTo(data);
  const headers = [];
  for (let i = 0; i + 4 < data.length; ++i) {
    if (!data[i] && !data[i + 1] && data[i + 2] === 1) {
      headers.push(nalUnitHeader(data, i + 3));
      i += 3;
    }
  }
  return headers;
}

// https://github.com/w3c/webcodecs/issues/1003
function checkAlphaLayerParameterSets(headers) {
  assert_true(headers.some(({type, layerId}) => (type === SPS || type === PPS) && layerId === 1),
      'parameter set with nuh_layer_id 1');
}

async function checkSamples(frame, inputFormat) {
  const decodedBitDepth = bitDepth(frame.format);
  const [chromaWidth, chromaHeight] = chromaSize(frame.format);
  const buffer = new Uint8Array(frame.allocationSize());
  const layout = await frame.copyTo(buffer);
  const view = new DataView(buffer.buffer);
  const sample = (plane, [x, y]) => {
    const {offset, stride} = layout[plane];
    return decodedBitDepth === 10 ? view.getUint16(offset + y * stride + x * 2, true) : view.getUint8(offset + y * stride + x);
  };
  const chroma = ([x, y]) => [Math.floor(x * chromaWidth / width), Math.floor(y * chromaHeight / height)];
  const chromaSample = (component, point) => {
    const [x, y] = chroma(point);
    return frame.format === 'NV12' ? sample(1, [2 * x + component, y]) : sample(1 + component, [x, y]);
  };
  const toEightBitScale = value => value / (1 << (decodedBitDepth - 8));

  if (inputFormat !== 'RGBA') {
    const expected = bitDepth(inputFormat) === 10 ? tenBitSamples.map(value => value / 4) : eightBitSamples;
    assert_approx_equals(toEightBitScale(sample(0, opaquePoint)), expected[0], 1, 'Y');
    assert_approx_equals(toEightBitScale(chromaSample(0, opaquePoint)), expected[1], 1, 'U');
    assert_approx_equals(toEightBitScale(chromaSample(1, opaquePoint)), expected[2], 1, 'V');
  }

  if (!hasAlpha(frame.format))
    return;

  assert_greater_than_equal(toEightBitScale(sample(3, opaquePoint)), 253, 'opaque alpha');
  assert_approx_equals(toEightBitScale(sample(3, transparentPoint)), 0, 2, 'transparent alpha');
}

async function checkRGBA(frame) {
  const buffer = new Uint8Array(frame.allocationSize({format: 'RGBA'}));
  const [layout] = await frame.copyTo(buffer, {format: 'RGBA'});
  const pixel = ([x, y]) => buffer.subarray(layout.offset + y * layout.stride + x * 4, layout.offset + y * layout.stride + x * 4 + 4);
  const opaque = pixel(opaquePoint);
  assert_approx_equals(opaque[0], rgb[0], 3, 'RGBA R');
  assert_approx_equals(opaque[1], rgb[1], 3, 'RGBA G');
  assert_approx_equals(opaque[2], rgb[2], 3, 'RGBA B');
  assert_greater_than_equal(opaque[3], 253, 'RGBA opaque alpha');
  if (hasAlpha(frame.format))
    assert_equals(pixel(transparentPoint)[3], 0, 'RGBA transparent alpha');
}

function checkEncodedAlpha(outputs, inputFormats) {
  let decoderConfig;
  let keyChunk;
  outputs.forEach(({chunk, metadata}, index) => {
    decoderConfig = metadata?.decoderConfig ?? decoderConfig;
    if (chunk.type === 'key')
      keyChunk = chunk;
    const label = `chunk ${index}`;
    if (!hasAlpha(inputFormats[index])) {
      assert_equals(metadata?.alphaSideData, undefined, `${label} alphaSideData`);
      return;
    }
    if (CONFIG.hevc)
      checkAlphaLayerParameterSets(CONFIG.annexB ? annexBNalUnitHeaders(keyChunk) : hvcCNalUnitHeaders(decoderConfig.description));
    if (CONFIG.alphaSideData) {
      assert_not_equals(metadata?.alphaSideData, undefined, `${label} alphaSideData`);
      assert_greater_than(metadata.alphaSideData.byteLength, 0, `${label} alphaSideData size`);
    }
  });
}

// https://github.com/w3c/webcodecs/issues/1002
function checkDecodedFormat(frame, inputFormat, label) {
  const expectsAlpha = hasAlpha(inputFormat) && !CONFIG.alphaSideData;
  assert_equals(hasAlpha(frame.format), expectsAlpha, `${label} ${frame.format} has an alpha channel`);
}

for (const inputFormat of inputFormats) {
  promise_test(async t => {
    const frame = createFrame(inputFormat);
    t.add_cleanup(() => frame.close());
    const outputs = await encode(t, [frame]);
    checkEncodedAlpha(outputs, [inputFormat]);

    const [decoded] = await decode(t, outputs);
    checkDecodedFormat(decoded, inputFormat, 'decoded format');
    await checkSamples(decoded, inputFormat);
    if (inputFormat === 'RGBA')
      await checkRGBA(decoded);
  }, hasAlpha(inputFormat) ? `${inputFormat} frame keeps its alpha` : `${inputFormat} frame is encoded without an alpha channel`);
}

promise_test(async t => {
  const sequence = ['I420', 'I420A', 'I420'];
  const frames = sequence.map((format, index) => createFrame(format, index * 33333));
  t.add_cleanup(() => frames.forEach(frame => frame.close()));
  const outputs = await encode(t, frames);
  checkEncodedAlpha(outputs, sequence);

  const decoded = await decode(t, outputs);
  for (let index = 0; index < sequence.length; ++index) {
    checkDecodedFormat(decoded[index], sequence[index], `frame ${index} decoded format`);
    await checkSamples(decoded[index], sequence[index]);
  }
}, 'I420, I420A then I420 frames are encoded without, with, then without an alpha channel');
