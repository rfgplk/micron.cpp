//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/string/strings.hpp"
#include "../snowball/snowball.hpp"
#include "../support/mock_allocators.hpp"
#include "../support/string_rigor.hpp"

namespace
{
// NOTE: force relocation and make untouched storage distinguishable from a terminator
struct moving_allocator: mtest::tracking_allocator<37> {
  static micron::chunk<byte>
  create(usize n, usize alignment)
  {
    auto mem = tracking_allocator::create(n, alignment);
    micron::typeset<byte>(mem.ptr, 0x5a, mem.len);
    return mem;
  }

  static micron::chunk<byte>
  resize(micron::chunk<byte> old, usize n, usize preserve, usize alignment)
  {
    auto next = create(n, alignment);
    if ( preserve ) micron::memcpy(next.ptr, old.ptr, preserve);
    if ( old.ptr ) micron::typeset<byte>(old.ptr, 0x33, old.len);
    destroy(old, alignment);
    return next;
  }
};

using heap = micron::hstring<char, true, moving_allocator>;
using immutable = micron::istring<char, moving_allocator>;

void
check_storage()
{
  sb::test_case("construction and relocation terminate in nonzero storage");
  for ( usize n : mtest::kStrLens ) {
    heap s(n, 'x');
    sb::require(s.size(), n);
    sb::require_true(s.max_size() > n);
    sb::require(s.data()[n], '\0');
    s.reserve(s.max_size() + 23);
    sb::require(s.data()[n], '\0');
    s.try_reserve(s.max_size() + 17);
    sb::require(s.data()[n], '\0');
    const char *p = s.c_str();
    immutable t(p);
    sb::require_true(t.max_size() > n);
    sb::require(t.size(), n);
    sb::require(t.c_str()[n], '\0');
    if ( n >= 300 ) sb::require(s.at(s.begin() + 257), usize{ 257 });
    const auto &cs = s;
    sb::require(cs.at(cs.cend()), n);
    sb::require_throw([&] { (void)cs.at(cs.cend() + 1); });
  }
  immutable empty(400);
  immutable text(310, 'i');
  sb::require(text.at(text.cbegin() + 257), usize{ 257 });
  sb::require(text.at(text.cend()), text.size());
  sb::require_throw([&] { (void)empty.at(empty.cbegin() + 1); });
  sb::end_test_case();

  sb::test_case("full output buffers retain every written character");
  for ( int raw = 0; raw < 2; ++raw ) {
    heap s(31);
    const usize n = s.max_size();
    for ( usize i = 0; i < n; ++i ) s.data()[i] = static_cast<char>('a' + i % 23);
    if ( raw )
      s._buf_set_length(n);
    else
      s.set_size(n);
    sb::require_true(s.max_size() > n);
    sb::require(s.size(), n);
    for ( usize i = 0; i < n; ++i ) sb::require(s[i], static_cast<char>('a' + i % 23));
    sb::require(s.data()[n], '\0');
    sb::require_throw([&] { s.set_size(s.max_size() + 1); });
    sb::require_throw([&] { s._buf_set_length(micron::npos); });
    sb::require(s.size(), n);
    sb::require(s.data()[n], '\0');
  }
  sb::end_test_case();

  sb::test_case("self append across relocation and insert inside source");
  mtest::prng rng(0xbf72c7u);
  for ( usize run = 0; run < 1500; ++run ) {
    const usize n = 2 + rng.next_in(255);
    char original[256];
    mtest::gen_string_with_nuls(rng, original, n);
    const usize from = rng.next_in(n);
    heap s(n + 1);
    s.append(original, n);
    s.append(s.data() + from, n - from);
    sb::require(s.size(), 2 * n - from);
    for ( usize i = 0; i < s.size(); ++i ) sb::require(s[i], original[i < n ? i : i - n + from]);
    sb::require(s.data()[s.size()], '\0');
    micron::string h;
    h.append(original, n);
    micron::sstring<513> a;
    a.try_append(original, n);
    h.insert(h.begin() + from, h);
    a.insert(a.begin() + from, a);
    for ( usize i = 0; i < 2 * n; ++i ) {
      const auto expected = original[i < from ? i : i < from + n ? i - from : i - n];
      sb::require(h[i], expected);
      sb::require(a[i], expected);
    }
    sb::require(h.size(), 2 * n);
    sb::require(a.size(), 2 * n);
    sb::require(h.data()[2 * n], '\0');
    sb::require(a.data()[2 * n], '\0');
  }
  heap s("abcdef");
  s += s.c_str() + 2;
  sb::require_true(s == "abcdefcdef");
  sb::end_test_case();
  sb::test_case("copies use element widths and exact stack capacity");
  micron::hstring<unicode32> utf;
  utf = u"abcd";
  sb::require(utf.size(), usize{ 4 });
  sb::require(utf[2], U'c');
  micron::hstring<char> bytes(U"abcd");
  sb::require_true(bytes == "abcd");
  bytes.erase(bytes.cbegin() + 1, 2);
  sb::require_true(bytes == "ad");
  micron::sstring<8> fixed("abc");
  fixed += "defg";
  sb::require_true(fixed == "abcdefg");
  fixed = fixed.data() + 2;
  sb::require_true(fixed == "cdefg");
  fixed.fast_clear();
  sb::require_true(fixed.empty() && fixed.data()[0] == 'c');
  s.fast_clear();
  sb::require_true(s.empty() && s.data()[0] == 'a');
  text.fast_clear();
  sb::require_true(text.empty() && text.c_str()[0] == 'i');
  sb::end_test_case();

  sb::test_case("size checks reject impossible edits before mutation");
  const char source[] = "abc";
  micron::slice<char> part(source, source + 3);
  sb::require_throw([&] { bytes.append(part, 4); });
  sb::require_throw([&] { fixed.append(part, 4); });
  sb::require_throw([&] { text.append(part, 4); });
  sb::require_throw([&] { text.insert(0, 'x', micron::npos); });
  sb::require_throw([&] { text.insert(0, "ab", (micron::npos / 2) + 1); });
  sb::require_throw([&] { bytes.insert(bytes.begin(), 'x', micron::npos); });
  fixed = "abc";
  volatile usize too_many = micron::npos;
  sb::require_throw([&] { fixed.insert(fixed.begin(), 'x', too_many); });
  sb::require_true(fixed == "abc");
  sb::require_true(bytes == "ad");
  sb::end_test_case();

  sb::test_case("replacement can use any suffix of the destination");
  constexpr char original[] = "abcdefg";
  for ( usize offset = 0; offset <= 7; ++offset )
    for ( usize pos = 0; pos <= 7; ++pos )
      for ( usize n = 0; n <= 7 - pos; ++n ) {
        micron::sstring<16> actual("abcdefg");
        mtest::ref_string<char, 16> expected;
        expected.assign(original, 7);
        expected.replace(pos, n, original + offset, 7 - offset);
        actual.replace(pos, n, actual.c_str() + offset);
        sb::require_true(mtest::seq_eq(actual, expected));
        sb::require(actual[actual.size()], '\0');
      }
  sb::end_test_case();
}

template<typename T>
void
check_stack()
{
  using stack = micron::sstring<32, T>;
  sb::test_case("stack edits terminate after shortening with stale slack");
  stack s;
  s.fill('q');
  s.set_size(1);
  s.push_back(static_cast<T>('b'));
  sb::require(s[2], T{});
  s.insert(s.begin(), static_cast<T>('c'), 3);
  sb::require(s[5], T{});
  stack t;
  t.fill('d', 2);
  s += t;
  sb::require(s[7], T{});
  s.append(t);
  sb::require(s[9], T{});
  s.replace(1u, 1u, t);
  sb::require(s[10], T{});
  s.repeat(2);
  sb::require(s[20], T{});
  s = stack{};
  sb::require_true(s.empty());
  sb::require(s[0], T{});
  s.fill('a', 8);
  const micron::sstring<8, T> empty;
  s = empty;
  sb::require(s[0], T{});
  sb::end_test_case();

  sb::test_case("stack to heap transfers count elements including embedded zeros");
  t.fill('x', 3);
  t[1] = T{};
  t[2] = static_cast<T>(0x67);
  micron::hstring<T> h(2, 'a');
  h.insert(usize{ 1 }, t);
  h.insert(h.begin() + 1, t);
  sb::require(h.size(), usize{ 8 });
  micron::istring<T> base(2, 'a');
  auto i = base.insert(1, t);
  auto a = base.append(t);
  auto b = base.push_back(t);
  sb::require(i.size(), usize{ 5 });
  sb::require(a.size(), usize{ 5 });
  sb::require(b.size(), usize{ 5 });
  for ( usize k = 0; k < t.size(); ++k ) {
    sb::require(h[1 + k], t[k]);
    sb::require(h[4 + k], t[k]);
    sb::require(i[1 + k], t[k]);
    sb::require(a[2 + k], t[k]);
    sb::require(b[2 + k], t[k]);
  }
  sb::end_test_case();
}
}

int
main()
{
  check_storage();
  sb::require(moving_allocator::outstanding(), i64{ 0 });
  check_stack<char>();
  check_stack<unicode16>();
  check_stack<unicode32>();
  return 1;
}
