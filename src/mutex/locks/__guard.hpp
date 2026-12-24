//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../concepts.hpp"
#include "../mutex.hpp"

namespace micron
{
class spin_lock;
class futex_mutex;
template<spin_policy P> class basic_ttas_lock;

namespace __impl
{
// GCC can lower a member-pointer call to a possible vtable load wider than
// the lock. These small mutexes all return a callback equivalent to unlock().
template<class M>
inline constexpr bool __direct_unlock = same_as<M, spin_lock> || same_as<M, mutex> || same_as<M, weak_mutex> || same_as<M, fast_mutex>
                                        || same_as<M, null_lock> || same_as<M, futex_mutex> || (!requires(M &m) {
                                             m();
                                             m.retrieve();
                                           } && same_as<decltype(micron::declval<M &>().lock()), void>);

template<spin_policy P> inline constexpr bool __direct_unlock<basic_ttas_lock<P>> = true;

// Keep the release pointer for layout compatibility and user-defined callbacks.
template<class M>
inline void
__guard_release(M &m, void (M::*release)())
{
  if constexpr ( __direct_unlock<M> )
    m.unlock();
  else
    (m.*release)();
}
}      // namespace __impl
}      // namespace micron
