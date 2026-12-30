// Copyright (c) 2026 micron contributors.
// Distributed under the Boost Software License, Version 1.0.
import {MicronStateError} from '../../../src/bits/wasm/host.mjs';

export function hostImports(memory) {
  const mode = new URL(import.meta.url).hash;
  if (mode === '#boot') throw Object.create(null);
  if (mode === '#decode') globalThis.dispatchEvent(new MessageEvent('messageerror'));
  const shared = typeof SharedArrayBuffer !== 'undefined' && memory.buffer instanceof SharedArrayBuffer;
  return {app: {value() {
    if (mode === '#call') throw Object.assign(new Error('worker import failed'), {code: () => 1});
    if (mode === '#state') throw new MicronStateError('application state error', -16);
    const data = new Uint8Array(memory.buffer);
    data[0] = 73;
    return (shared ? -1 : 1) * data.length / 65536;
  }}};
}
