//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include "../snowball/snowball.hpp"
#include <micron/chrono/clock.hpp>
#include <micron/gfx/vk/compute.hpp>
#include <micron/opencl.hpp>

using namespace micron::gfx;
namespace cl = micron::cl;
alignas(u32) static constexpr u8 shader[]{
#embed "../../bin/device_compute.spv"
};
const char *kernel_text = "kernel void mc_apply(global uint *x){uint i=get_global_id(0);x[i]=x[i]*3u+7u;}";

template<class Plan>
bool
check(Plan &p, const char *api, const char *name)
{
  u32 data[1024]{}, expected[1024]{};
  if ( p.write(1, data, 1) || p.write(0, data, 100, micron::numeric_limits<usize>::max()) || p.read(0, data, sizeof(data) + 1)
       || p.read(0, nullptr, 1) )
    return false;
  for ( u32 i = 0; i < 1024; ++i ) data[i] = expected[i] = i * 32324579u;
  if ( !p.write(0, data, sizeof(data)) ) return false;
  u64 ns{};
  for ( u32 t = 0; t < 64; ++t ) {
    u32 j = t * 79 % 1024;
    expected[j] = t;
    if ( !p.write(0, &t, 4, 4 * j) ) return false;
    auto start = micron::chrono::mono_ns();
    if ( !p.run() ) return false;
    ns += micron::chrono::mono_ns() - start;
    if ( !p.read(0, data, sizeof(data)) ) return false;
    for ( u32 i = 0; i < 1024; ++i ) {
      expected[i] = expected[i] * 3u + 7u;
      if ( data[i] != expected[i] ) return false;
    }
  }
  sb::print(api, " ", name, " ", ns);
  return true;
}

int
main()
{
  compute_grid grid{ 16, 64, { 4096 } };
  compute_adapter a{};
  if ( vk::compute_device(9999, a) || cl::compute_device(9999, a) || compute_grid{ 1, 1, { 4, 0, 4 } }.count() ) return 2;
  for ( u32 j = 0; j < 32; ++j ) {
    if ( vk::compute_device(j, a) ) {
      vk::compute_plan p;
      u32 words[sizeof(shader) / 4]{};
      micron::memcpy(reinterpret_cast<u8 *>(words), shader, sizeof(shader));
      if ( p.prepare(j, words, sizeof(shader) / 4, { 1, micron::numeric_limits<u32>::max(), { 4096 } }) ) return 2;
      p.reset();
      if ( p.prepare_with_readback(j, words, sizeof(shader) / 4, grid, 2) ) return 2;
      if ( p.run() || !p.prepare(j, words, sizeof(shader) / 4, grid) || !check(p, "vulkan", a.name.data()) ) return 2;
      p.reset();
      if ( !p.prepare_with_readback(j, words, sizeof(shader) / 4, grid, 1) || !check(p, "vulkan cached", a.name.data()) ) return 2;
    } else if ( !j )
      return 2;
    if ( cl::compute_device(j, a) ) {
      cl::compute_plan p;
      if ( p.prepare(j, kernel_text, "mc_apply", { 1, micron::numeric_limits<u32>::max(), { 4096 } }) ) return 2;
      p.reset();
      if ( p.run() || !p.prepare(j, kernel_text, "mc_apply", grid) || !check(p, "opencl", a.name.data()) ) return 2;
    } else if ( !j )
      return 2;
    if ( !vk::compute_device(j, a) && !cl::compute_device(j, a) ) break;
  }
  return 1;
}
