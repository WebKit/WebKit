import { table, callIt, f1, f2 } from "./entry.wasm";

globalThis.__getUnsealedWasmExports = () => ({ table, callIt, f1, f2 });

export function noop() { }
