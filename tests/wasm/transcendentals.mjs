//  copyright since 2026 david lucius severus
//
//  distributed under the boost software license version one point zero
//  see the accompanying license file
import {createLocal} from '../../src/bits/wasm/host.mjs';
import {readSync, writeSync} from 'node:fs';
import {readFile} from 'node:fs/promises';
import os from 'node:os';

const ranges = {
  sin: [-100, 100], cos: [-100, 100], tan: [-100, 100],
  exp: [-20, 20], exp2: [-32, 32], exp10: [-8, 8], expm1: [-10, 10],
  log: [0.125, 100], log2: [0.125, 100], log10: [0.125, 100], log1p: [-0.9, 8],
  asin: [-1, 1], acos: [-1, 1], atan: [-8, 8], atan2: [-8, 8], pow: [0.25, 4],
  sinh: [-8, 8], cosh: [-8, 8], tanh: [-8, 8],
  asinh: [-8, 8], acosh: [1, 8], atanh: [-1, 1],
};

function fill(input, [lo, hi]) {
  let seed = 0x95354b23;
  for (let i = 0; i < input.length; ++i) {
    seed = (Math.imul(seed, 1664525) + 1013904223) >>> 0;
    input[i] = lo + (hi - lo) * (seed / 2**32);
  }
}

function control(command) {
  if (process.env.VS_CTL === undefined) return;
  const ack = Buffer.alloc(1);
  writeSync(Number(process.env.VS_CTL), command + '\n');
  do {
    if (!readSync(Number(process.env.VS_ACK), ack)) throw Error('missing perf acknowledgement');
  } while (ack[0] !== 10);
}

const threadClock = typeof process.threadCpuUsage === 'function';
function time(fn, n) {
  const start = threadClock ? process.threadCpuUsage() : process.hrtime.bigint();
  for (let i = 0; i < n; ++i) fn();
  if (!threadClock) return Number(process.hrtime.bigint() - start);
  const elapsed = process.threadCpuUsage(start);
  return 1000 * (elapsed.user + elapsed.system);
}

function check(fn, name, input, second, output) {
  const single = input.BYTES_PER_ELEMENT === 4;
  const ref = name === 'exp2' ? x => 2**x : name === 'exp10' ? x => 10**x : Math[name];
  const bits = single ? new Uint32Array(2) : new BigUint64Array(2);
  const values = new input.constructor(bits.buffer);
  const epsilon = 2 ** (single ? -23 : -52);
  const tiny = 2 ** (single ? -149 : -1074);
  const normal = tiny / epsilon;
  const max = single ? 3.4028234663852886e+38 : Number.MAX_VALUE;
  const edges = [0, -0, Infinity, -Infinity, NaN, 0.125, -1, 1, 2, 0.5, -0.5, tiny, -tiny,
    normal, -normal, max, -max, 1-epsilon/2, 1+epsilon, -1+epsilon/2, 1e-10, -1e-10,
    Math.PI/2, Math.PI, 3*Math.PI/2, 2*Math.PI, 2048, 2**20, 2**33,
    88, -103, 709, -744, 38, -45, 308, -323, 127, -149, 1023, -1074];
  const trig32 = single && /^(sin|cos|tan)$/.test(name);
  if (trig32) {
    // NOTE: interleave ordinary lanes with pole neighbors and scalar repairs
    for (const center of [0x3c800000, 0x3fc90fdb, 0x437ce5f1, 0x43fce5f1, 0x45000000,
                          0x49800000, 0x4c2332e9, 0x4ca332e9, 0x4f800000, 0x6f79be45, 0x6ff9be45]) {
      for (let i = -1; i <= 1; ++i) {
        bits[0] = center + i;
        edges.push(values[0], 0.125, -values[0], -0);
      }
    }
  }
  let worst = 0, at = 0;
  let seed = 0x7be6d139;
  const next = () => ((seed = (Math.imul(seed, 1664525) + 1013904223) >>> 0) / 2**32);
  for (let pass = 0; pass < 64; ++pass) {
    for (let i = 0; i < input.length; ++i) {
      const t = 2 * next() - 1;
      if (pass === 0 && i < edges.length) {
        input[i] = edges[i];
      } else if (trig32 && pass % 16 === 3) {
        // NOTE: spread the mantissas across every finite exponent and both signs
        bits[0] = ((i & 1) << 31) | ((i % 255) << 23) | (seed & 0x7fffff);
        input[i] = values[0];
      } else if (pass % 4 === 0) {
        const [lo, hi] = ranges[name];
        input[i] = lo + (hi-lo) * next();
      } else if (/^(sin|cos|tan)$/.test(name)) {
        const x = t * (single ? 2048 : 2**20);
        input[i] = pass % 2 ? Math.round(x*2/Math.PI) * Math.PI/2 : x;
      } else if (name.startsWith('exp')) {
        const base = name === 'exp10' ? Math.LOG10E : name === 'exp2' ? Math.LOG2E : 1;
        input[i] = t * (single ? 105 : 746) * base;
      } else if (name.startsWith('log')) {
        input[i] = pass % 2 ? 2 ** (t * (single ? 127 : 1023)) : 1 + t;
        if (name === 'log1p') input[i] -= 1;
      } else {
        input[i] = name === 'acosh' ? 1 + Math.abs(t) : name === 'pow' ? 1 + t : t;
      }
    }
    fn();
    for (let i = 0; i < input.length; ++i) {
      const x = input[i], actual = output[i];
      const expected = single ? Math.fround(ref(x, second[i])) : ref(x, second[i]);
      if (trig32 && name !== 'tan' && Math.abs(actual) > 1) throw Error(name+' outside unit interval at '+x);
      if (Object.is(expected, actual)) continue;
      const sameClass = Number.isFinite(actual) && Number.isFinite(expected) &&
        Math.sign(actual) === Math.sign(expected) && actual !== 0;
      values[0] = actual;
      values[1] = expected;
      const ulp = sameClass ? Math.abs(Number(bits[0] - bits[1])) : Infinity;
      if (trig32 && Math.abs(x) >= 2048 && ulp > 1) throw Error(name+' scalar repair at '+x+' missed by '+ulp);
      if (ulp > worst) {
        worst = ulp;
        at = x;
        if (ulp > report.limit) console.error({name, single, x, actual, expected, ulp});
      }
    }
  }
  if (worst > report.limit) process.exitCode = 1;
  return {worst, at};
}

