// Copyright (c) 2026- David Lucius Severus
// Distributed under the Boost Software License, Version 1.0.
import {createMicron, createMicronFromVariants, bytes} from '../../src/bits/wasm/host.mjs';

const encode = new TextEncoder();
const section = (id, payload) => {
  const n = payload.length;
  return [id, ...(n < 128 ? [n] : [(n & 127) | 128, n >> 7]), ...payload];
};
const name = text => [text.length, ...encode.encode(text)];
const moduleWithVersion = version => new Uint8Array([
  0, 97, 115, 109, 1, 0, 0, 0,
  ...section(1, [1, 0x60, 0, 1, 0x7f]),
  ...section(3, [1, 0]),
  ...section(7, [1, ...name('__micron_wasm_abi_version'), 0, 0]),
  ...section(10, [1, 4, 0, 0x41, version, 0x0b])
]);
// NOTE: main calls the application import with an integer result
const startup = ['__micron_wasm_abi_version', '__micron_wasm_prepare', '__micron_wasm_initialize',
                 '__micron_wasm_shutdown', '__micron_wasm_run_main'];
const application = new Uint8Array([
  0, 97, 115, 109, 1, 0, 0, 0,
  ...section(1, [1, 0x60, 0, 1, 0x7f]),
  ...section(2, [1, ...name('app'), ...name('value'), 0, 0]),
  ...section(3, [3, 0, 0, 0]),
  ...section(6, [1, 0x7f, 1, 0x41, 0, 0x0b]),
  ...section(7, [6, ...name('__stack_pointer'), 3, 0, ...startup.flatMap((key, i) => [...name(key), 0, [1, 2, 2, 2, 3][i]])]),
  ...section(10, [3, 4, 0, 0x41, 1, 0x0b, 4, 0, 0x41, 0, 0x0b, 4, 0, 0x10, 0, 0x0b])
]);
let assertions = 0;
async function rejects(operation, pattern, Type = Error) {
  try { await operation(); }
  catch (error) {
    if (!(error instanceof Type) || !pattern.test(error.message)) throw error;
    ++assertions;
    return;
  }
  throw new Error(`Expected rejection matching ${pattern}`);
}

await rejects(() => createMicron(new Uint8Array([0, 97, 115, 109, 1, 0, 0, 0])), /missing.*ABI version/);
await rejects(() => createMicron(moduleWithVersion(2)), /version 2 is unsupported/);
await rejects(() => createMicron(moduleWithVersion(1)), /missing.*startup exports/);
const memory = new WebAssembly.Memory({initial: 1, maximum: 2});
for (const options of [{threads: true}, {poolSize: 1}, {memory}])
  await rejects(() => createMicron(application, {...options, dedicatedWorker: true}), /private worker memory/);
await rejects(() => createMicron(application, {dedicatedWorker: true, hostImports: () => ({})}), /local profile/);
await rejects(() => createMicron(moduleWithVersion(2), {dedicatedWorker: true}), /version 2 is unsupported/);
const workerImports = new URL('./fixtures/worker_imports.mjs', import.meta.url);
const unsupported = new Uint8Array([0, 97, 115, 109, 2, 0, 0, 0]);
const local = {source: application, hostImports: () => ({app: {value: () => 21}})};
const fallback = await createMicronFromVariants([{source: unsupported}, local, {source: moduleWithVersion(2)}]);
if (fallback.runMain() !== 21) throw new Error('Failed to select the first compatible build');
++assertions;
fallback.shutdown();
await rejects(() => createMicronFromVariants([]), /ordered list/);
await rejects(() => createMicronFromVariants([{source: moduleWithVersion(2)}, local]), /version 2 is unsupported/);
await rejects(() => createMicronFromVariants([{source: unsupported}]), /.*/, WebAssembly.CompileError);
if (typeof Response !== 'undefined')
  await rejects(() => createMicronFromVariants([{source: new Response(null, {status: 404})}, local]), /fetch failed: 404/);
await rejects(() => createMicron(application, {workerImports}), /requires a worker/);
await rejects(() => createMicron(application, {dedicatedWorker: true, workerImports: new URL('../../src/bits/wasm/host.mjs', import.meta.url)}),
              /must export hostImports/);
await rejects(() => createMicron(application, {dedicatedWorker: true, workerImports: new URL('#boot', workerImports)}),
              /Micron worker failed/);
for (const [mode, pattern] of [['#call', /worker import failed/], ['#state', /application state error/]]) {
  const failing = await createMicron(application, {dedicatedWorker: true, workerImports: new URL(mode, workerImports)});
  try {
    await rejects(() => failing.runMain(), pattern);
    await rejects(() => failing.readMemory(0, 1), /stopped/);
  } finally { await failing.terminate(); }
}
if (typeof globalThis.dispatchEvent === 'function')
  await rejects(() => createMicron(application, {dedicatedWorker: true, workerImports: new URL('#decode', workerImports)}),
                /could not be decoded/);
for (const options of [{dedicatedWorker: true}, {threads: true, poolSize: 1}]) {
  const r = await createMicron(application, {...options, initialPages: 3, maximumPages: 4, workerImports});
  try {
    if (await r.runMain() !== (options.threads ? -3 : 3)) throw new Error('Worker imports received incorrect memory');
    const data = options.threads ? r.view(0, 1) : await r.readMemory(0, 1);
    if (data[0] !== 73) throw new Error('Worker import write lost');
    ++assertions;
    await r.shutdown();
  } finally { await r.terminate(); }
}
await rejects(() => createMicron(moduleWithVersion(1), {threads: true, memory}), /shared-memory profile/);
await rejects(() => createMicron(moduleWithVersion(1), {threads: true, hostImports: () => ({})}), /requires the local profile/);
await rejects(() => createMicron(moduleWithVersion(1), {hostImports: () => ({env: {}})}), /namespace env is reserved/);
await rejects(() => createMicron(moduleWithVersion(1), {hostImports: () => ({app: {count: 1}})}), /must contain functions/);
await rejects(() => createMicron(moduleWithVersion(1), {hostImports: async () => ({})}), /synchronously/);
await rejects(() => createMicron(moduleWithVersion(1), {memory, hostImports: imported => {
  if (imported !== memory) throw new Error('Incorrect imported memory');
  return {app: {sum: (a, b) => a + b}};
}}), /missing.*startup exports/);
await rejects(() => bytes(memory, -1, 4), /outside linear memory/);
await rejects(() => bytes(memory, 65535, 2), /outside linear memory/);
await rejects(() => bytes(memory, 0.5, 1), /outside linear memory/);
await rejects(() => bytes(memory, 0, NaN), /outside linear memory/);
const runtime = await createMicron(application, {
  deferInitialize: true,
  hostImports: () => ({app: {value() {
    try { runtime.shutdown(); } catch (error) { if (error.code === -16) return 42; }
    return 0;
  }}})
});
await rejects(() => runtime.runMain(), /not initialized/);
runtime.initialize();
if (runtime.runMain() !== 42) throw new Error('Shutdown accepted from an import during main');
++assertions;
runtime.shutdown();
for (const value of [async () => 42, () => Promise.resolve(42), () => Promise.reject(new Error('async failure')),
                     () => ({then(resolve) { resolve(42); }})]) {
  await rejects(async () => {
    const r = await createMicron(application, {hostImports: () => ({app: {value}})});
    try { r.runMain(); } finally { r.terminate(); }
  }, /synchronous/);
}
if (bytes(memory, 65536, 0).length !== 0) throw new Error('Empty end-of-memory view rejected');
console.log(`PASS runtime host ABI and bounds: ${assertions + 1} assertions`);
