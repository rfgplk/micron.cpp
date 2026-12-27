//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
// The display backends throw on setup failure.
#include "../../src/bits/__arch.hpp"

#if defined(__micron_exceptions)
#include "../../src/gfx/gl/window.hpp"

namespace p = micron::gfx::platform;
using gl_window = micron::gfx::gl::window;
using create_fn = void (p::x11_window_t::*)(p::x11_display_t &, p::XVisualInfo *, i32, i32, const char *);

static_assert(micron::same_as<decltype(&p::x11_window_t::create), create_fn>);
static_assert(sizeof(p::window_hooks) == 6 * sizeof(void *));
#if defined(__micron_arch_amd64)
static_assert(sizeof(p::window) == 456 && sizeof(gl_window) == 592);
#elif defined(__micron_arch_x86)
static_assert(sizeof(p::window) == 252 && sizeof(gl_window) == 336);
#endif

static_assert(requires(p::display &d, p::window_hooks hooks) {
  p::window(d, 1, 1, "", {});
  p::window(d, 1, 1, "", hooks);
  p::window(d, 1, 1, "", { .x11_event_mask = 1L });
  p::window(d, 1, 1, "", hooks, 1L);
  gl_window(d, 1, 1, "", {});
  gl_window(d, 1, 1, "", {}, 1L);
  gl_window(1, 1, "", {});
  gl_window(1, 1, "", {}, 1L);
});
#endif

int
main()
{
  return 1;
}
