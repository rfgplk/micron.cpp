// Copyright (c) 2026 micron contributors.
// Distributed under the Boost Software License, Version 1.0.
import {createMicron, MicronStateError} from '../../src/bits/wasm/host.mjs';
import {checkUtf8} from './runtime_utf8.mjs';
import {checkShutdownRace, deadline} from './runtime_host_lifecycle.mjs';

async function rejects(operation, check) {
  try { await operation(); }
  catch (error) {
    if (check(error)) return;
    throw error;
  }
  throw new Error('Expected the dedicated worker operation to fail');
}

export async function checkDedicated(source) {
  const options = {dedicatedWorker: true, maximumPages: 1024};
  const output = [];
  const runtime = await createMicron(source, {...options, onWrite: (text, stream) => output.push({text, stream})});
  try {
    if (runtime.memory || runtime.view || runtime.exports) throw new Error('Dedicated memory must stay in the worker');
    const main = runtime.runMain();
    if (!(main instanceof Promise) || await main !== 1) throw new Error('Expected asynchronous main');
    if (await runtime.call('test_utf8_workers') !== -95) throw new Error('Unexpected shared thread support');
    const size = 17 * 1024 * 1024;
    const pointer = await runtime.call('test_reserve', size);
    if (!pointer || (await runtime.readMemory(pointer, 1))[0] !== 0x35 ||
        (await runtime.readMemory(pointer + size - 1, 1))[0] !== 0xa7) throw new Error('Private growth failed');
    const input = new Uint8Array([0, 65, 66, 0]);
    const write = runtime.writeMemory(pointer, input.subarray(1, 3));
    input.fill(0);
    const read = runtime.readMemory(pointer, 2);
    await write;
    const copy = await read;
    if (copy[0] !== 65 || copy[1] !== 66) throw new Error('Write ordering or snapshot failed');
    copy.fill(0);
    if (await runtime.call('test_write', pointer, 2) !== 2 || output.pop()?.text !== 'AB')
      throw new Error('Read exposed live worker memory');
    await rejects(() => runtime.readMemory(0xfffffff0, 64), e => e instanceof RangeError);
    await rejects(() => runtime.readMemory(0), e => e instanceof RangeError);
    await rejects(() => runtime.writeMemory(-1, input), e => e instanceof RangeError);
    await rejects(() => runtime.writeMemory(undefined, input), e => e instanceof RangeError);
    await rejects(() => runtime.writeMemory(0, [1]), e => e instanceof TypeError);
    await rejects(() => runtime.call('__micron_wasm_shutdown'), e => e instanceof MicronStateError && e.code === -38);
    await checkUtf8(runtime, output);
    await rejects(() => runtime.readMemory(pointer, 1), e => /stopped/.test(e.message));
  } finally { await runtime.terminate(); }

  const next = await createMicron(source, options);
  try { await checkShutdownRace(next); }
  finally { await next.terminate(); }

  let entered;
  const ready = new Promise(resolve => { entered = resolve; });
  const busy = await createMicron(source, {...options, onWrite(text) { if (text === 'B') entered(); }});
  try {
    if (busy.memory) throw new Error('Refusing to block the caller');
    const pending = rejects(() => busy.call('test_busy'), e => /terminated/.test(e.message));
    await deadline(ready, 5000, 'enter dedicated worker');
    const queued = rejects(() => busy.runMain(), e => /terminated/.test(e.message));
    await deadline(Promise.all([pending, queued, busy.terminate()]), 5000, 'terminate busy worker');
  } finally { await busy.terminate(); }
}

if (typeof process !== 'undefined' && process.versions?.node && process.argv[1] &&
    import.meta.url === (await import('node:url')).pathToFileURL(process.argv[1]).href) {
  await checkDedicated(process.argv[2]);
  console.log('PASS dedicated worker');
}
