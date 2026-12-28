//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#define MICRON_CORO_URING
#define MICRON_CORO_STATS
#define MICRON_CORO_PBUF_ENTRIES 8u

#include "../../src/tasks/coroutine/wave.hpp"

#include "../snowball/snowball.hpp"

namespace co = micron::coro;
namespace io = micron::coro::io;
namespace ring = micron::uring;

static void
test_receiver()
{
  co::__wring wr{};
  co::__frame_base frame{};
  io::mrecv_t receiver;
  auto &op = receiver.__op;
  op.__ring = 0;
  op.__f = &frame;
  op.__live.store(1);
  op.__qh.store(~0u);
  op.__qt.store(~0u);
  wr.__pending.store(1);
  u32 resumes = 0;
  auto submit = [&](co::__frame_base *p) {
    sb::require(p == &frame);
    sb::require(!io::mrecv_live(receiver));
    sb::require(wr.__pending.get() == 0);
    ++resumes;
  };

  op.__st.store(co::__io_mop_parking);
  ring::cqe c{};
  c.user_data = co::__io_ud_make(co::__io_ud_mop, ring::__ptr64(&op));
  c.flags = ring::cqe_f_more | ring::cqe_f_buffer | (5u << ring::cqe_buffer_shift);
  c.res = 23;
  co::__io_dispatch_multi(wr, c, submit);
  sb::require(resumes == 0 && op.__st.get() == co::__io_mop_pending);
  sb::require(io::mrecv_live(receiver) && wr.__pending.get() == 1);
  auto next = io::mrecv_next(receiver);
  sb::require(next.await_ready());
  const auto chunk = next.await_resume();
  sb::require(chunk.__res == 23 && chunk.__bid == 5 && chunk.__fl == (co::__io_mev_buf | co::__io_mev_more));
  sb::require(op.__qh.get() == 0 && op.__qt.get() == 0);
  sb::require(!next.await_ready());

  op.__st.store(co::__io_mop_parked);
  c.flags = 0;
  c.res = -125;
  co::__io_dispatch_multi(wr, c, submit);
  sb::require(resumes == 1 && op.__st.get() == co::__io_mop_idle);
  sb::require(next.await_resume().__res == -125);
  sb::require(next.await_ready());
  sb::require(next.await_resume().__res == -61);

  // NOTE: an unread final event still owns its buffer after the kernel disarms the receiver
  auto &pool = co::__io_rings[0].__pb;
  ring::buf_ring br{};
  byte arena[1]{};
  pool.__br = &br;
  pool.__arena = arena;
  pool.__state.store(1);
  {
    io::mrecv_t dropped;
    dropped.__op.__push({ 1, 0, 0, co::__io_mev_buf });
  }
  sb::require(br.tail == 1 && pool.__tail_shadow == 1);
  pool.__state.store(2);
  pool.__br = nullptr;
  pool.__arena = nullptr;
  pool.__tail_shadow = 0;
  co::__io_pb_shutdown(co::__io_rings[0]);
  sb::require(pool.__state.get() == 0);
}

static void
test_wave(u32 state)
{
  co::__wring wr{};
  co::__frame_base frame{};
  co::__io_wave w{};
  co::__io_wop nodes[2]{};
  w.__st.store(state);
  w.__left.store(2);
  w.__f = &frame;
  wr.__pending.store(1);
  u32 resumes = 0;
  for ( u32 i = 0; i < 2; ++i ) {
    nodes[i].__w = &w;
    ring::cqe c{};
    c.user_data = co::__io_ud_make(co::__io_ud_wop, ring::__ptr64(&nodes[i]));
    c.res = i == 0 ? 17 : -9;
    co::__io_dispatch_multi(wr, c, [&](co::__frame_base *p) {
      sb::require(p == &frame && w.__left.get() == 0 && w.__st.get() == co::__io_st_resumed);
      sb::require(nodes[0].__res == 17 && nodes[1].__res == -9);
      ++resumes;
    });
    sb::require(w.__left.get() == 1u - i);
    if ( i == 0 ) sb::require(wr.__pending.get() == 1 && resumes == 0);
  }
  sb::require(resumes == static_cast<u32>(state == co::__io_st_suspended));
  sb::require(wr.__pending.get() == static_cast<u32>(state == co::__io_st_submitted));
  if ( state == co::__io_st_submitted ) sb::require(w.__st.get() == co::__io_st_done_early);
  if ( state == co::__io_st_abandoned ) sb::require(w.__st.get() == co::__io_st_abandoned);
  if ( resumes ) w.__fin.store(1);
  sb::require(io::__wave_settle(w));
}

