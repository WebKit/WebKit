//@ skip if $secAccel4Removed
//@ runDefaultWasm("--useConcurrentJIT=0", "--jitPolicyScale=0", "--reservedZoneSize=16384", "--softReservedZoneSize=32768")
// Calling the OMG-compiled F() near an agent thread's stack limit must throw a RangeError without
// writing anything into F's frame first, even where that frame reaches past the end of the stack.

const ROUNDS = 48; // ROUNDS * NG simultaneously live i64 values, i.e. ~48KB of OMG spill slots, past the 32KB soft reserved zone.
const NG = 125;    // Mutable i64 globals. Indices < 128 keep global.get at two bytes.
const NH = 1000;   // Parameters of the sink H, so that the live values are consumed by few calls.
const NR = 128;    // Parameters of R. Most are passed on the stack, so each R frame is ~1KB and the walk below is short.
const H0_IDX = 0, H_IDX = 1, F_IDX = 2, R_IDX = 3;
const G_COND = NG, G_REF = NG + 1;
const I32 = 0x7f, I64 = 0x7e, EXTERNREF = 0x6f;

function uleb(n) {
    const out = [];
    do {
        const b = n & 0x7f;
        n >>>= 7;
        out.push(n ? (b | 0x80) : b);
    } while (n);
    return out;
}

function vec(items) {
    const out = uleb(items.length);
    for (const item of items) {
        for (const byte of item)
            out.push(byte);
    }
    return out;
}

function section(id, payload) { return [id, ...uleb(payload.length), ...payload]; }
function functype(params, results) { return [0x60, ...vec(params.map(p => [p])), ...vec(results.map(r => [r]))]; }
function body(code) { const b = [...vec([]), ...code, 0x0b]; return [...uleb(b.length), ...b]; }

function buildModule() {
    const types = [functype([], []), functype(new Array(NH).fill(I64), []), functype(new Array(NR).fill(I32), [])];
    const funcs = [0, 1, 0, 2];

    const globals = [];
    for (let i = 0; i < NG; ++i)
        globals.push([I64, 1, 0x42, i & 0x3f, 0x0b]);
    globals.push([I64, 1, 0x42, 0x00, 0x0b]);       // Branch condition.
    globals.push([EXTERNREF, 1, 0xd0, 0x6f, 0x0b]); // Reference global, so that global.set emits a write barrier.

    // Call sinks, too big to inline.
    const sink = body(new Array(520).fill(0x01));

    // Each round reloads every global and then clobbers memory with a call, so the loads cannot be
    // merged; the calls to H consume them, keeping all of them live at once. The trailing
    // global.set of a reference emits the write barrier that reads instance->m_vm.
    const f = [];
    for (let round = 0; round < ROUNDS; ++round) {
        for (let g = 0; g < NG; ++g)
            f.push(0x23, ...uleb(g));
        f.push(0x10, ...uleb(H0_IDX));
    }
    for (let call = 0; call < (ROUNDS * NG) / NH; ++call)
        f.push(0x10, ...uleb(H_IDX));
    f.push(0x23, ...uleb(G_COND), 0x50, 0x04, 0x40, 0x42, 0x07, 0x24, ...uleb(G_COND), 0x0b);
    f.push(0xd0, 0x6f, 0x24, ...uleb(G_REF));

    // R(depth, callF, ...pad): depth ? R(depth - 1, callF, ...pad) : (callF ? F() : nop)
    const pad = [];
    for (let i = 2; i < NR; ++i)
        pad.push(0x20, ...uleb(i));
    const r = [0x20, 0x00, 0x45, 0x04, 0x40, 0x20, 0x01, 0x04, 0x40, 0x10, ...uleb(F_IDX), 0x0b,
        0x05, 0x20, 0x00, 0x41, 0x01, 0x6b, 0x20, 0x01, ...pad, 0x10, ...uleb(R_IDX), 0x0b];

    const exports = [[1, 0x46, 0x00, F_IDX], [1, 0x52, 0x00, R_IDX]]; // "F", "R"

    return new Uint8Array([
        0x00, 0x61, 0x73, 0x6d, 0x01, 0x00, 0x00, 0x00,
        ...section(1, vec(types)),
        ...section(3, vec(funcs.map(uleb))),
        ...section(6, vec(globals)),
        ...section(7, vec(exports)),
        ...section(10, vec([sink, sink, body(f), body(r)])),
    ]);
}

const agentSrc = `
  $.agent.receiveBroadcast((mod) => {
      const { F, R } = new WebAssembly.Instance(mod, {}).exports;
      // Deepest recursion of R whose own stack check still passes.
      let lo = 0, hi = 1;
      for (; hi < (1 << 20); hi *= 2) {
          try { R(hi, 0); lo = hi; } catch (e) { break; }
      }
      while (hi - lo > 1) {
          const mid = (lo + hi) >> 1;
          try { R(mid, 0); lo = mid; } catch (e) { hi = mid; }
      }
      // Walk back up the stack one R frame at a time, calling F from each, until F's frame fits. On the
      // way, the bottom of F's frame passes the end of this thread's stack, so F's check has to reject
      // each call before anything is stored into that frame.
      let overflows = 0;
      for (let depth = lo; depth >= 0; --depth) {
          try {
              R(depth, 1);
              $.agent.report(overflows);
              return;
          } catch (e) {
              if (!(e instanceof RangeError)) {
                  $.agent.report(String(e));
                  return;
              }
              ++overflows;
          }
      }
      $.agent.report("F's frame never fit");
  });
`;

// F tiers up here, on the main thread's big stack, rather than deep in the agent's walk. The OMG code
// lives in the shared Wasm::Module.
const mod = new WebAssembly.Module(buildModule());
const { F } = new WebAssembly.Instance(mod, {}).exports;
for (let i = 0; i < wasmTestLoopCount; ++i)
    F();

$.agent.start(agentSrc);
$.agent.broadcast(mod, 0);
let report;
while ((report = $.agent.getReport()) === null) { }
if (!(+report > 0))
    throw new Error(`F's stack check never threw: ${report}`);
