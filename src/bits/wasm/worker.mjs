// Copyright (c) 2026- David Lucius Severus
// Distributed under the Boost Software License, Version 1.0.
import {createLocal, MicronExit, MicronStateError} from "./host.mjs";
const node = typeof process !== "undefined" && Boolean(process.versions?.node);
const port = node ? (await import("node:worker_threads")).parentPort : globalThis;
const send = (message, transfer = []) => port.postMessage(message, transfer);
let runtime, scheduler, memory, active, busy = false;
function report(error, id, copy = false) {
  // NOTE: application imports can throw values that cannot be printed or cloned
  const message = {type: "failed", id, error: "Micron worker failed"};
  try {
    const reason = String(error);
    if (reason) message.error = reason;
    // NOTE: webkit stacks can omit the error message
    const stack = error?.stack;
    if (typeof stack === "string" && stack) message.error = stack.includes(reason) ? stack : reason + "\n" + stack;
    if (error instanceof MicronExit) message.name = "MicronExit";
    if (id !== undefined && !runtime.stopped && (error instanceof MicronStateError || (copy && error instanceof RangeError))) {
      message.type = "reply";
      message.name = copy ? "RangeError" : "MicronStateError";
    }
    const code = error?.code;
    if (typeof code === "number") message.code = code;
  } catch {}
  send(message);
}
function exitWorker() {
  if (!active || !busy) throw new Error("Invalid Micron worker exit state");
  const park = new Int32Array(new SharedArrayBuffer(4));
  runtime.flushOutput();
  send({...active, type: "worker-exit"});
  for (;;) Atomics.wait(park, 0, 0);
}
async function receive(message) {
  if (message.type === "boot") {
    try {
      scheduler = message.scheduler;
      memory = message.memory ?? new WebAssembly.Memory(message.memoryOptions);
      let hostImports;
      if (message.workerImports) {
        // NOTE: load the factory in each worker because functions cannot be cloned
        ({hostImports} = await import(message.workerImports));
        if (typeof hostImports !== "function") throw new TypeError("Micron worker module must export hostImports");
      }
      runtime = await createLocal(message.module, memory, {
        worker: !!scheduler, deferInitialize: true, hostImports, scheduler, dispatch: send, threadExit: scheduler ? exitWorker : undefined,
        onWrite: (text, stream) => send({type: "write", text, stream})
      });
      send({type: "ready"});
    } catch (error) { report(error); }
  } else if (message.type === "run" || message.type === "cleanup") {
    if (busy || Atomics.load(scheduler, 0)) { send({type: "failed", error: "Invalid Micron worker state"}); return; }
    busy = true; active = message;
    try {
      runtime.exports.__stack_pointer.value = message.stack;
      let result;
      if (message.type === "cleanup") {
        runtime.exports.__tls_base.value = message.tls;
        result = runtime.exports.__micron_wasm_worker_cleanup(message.slot);
        if (result !== 0) throw new Error(`Micron worker cleanup failed: ${result}`);
      } else {
        runtime.exports.__wasm_init_tls(message.tls);
        result = runtime.exports.__micron_wasm_worker_entry(message.slot);
      }
      runtime.flushOutput();
      // Publish only after Wasm has returned: its stack and TLS may now be reused.
      busy = false; active = undefined;
      // The broker sees every preceding output message before publishing completion.
      send({type: "complete", pool: message.pool, control: message.control, result});
    } catch (error) {
      Atomics.store(scheduler, 0, 1);
      report(error);
    }
  } else if (message.type === "call") {
    const {operation, args, id} = message;
    const copy = operation === "readMemory" || operation === "writeMemory";
    try {
      if (operation === "readMemory") {
        const result = runtime.view(...args).slice();
        send({type: "reply", id, result}, [result.buffer]);
      } else if (operation === "writeMemory") {
        runtime.view(args[0], args[1].byteLength).set(args[1]);
        send({type: "reply", id});
      } else {
        const result = runtime[operation](...args);
        send({type: "reply", id, result});
      }
    } catch (error) {
      report(error, id, copy);
    }
  }
}
const decodeFailure = () => send({type: "failed", error: "Micron worker message could not be decoded"});
if (node) {
  port.on("messageerror", decodeFailure);
  port.on("message", receive);
} else {
  port.addEventListener("messageerror", decodeFailure);
  port.addEventListener("message", e => receive(e.data));
}
