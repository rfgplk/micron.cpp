//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "api.hpp"

namespace micron::cl
{
// NOTE: the caller keeps the backing storage unchanged until the last lookup
class extensions
{
  struct __list {
    const char *names{}, *versions{};
    usize name_bytes{}, version_bytes{};

    [[nodiscard]] bool
    contains(const char *name) const noexcept
    {
      if ( !names || !name || !*name ) return false;
      const char *list = names;
      while ( *list ) {
        while ( *list == ' ' ) ++list;
        const char *token = list;
        while ( *list && *list != ' ' ) ++list;
        const char *key = name;
        while ( token != list && *token == *key ) {
          ++token;
          ++key;
        }
        if ( token == list && !*key ) return true;
      }
      return false;
    }

    [[nodiscard]] api::cl_version
    revision(const char *name) const noexcept
    {
      if ( !name || !*name ) return 0;
      for ( usize offset = 0; offset < version_bytes; offset += sizeof(api::cl_name_version) ) {
        api::cl_name_version cur{};
        auto *bytes = reinterpret_cast<char *>(&cur);
        for ( usize i = 0; i < sizeof(cur); ++i ) bytes[i] = versions[offset + i];
        usize n{};
        while ( n < sizeof(cur.name) && cur.name[n] && cur.name[n] == name[n] ) ++n;
        if ( n < sizeof(cur.name) && !cur.name[n] && !name[n] ) return cur.version;
      }
      return 0;
    }
  };

  api::cl_platform_id __platform{};
  __list __device_list{}, __platform_list{};

  template<auto Get, class Handle>
  [[nodiscard]] static i32
  __measure(Handle handle, u32 key, u32 version_key, __list &list, usize &total) noexcept
  {
    if ( i32 err = Get(handle, key, 0, nullptr, &list.name_bytes) ) return err;
    if ( !list.name_bytes || list.name_bytes > micron::numeric_limits<usize>::max() - total ) return invalid_value;
    total += list.name_bytes;
    if ( i32 err = Get(handle, version_key, 0, nullptr, &list.version_bytes) ) {
      if ( err != invalid_value ) return err;
      list.version_bytes = 0;
    }
    if ( list.version_bytes % sizeof(api::cl_name_version) || list.version_bytes > micron::numeric_limits<usize>::max() - total )
      return invalid_value;
    total += list.version_bytes;
    return 0;
  }

  template<auto Get, class Handle>
  [[nodiscard]] static i32
  __fetch(Handle handle, u32 key, u32 version_key, __list &list, char *&names, char *&versions) noexcept
  {
    usize written{};
    if ( i32 err = Get(handle, key, list.name_bytes, names, &written) ) return err;
    if ( written != list.name_bytes || names[written - 1] ) return invalid_value;
    list.names = names;
    names += written;
    if ( list.version_bytes ) {
      if ( i32 err = Get(handle, version_key, list.version_bytes, versions, &written) ) return err;
      if ( written != list.version_bytes ) return invalid_value;
      list.versions = versions;
      versions += written;
    }
    return 0;
  }

  template<api::extension_function Fn>
  [[nodiscard]] Fn
  __lookup(const __list &list, api::extension_command<Fn> cmd) const noexcept
  {
    if ( !__platform || !cmd.name || !*cmd.name ) return nullptr;
    if ( !list.contains(cmd.extension_name) ) {
      if ( !cmd.sharing || !list.contains("cl_intel_sharing_format_query")
           || !(list.contains(cmd.sharing) || list.contains(cmd.alternative)) )
        return nullptr;
    }
    if ( cmd.required_version ) {
      const auto version = list.revision(cmd.extension_name);
      if ( version != cmd.required_version ) {
        const u32 major = api::value::cl_version_major(cmd.required_version);
        if ( !major || api::value::cl_version_major(version) != major || version < cmd.required_version ) return nullptr;
      }
      for ( const auto &dependency : api::extension_dependencies ) {
        usize i{};
        while ( dependency.name[i] && dependency.name[i] == cmd.extension_name[i] ) ++i;
        if ( dependency.name[i] || cmd.extension_name[i] ) continue;
        const auto base = list.revision(dependency.base);
        if ( !list.contains(dependency.base) || base < dependency.minimum
             || api::value::cl_version_major(base) > api::value::cl_version_major(dependency.current) )
          return nullptr;
      }
    }
    return reinterpret_cast<Fn>(api::clGetExtensionFunctionAddressForPlatform(__platform, cmd.name));
  }

public:
  [[nodiscard]] i32
  load(api::cl_device_id dev, char *storage, usize bytes, usize *required = nullptr) noexcept
  {
    *this = {};
    if ( !dev ) return api::value::cl_invalid_device;
    if ( !storage && !required ) return invalid_value;
    api::cl_platform_id parent{};
    if ( i32 err = __api::property(dev, api::value::cl_device_platform, parent) ) return err;
    if ( !parent ) return api::value::cl_invalid_platform;
    constexpr u32 device_key = api::value::cl_device_extensions, device_versions = api::value::cl_device_extensions_with_version;
    constexpr u32 platform_key = api::value::cl_platform_extensions, platform_versions = api::value::cl_platform_extensions_with_version;
    __list device_list{}, platform_list{};
    usize total{};
    if ( i32 err = __measure<api::clGetDeviceInfo>(dev, device_key, device_versions, device_list, total) ) return err;
    if ( i32 err = __measure<api::clGetPlatformInfo>(parent, platform_key, platform_versions, platform_list, total) ) return err;
    const usize padding = (device_list.version_bytes || platform_list.version_bytes) ? alignof(api::cl_name_version) - 1 : 0;
    if ( total > micron::numeric_limits<usize>::max() - padding ) return invalid_value;
    if ( required ) *required = total + padding;
    if ( !storage ) return 0;
    if ( bytes < total + padding ) return invalid_value;
    char *versions = storage + ((-reinterpret_cast<uintptr_t>(storage)) & padding);
    char *names = versions + device_list.version_bytes + platform_list.version_bytes;
    if ( i32 err = __fetch<api::clGetDeviceInfo>(dev, device_key, device_versions, device_list, names, versions) ) return err;
    if ( i32 err = __fetch<api::clGetPlatformInfo>(parent, platform_key, platform_versions, platform_list, names, versions) ) return err;
    __device_list = device_list;
    __platform_list = platform_list;
    __platform = parent;
    return 0;
  }

  [[nodiscard]] bool
  device_supports(const char *name) const noexcept
  {
    return __device_list.contains(name);
  }

  [[nodiscard]] bool
  platform_supports(const char *name) const noexcept
  {
    return __platform_list.contains(name);
  }

  [[nodiscard]] api::cl_version
  device_revision(const char *name) const noexcept
  {
    return __device_list.revision(name);
  }

  [[nodiscard]] api::cl_version
  platform_revision(const char *name) const noexcept
  {
    return __platform_list.revision(name);
  }

  template<api::extension_function Fn>
  [[nodiscard]] Fn
  resolve(api::extension_command<Fn> cmd) const noexcept
  {
    return __lookup(__device_list, cmd);
  }

  template<api::extension_function Fn>
  [[nodiscard]] Fn
  resolve_platform(api::extension_command<Fn> cmd) const noexcept
  {
    return __lookup(__platform_list, cmd);
  }
};
}      // namespace micron::cl