static micron::task<i32>
off_worker(co::__io_wave *w)
{
  co::__io_wop node{};
  ring::sqe q{};
  io::__wave_awaitable awaiter{ &q, &node, w, 1, 0 };
  co_return co_await awaiter;
}

static void
test_inline()
{
  co::__wring wr{};
  co::__io_op op{};
  co::__io_cxl_node cancel{};
  op.__st.store(co::__io_st_done_early);
  op.__res = 42;
  wr.__pending.store(1);
  sb::require(!io::__finish_submission(wr, op, cancel, nullptr));
  sb::require(op.__res == 42 && wr.__pending.get() == 0 && wr.__stat.inline_completions.get() == 1);

  co::__io_wave w{};
  co::__io.any_live.store(1);
  auto task = off_worker(&w);
  task.handle().resume();
  sb::require(task.done() && task.result() == -38);
  sb::require(w.__left.get() == 0);
  co::__io.any_live.store(0);
}

static void
test_failed_enter()
{
  // NOTE: the invalid enter descriptor forces an error even without kernel support
  co::__wring wr{};
  ring::sqe slots[4]{};
  u32 head = ~0u;
  u32 tail = head;
  u32 mask = 3;
  wr.__r.sq_head = &head;
  wr.__r.sq_tail = &tail;
  wr.__r.sq_mask = &mask;
  wr.__r.__sq_entries = 4;
  wr.__r.sqes = slots;
  co::__io.dispatch = [](co::__wring &w, const ring::cqe &c) noexcept {
    sb::require(c.user_data == 11 && c.res < 0);
    w.__pending.sub_fetch(1, micron::memory_order_acq_rel);
  };
  wr.__pending.store(1);
  auto *staged = wr.__r.get_sqe();
  sb::require(staged != nullptr);
  staged->user_data = 11;
  wr.__r.advance_sq();
  ring::sqe batch[2]{};
  sb::require(!co::__io_submit_own_n(wr, batch, 2));
  sb::require(tail == head && wr.__r.to_submit == 0 && wr.__pending.get() == 0);
  sb::require(wr.__r.sq_space_left() == 4 && wr.__cq_lk.get() == 0);
  wr.__r.sqes = nullptr;
  co::__io.dispatch = nullptr;
}

static void
test_fixed()
{
  const i32 first = co::acquire_fixed();
  sb::require(first >= 0);
  byte *p = co::fixed_ptr(first);
  if ( p == nullptr ) sb::error("acquired fixed buffer has no storage");
  p[co::fixed_size() - 1] = 67;
  co::__io_fixed_shutdown();
  const i32 second = co::acquire_fixed();
  sb::require(second >= 0 && second != first);
  sb::require(co::fixed_ptr(first) == p && p[co::fixed_size() - 1] == 67);
  co::release_fixed(first);
  co::release_fixed(second);
  co::__io_fixed_shutdown();
  sb::require(co::fixed_ptr(first) == nullptr);
}

static micron::task<i32>
silent_wave(co::__io_wave *w, i32 fd)
{
  char buf[1]{};
  co::__io_wop node{};
  ring::sqe q{};
  ring::prep_read(&q, fd, buf, sizeof(buf), ~0ull);
  io::__wave_awaitable awaiter{ &q, &node, w, 1, 0 };
  co_return co_await awaiter;
}

static micron::task<bool>
drop_wave(i32 fd)
{
  if ( !co::__io_own_ring() ) co_return false;
  co::__io_wave w{};
  {
    auto task = silent_wave(&w, fd);
    task.handle().resume();
    sb::require(!task.done() && w.__left.get() == 1 && co::io_pending() == 1);
  }
  co_return w.__left.get() == 0 && w.__st.get() == co::__io_st_abandoned && co::io_pending() == 0;
}

int
main()
{
  test_receiver();
  test_wave(co::__io_st_submitted);
  test_wave(co::__io_st_suspended);
  test_wave(co::__io_st_abandoned);
  test_inline();
  test_failed_enter();
  test_fixed();
  ring::ring probe;
  if ( probe.init(4) == 0 && micron::kernel::has(micron::kernel::ver(6, 0)) ) {
    int pipe[2];
    sb::require(micron::syscall(SYS_pipe2, pipe, 0) == 0);
    co::start_coroutine_runtime(1);
    sb::require(co::sync_wait(drop_wave(pipe[0])));
    co::stop_coroutine_runtime();
    micron::syscall(SYS_close, pipe[0]);
    micron::syscall(SYS_close, pipe[1]);
  }
  sb::print("coroutine io handoffs passed");
  return 1;
}
