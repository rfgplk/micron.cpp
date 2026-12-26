//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../../except.hpp"
#include "../../../gfx/platform/display.hpp"
#include "../../../gfx/platform/wayland.hpp"
#include "../../../linux/io/sys.hpp"
#include "../../../linux/sys/event_codes.hpp"
#include "../../../linux/sys/input.hpp"
#include "../../../memory/mman.hpp"
#include "../../../memory/mmap_bits.hpp"

#include "../wayland_seat.hpp"

#include "../../../errno.hpp"
#include "../../../vector.hpp"

namespace micron
{
namespace uxin
{

template<typename Decoder> class basic_wayland_source
{
  static void
  __on_global(void *data, gfx::platform::wl_registry *registry, u32 name, const char *interface, u32 version) noexcept
  {
    auto *self = static_cast<basic_wayland_source *>(data);
    auto streq = [](const char *a, const char *b) {
      while ( *a && *a == *b ) {
        ++a;
        ++b;
      }
      return *a == 0 && *b == 0;
    };
    if ( self->on_global ) self->on_global(self->user, registry, name, interface, version);
    if ( self->__lib && version && streq(interface, "wl_seat") && !self->__seat ) {
      const u32 use_ver = version < 7 ? version : 7u;
      void *p = self->__lib->wl_proxy_marshal_flags(reinterpret_cast<gfx::platform::wl_proxy *>(registry), 0 /*wl_registry.bind*/,
                                                    &__wl_seat_interface, use_ver, 0, name, "wl_seat", use_ver, nullptr);
      self->__seat = reinterpret_cast<gfx::platform::wl_seat *>(p);
      self->__seat_version = use_ver;
      self->seat_name_ = name;

      static wl_seat_listener_t listener{ &__on_seat_capabilities, &__on_seat_name };
      if ( !p
           || self->__lib->wl_proxy_add_listener(reinterpret_cast<gfx::platform::wl_proxy *>(p),
                                                 reinterpret_cast<void (**)(void)>(&listener), self)
                  < 0 ) {
        self->drop_seat();
        self->error_ = -error::out_of_memory;
      }
    }
  }

  static void
  __on_global_remove(void *data, gfx::platform::wl_registry *, u32 name) noexcept
  {
    auto *self = static_cast<basic_wayland_source *>(data);
    if ( name == self->seat_name_ ) {
      self->drop_seat();
      self->error_ = -error::no_device;
    }
    if ( self->on_global_remove ) self->on_global_remove(self->user, name);
  }

  static void
  __on_seat_capabilities(void *data, gfx::platform::wl_seat *seat, u32 caps) noexcept
  {
    auto *self = static_cast<basic_wayland_source *>(data);
    if ( !(caps & wl_seat_capability_pointer) ) self->drop_pointer();
    if ( !(caps & wl_seat_capability_keyboard) ) self->drop_keyboard();
    if ( (caps & wl_seat_capability_pointer) && !self->pointer_ ) {
      void *p = self->__lib->wl_proxy_marshal_flags(reinterpret_cast<gfx::platform::wl_proxy *>(seat), wl_seat_ops::wl_seat_get_pointer,
                                                    &__wl_pointer_interface, self->__seat_version, 0, nullptr);
      self->pointer_ = reinterpret_cast<gfx::platform::wl_pointer *>(p);
      static wl_pointer_listener_t plistener{
        &__on_p_enter,       &__on_p_leave,     &__on_p_motion,        &__on_p_button,    &__on_p_axis,         &__on_p_frame,
        &__on_p_axis_source, &__on_p_axis_stop, &__on_p_axis_discrete, &__on_p_axis_v120, &__on_p_axis_rel_dir,
      };
      if ( !p
           || self->__lib->wl_proxy_add_listener(reinterpret_cast<gfx::platform::wl_proxy *>(p),
                                                 reinterpret_cast<void (**)(void)>(&plistener), self)
                  < 0 ) {
        self->drop_pointer();
        self->error_ = -error::out_of_memory;
      }
    }
    if ( (caps & wl_seat_capability_keyboard) && !self->keyboard_ ) {
      void *p = self->__lib->wl_proxy_marshal_flags(reinterpret_cast<gfx::platform::wl_proxy *>(seat), wl_seat_ops::wl_seat_get_keyboard,
                                                    &__wl_keyboard_interface, self->__seat_version, 0, nullptr);
      self->keyboard_ = reinterpret_cast<gfx::platform::wl_keyboard *>(p);
      static wl_keyboard_listener_t klistener{
        &__on_k_keymap, &__on_k_enter, &__on_k_leave, &__on_k_key, &__on_k_modifiers, &__on_k_repeat_info,
      };
      if ( !p
           || self->__lib->wl_proxy_add_listener(reinterpret_cast<gfx::platform::wl_proxy *>(p),
                                                 reinterpret_cast<void (**)(void)>(&klistener), self)
                  < 0 ) {
        self->drop_keyboard();
        self->error_ = -error::out_of_memory;
      }
    }
  }

  static void
  __on_seat_name(void *, gfx::platform::wl_seat *, const char *) noexcept
  {
  }

  // pointer callbacks
  static void
  __on_p_enter(void *data, gfx::platform::wl_pointer *pointer, u32 serial, gfx::platform::wl_surface *surface, i32 x, i32 y) noexcept
  {
    auto *self = static_cast<basic_wayland_source *>(data);
    self->__pointer_inside = !self->__surface || self->__surface == surface;
    if ( self->on_serial ) self->on_serial(self->user, serial);
    if ( self->on_pointer_focus ) self->on_pointer_focus(self->user, self->__pointer_inside);
    if ( self->__pointer_inside ) __on_p_motion(data, pointer, 0, x, y);
  }

  static void
  __on_p_leave(void *data, gfx::platform::wl_pointer *, u32, gfx::platform::wl_surface *) noexcept
  {
    auto *self = static_cast<basic_wayland_source *>(data);
    self->__pointer_inside = false;
    if ( self->on_pointer_focus ) self->on_pointer_focus(self->user, false);
  }

  static void
  __on_p_motion(void *data, gfx::platform::wl_pointer *, u32 time, i32 sx_fixed, i32 sy_fixed) noexcept
  {
    auto *self = static_cast<basic_wayland_source *>(data);
    if ( !self->__pointer_inside ) return;
    if ( self->on_position ) self->on_position(self->user, float(sx_fixed) / 256.f, float(sy_fixed) / 256.f);
    if ( !self->on_motion ) return;
    input_event ev{};
    ev.time.tv_sec = static_cast<long>(time / 1000);
    ev.time.tv_usec = static_cast<long>((time % 1000) * 1000);
    ev.type = ev_rel;
    ev.code = rel_x;
    ev.value = sx_fixed >> 8;
    self->on_motion(self->user, ev);
    ev.code = rel_y;
    ev.value = sy_fixed >> 8;
    self->on_motion(self->user, ev);
  }

  static void
  __on_p_button(void *data, gfx::platform::wl_pointer *, u32 serial, u32 time, u32 button, u32 state) noexcept
  {
    auto *self = static_cast<basic_wayland_source *>(data);
    if ( !self->__pointer_inside ) return;
    if ( self->on_serial ) self->on_serial(self->user, serial);
    if ( !self->on_button || button > 0xffffu || state > 1 ) return;
    input_event ev{};
    ev.time.tv_sec = static_cast<long>(time / 1000);
    ev.time.tv_usec = static_cast<long>((time % 1000) * 1000);
    ev.type = ev_key;
    ev.code = static_cast<u16>(button);      // Wayland button codes match BTN_*
    ev.value = (state == wl_pointer_button_state_pressed) ? 1 : 0;
    self->on_button(self->user, ev);
  }

  static void
  __on_p_axis(void *data, gfx::platform::wl_pointer *, u32 time, u32 axis, i32 value_fixed) noexcept
  {
    auto *self = static_cast<basic_wayland_source *>(data);
    if ( !self->__pointer_inside ) return;
    if ( self->on_scroll ) self->on_scroll(self->user, axis, float(value_fixed) / 256.f);
    if ( !self->on_axis ) return;
    input_event ev{};
    ev.time.tv_sec = static_cast<long>(time / 1000);
    ev.time.tv_usec = static_cast<long>((time % 1000) * 1000);
    ev.type = ev_rel;
    ev.code = static_cast<u16>((axis == 0) ? rel_wheel : rel_hwheel);
    ev.value = value_fixed >> 8;
    self->on_axis(self->user, ev);
  }

  static void
  __on_p_frame(void *, gfx::platform::wl_pointer *) noexcept
  {
  }

  static void
  __on_p_axis_source(void *, gfx::platform::wl_pointer *, u32) noexcept
  {
  }

  static void
  __on_p_axis_stop(void *, gfx::platform::wl_pointer *, u32, u32) noexcept
  {
  }

  static void
  __on_p_axis_discrete(void *, gfx::platform::wl_pointer *, u32, i32) noexcept
  {
  }

  static void
  __on_p_axis_v120(void *, gfx::platform::wl_pointer *, u32, i32) noexcept
  {
  }

  static void
  __on_p_axis_rel_dir(void *, gfx::platform::wl_pointer *, u32, u32) noexcept
  {
  }

  // keyboard callbacks
  static void
  __on_k_keymap(void *data, gfx::platform::wl_keyboard *, u32 format, i32 fd, u32 size) noexcept
  {
    auto *self = static_cast<basic_wayland_source *>(data);
    if ( !self->__xkb_available || fd < 0 || size == 0 || size > 4 * 1024 * 1024 || format != 1u ) {
      if ( fd >= 0 ) posix::close(fd);
      self->__keymap.reset();
      self->error_ = size > 4 * 1024 * 1024 ? -error::message_too_long : -error::op_not_supported;
      return;
    }
    // An owned read also makes truncated/raced descriptors an error rather than a SIGBUS mapping fault.
#if !defined(__micron_freestanding) || defined(__micron_eh)
    try {
#endif
      micron::vector<char> bytes;
      bytes.resize(size);
      usize done = 0;
      self->error_ = 0;
      while ( done < size ) {
        const auto count = posix::pread(fd, bytes.data() + done, size - done, static_cast<posix::off64_t>(done));
        if ( count == -error::interrupted ) continue;
        if ( count <= 0 ) {
          self->error_ = count < 0 ? static_cast<i32>(count) : -error::io_error;
          break;
        }
        done += static_cast<usize>(count);
      }
      if ( !self->error_ ) self->error_ = self->__keymap.load_map({ bytes.data(), bytes.size() });
#if !defined(__micron_freestanding) || defined(__micron_eh)
    } catch ( ... ) {
      self->error_ = -error::out_of_memory;
    }
#endif
    if ( self->error_ ) self->__keymap.reset();
    posix::close(fd);
  }

  static void
  __on_k_enter(void *data, gfx::platform::wl_keyboard *, u32, gfx::platform::wl_surface *surface, void *) noexcept
  {
    auto *self = static_cast<basic_wayland_source *>(data);
    self->__keyboard_inside = !self->__surface || self->__surface == surface;
    if ( self->on_keyboard_focus ) self->on_keyboard_focus(self->user, self->__keyboard_inside);
  }

  static void
  __on_k_leave(void *data, gfx::platform::wl_keyboard *, u32, gfx::platform::wl_surface *) noexcept
  {
    auto *self = static_cast<basic_wayland_source *>(data);
    self->__keyboard_inside = false;
    if ( self->on_keyboard_focus ) self->on_keyboard_focus(self->user, false);
  }

  static void
  __on_k_key(void *data, gfx::platform::wl_keyboard *, u32 serial, u32 time, u32 key, u32 state) noexcept
  {
    auto *self = static_cast<basic_wayland_source *>(data);
    const bool pressed = (state == wl_keyboard_key_state_pressed);
    if ( !self->__keyboard_inside || key > 0xffffu || state > 1 ) return;
    if ( self->on_serial ) self->on_serial(self->user, serial);

    if ( self->on_key ) {
      input_event ev{};
      ev.time.tv_sec = static_cast<long>(time / 1000);
      ev.time.tv_usec = static_cast<long>((time % 1000) * 1000);
      ev.type = ev_key;
      ev.code = static_cast<u16>(key);
      ev.value = pressed ? 1 : 0;
      self->on_key(self->user, ev);
    }

    if ( self->__keymap.valid() ) {
      self->__keymap.update_key(key, pressed);
      if ( self->on_keysym ) {
        u32 sym = self->__keymap.translate_key(key);
        u32 utf32 = self->__keymap.translate_utf32(key);
        self->on_keysym(self->user, key, sym, utf32, pressed);
      }
    }
  }

  static void
  __on_k_modifiers(void *data, gfx::platform::wl_keyboard *, u32, u32 depressed, u32 latched, u32 locked, u32 group) noexcept
  {
    auto *self = static_cast<basic_wayland_source *>(data);
    if ( self->__keymap.valid() ) self->__keymap.update_mods(depressed, latched, locked, group);
    if ( self->on_modifiers ) self->on_modifiers(self->user, depressed, latched, locked, group);
  }

  static void
  __on_k_repeat_info(void *data, gfx::platform::wl_keyboard *, i32 rate, i32 delay) noexcept
  {
    auto *self = static_cast<basic_wayland_source *>(data);
    if ( self->on_repeat ) self->on_repeat(self->user, rate, delay);
  }

  gfx::platform::wayland_display_t *__dpy = nullptr;
  gfx::platform::wayland_lib_t *__lib = nullptr;
  gfx::platform::wl_seat *__seat = nullptr;
  gfx::platform::wl_registry *__registry = nullptr;
  gfx::platform::wl_surface *__surface = nullptr;
  bool __pointer_inside = false;
  bool __keyboard_inside = false;
  gfx::platform::wl_pointer *pointer_ = nullptr;
  gfx::platform::wl_keyboard *keyboard_ = nullptr;
  u32 __seat_version = 0;
  u32 seat_name_ = ~0u;
  bool __xkb_available = false;
  Decoder __keymap;
  i32 error_ = 0;

  void
  drop_seat() noexcept
  {
    drop_keyboard();
    drop_pointer();
    if ( __seat ) {
      if ( __seat_version < 5 )
        __lib->wl_proxy_destroy(reinterpret_cast<gfx::platform::wl_proxy *>(__seat));
      else
        __lib->wl_proxy_marshal_flags(reinterpret_cast<gfx::platform::wl_proxy *>(__seat), wl_seat_ops::wl_seat_release, nullptr,
                                      __seat_version, 1);
      __seat = nullptr;
    }
    seat_name_ = ~0u;
    __seat_version = 0;
  }

  void
  drop_keyboard() noexcept
  {
    if ( !keyboard_ ) return;
    if ( __seat_version < 3 )
      __lib->wl_proxy_destroy(reinterpret_cast<gfx::platform::wl_proxy *>(keyboard_));
    else
      __lib->wl_proxy_marshal_flags(reinterpret_cast<gfx::platform::wl_proxy *>(keyboard_), wl_seat_ops::wl_keyboard_release, nullptr,
                                    __seat_version, 1);
    keyboard_ = nullptr;
    __keyboard_inside = false;
    __keymap.reset();
    if ( on_keyboard_focus ) on_keyboard_focus(user, false);
    if ( on_repeat ) on_repeat(user, 0, 0);
  }

  void
  drop_pointer() noexcept
  {
    if ( !pointer_ ) return;
    if ( __seat_version < 3 )
      __lib->wl_proxy_destroy(reinterpret_cast<gfx::platform::wl_proxy *>(pointer_));
    else
      __lib->wl_proxy_marshal_flags(reinterpret_cast<gfx::platform::wl_proxy *>(pointer_), wl_seat_ops::wl_pointer_release, nullptr,
                                    __seat_version, 1);
    pointer_ = nullptr;
    __pointer_inside = false;
    if ( on_pointer_focus ) on_pointer_focus(user, false);
  }

public:
  ~basic_wayland_source() { release(); }

  basic_wayland_source() = default;
  basic_wayland_source(const basic_wayland_source &) = delete;
  basic_wayland_source &operator=(const basic_wayland_source &) = delete;

  // NOTE: in terminal sessions that are run by a different user than host, this will fail, without reconfig
  void
  bind(gfx::platform::display &dpy, gfx::platform::wl_surface *surface = nullptr, bool synchronous = true)
  {
    if ( dpy.backend() != gfx::platform::backend_tag_t::wayland ) {
      exc<except::logic_error>("basic_wayland_source: gfx::platform::display is not Wayland");
    }
    release();
    error_ = 0;
    __dpy = dpy.as_wayland();
    if ( !__dpy || !__dpy->lib() ) exc<except::logic_error>("basic_wayland_source: wayland_display_t missing");
    __lib = __dpy->lib();
    __surface = surface;
    __registry = __lib->wl_display_get_registry(__dpy->display());
    if ( !__registry ) exc<except::library_error>("basic_wayland_source: registry unavailable");

    static gfx::platform::wl_registry_listener_t reg_listener{ &__on_global, &__on_global_remove };
    if ( __lib->wl_proxy_add_listener(reinterpret_cast<gfx::platform::wl_proxy *>(__registry),
                                      reinterpret_cast<void (**)(void)>(&reg_listener), this)
         < 0 ) {
      release();
      exc<except::library_error>("basic_wayland_source: cannot install registry listener");
    }
    __xkb_available = __keymap.prepare();
    if ( synchronous ) {
      if ( __lib->wl_display_roundtrip(__dpy->display()) < 0 || __lib->wl_display_roundtrip(__dpy->display()) < 0 || !__seat ) {
        release();
        exc<except::library_error>("wayland_source: cannot bind input seat");
      }
    }
  }

  // raw evdev key event
  void (*on_key)(void *user, const input_event &ev) = nullptr;
  // pointer button event
  void (*on_button)(void *user, const input_event &ev) = nullptr;
  // pointer motion
  void (*on_motion)(void *user, const input_event &ev) = nullptr;
  // scroll wheel
  void (*on_axis)(void *user, const input_event &ev) = nullptr;
  // xkbcommon keysym
  void (*on_keysym)(void *user, u32 evdev_code, u32 keysym, u32 utf32, bool pressed) = nullptr;
  void *user = nullptr;
  void (*on_global)(void *, gfx::platform::wl_registry *, u32, const char *, u32) = nullptr;
  void (*on_global_remove)(void *, u32) = nullptr;
  void (*on_modifiers)(void *, u32, u32, u32, u32) = nullptr;
  void (*on_pointer_focus)(void *, bool) = nullptr;
  void (*on_keyboard_focus)(void *, bool) = nullptr;
  void (*on_position)(void *, float, float) = nullptr;
  void (*on_scroll)(void *, u32, float) = nullptr;
  void (*on_repeat)(void *, i32, i32) = nullptr;
  void (*on_serial)(void *, u32) = nullptr;

  bool
  xkb_available() const noexcept
  {
    return __xkb_available && __keymap.valid();
  }

  void
  poll() noexcept
  {
    if ( __dpy ) __dpy->dispatch_pending();
  }

  void
  release() noexcept
  {
    if ( !__lib ) return;
    drop_seat();
    if ( __registry ) __lib->wl_proxy_destroy(reinterpret_cast<gfx::platform::wl_proxy *>(__registry));
    __registry = nullptr;
    __lib = nullptr;
    __keymap.reset();
    __dpy = nullptr;
    __surface = nullptr;
    __pointer_inside = __keyboard_inside = false;
  }

  Decoder &
  decoder() noexcept
  {
    return __keymap;
  }

  const Decoder &
  decoder() const noexcept
  {
    return __keymap;
  }

  i32
  take_error() noexcept
  {
    const auto result = error_;
    error_ = 0;
    return result;
  }

  gfx::platform::wl_seat *
  seat() const noexcept
  {
    return __seat;
  }
};

};      // namespace uxin
};      // namespace micron
