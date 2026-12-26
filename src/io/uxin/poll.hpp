//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../concepts.hpp"
#include "../../memory/actions.hpp"

#include "bits.hpp"
#include "reader.hpp"

#include "../../control.hpp"
#include "../../linux/poll.hpp"

namespace micron
{
namespace uxin
{

using poll_flag = int;

inline input_event
get_event(const device_t &dev)
{
  input_event event_buf;
  if ( !read_raw(dev, event_buf) ) return {};
  return event_buf;
}

template<auto Fn, typename... Args>
poll_flag
__dispatch(const device_t &device, input_t *owner, Args &...packets)
{
  input_event ev{};
  if constexpr ( requires { requires Fn == get_event; } ) {
    const auto n = __read_event(device, ev);
    if ( n == -error::try_again ) return 0;
    if ( n < 0 ) return -1;
  } else {
    ev = Fn(device);
  }
  bool recorded = false;
  auto send = [&](const input_packet_t &packet) {
    if ( packet.mask_type != ev.type ) return;
    for ( const auto &mask : packet.button_mask ) {
      if ( mask != ev.code ) continue;
      if ( owner && !recorded ) {
        owner->history.push(ev);
        recorded = true;
      }
      if ( packet.callback ) packet.callback(ev.time, ev.code, ev.value);
      auto edge = ev.value ? packet.actuate_callback : packet.release_callback;
      if ( edge ) edge(ev.time, ev.code, ev.value);
      break;
    }
  };
  (send(packets), ...);
  return 0;
}

template<umax_t S, auto Fn, typename... Args>
poll_flag
__poll_device(const device_t &dev, input_t *owner, Args &...packets)
{
  if ( !is_bound(dev) ) return -1;
  auto pfd = make_poll(dev.bound_fd);
  for ( ;; ) {
    const int res = micron::poll_for(pfd, S);
    if ( !res || res == -error::interrupted ) continue;
    if ( res < 0 || micron::poll_invalid(pfd) ) return -1;
    if ( pfd.revents & posix::poll_in ) {
      if ( __dispatch<Fn>(dev, owner, packets...) < 0 ) return -1;
    } else if ( micron::poll_hungup(pfd) || micron::poll_errored(pfd) )
      return -1;
  }
}

template<umax_t S = 250, auto Fn = get_event, typename... Args>
  requires((micron::same_as<micron::remove_cvref_t<Args>, input_packet_t> && ...))
poll_flag
poll(const device_t &dev, Args &&...raw_in)
{
  return __poll_device<S, Fn>(dev, nullptr, raw_in...);
}

template<umax_t S = 250, auto Fn = get_event, typename... Args>
  requires((micron::same_as<input_packet_t, micron::remove_cvref_t<Args>> && ...))
poll_flag
poll(input_t &inp, Args &&...raw_in)
{
  return __poll_device<S, Fn>(inp.device, &inp, raw_in...);
}

inline posix::pollfd
__make_poll(const input_t &arg)
{
  return make_poll(arg.device.bound_fd);
}

template<umax_t S = 1, auto Fn = get_event, typename... Args>
  requires((micron::same_as<input_packet_t, micron::remove_cvref_t<Args>> && ...))
poll_flag
poll_pack(vector<input_t> &inp, Args &&...raw_in)
{
  if ( inp.empty() ) return -1;
  micron::fvector<posix::pollfd> fds;
  for ( const auto &entry : inp ) {
    if ( !is_bound(entry.device) ) return -1;
    fds.push_back(__make_poll(entry));
  }
  for ( ;; ) {
    const int res = micron::poll_for(fds.data(), fds.size(), S);
    if ( !res || res == -error::interrupted ) continue;
    if ( res < 0 || fds.size() != inp.size() ) return -1;
    bool closed = false;
    for ( usize j = 0; j < fds.size(); ++j ) {
      auto &pfd = fds[j];
      if ( pfd.revents & posix::poll_in ) {
        if ( __dispatch<Fn>(inp[j].device, &inp[j], raw_in...) < 0 ) closed = true;
      } else if ( micron::poll_hungup(pfd) || micron::poll_errored(pfd) || micron::poll_invalid(pfd) )
        closed = true;
    }
    if ( closed ) return -1;
  }
}

template<auto Fn = get_event, typename... Args>
  requires((micron::same_as<input_packet_t, micron::remove_cvref_t<Args>> && ...))
poll_flag
poll_pack_once(vector<input_t> &inp, Args &&...raw_in)
{
  for ( const auto &entry : inp )
    if ( !is_bound(entry.device) ) return -1;
  for ( auto &entry : inp )
    if ( __dispatch<Fn>(entry.device, &entry, raw_in...) < 0 ) return -1;
  return 0;
}

template<auto Fn = get_event, typename... Args>
  requires((micron::same_as<input_packet_t, micron::remove_cvref_t<Args>> && ...))
poll_flag
poll_pack_rt(vector<input_t> &inp, Args &&...raw_in)
{
  while ( !inp.empty() && poll_pack_once<Fn>(inp, raw_in...) == 0 ) {
  }
  return -1;
}

};      // namespace uxin
};      // namespace micron