const files = process.argv.slice(2).filter(x => !x.startsWith('--'));
if (!files.length) throw Error('pass modules built from benches/wasm_transcendentals.cpp and add --bench for timing');
const bench = process.argv.includes('--bench');
const only = process.argv.find(arg => arg.startsWith('--only='))?.slice(7);
const report = {cpu: os.cpus()[0].model, node: process.version, modules: []};
if (bench) Object.assign(report, {unit: 'median_ns_per_lane', samples: 7, clock: threadClock ? 'thread_cpu' : 'wall'});
else Object.assign(report, {unit: 'ulp', limit: 4, samples: 65536});
for (const file of files) {
  const module = await WebAssembly.compile(await readFile(file));
  const memory = new WebAssembly.Memory({initial: 256, maximum: 8192});
  const runtime = await createLocal(module, memory);
  const e = runtime.exports;
  const results = {};
  for (const width of [32, 64]) {
    const Type = width === 32 ? Float32Array : Float64Array;
    const input = new Type(memory.buffer, e['input'+width](), 1024);
    const second = new Type(memory.buffer, e['second'+width](), 1024);
    fill(second, [-4, 4]);
    const output = new Type(memory.buffer, e['output'+width](), 1024);
    for (const [name, range] of Object.entries(ranges)) {
      const key = name + '_f' + width;
      if (only && key !== only) continue;
      const fn = e[name+width];
      if (!bench) {
        results[key] = check(fn, name, input, second, output);
        continue;
      }
      fill(input, range);
      time(fn, 4);
      // NOTE: amortize clock granularity and exclude compilation from the hardware counters
      let n = 1;
      while (n < 16384 && time(fn, n) < 8000000) n *= 2;
      control('enable');
      const samples = Array.from({length: report.samples}, () => time(fn, n) / (input.length * n));
      control('disable');
      samples.sort((a,b)=>a-b);
      if (!(samples[3] > 0) || !Number.isFinite(output.reduce((a,b)=>a+b))) throw Error(name+width);
      results[key] = +samples[3].toFixed(3);
    }
  }
  if (!Object.keys(results).length) throw Error('unknown operation ' + only);
  report.modules.push({file, results});
  await runtime.shutdown();
}
console.log(JSON.stringify(report, null, 2));
