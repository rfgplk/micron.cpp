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
void
check_masks()
{
  sb::test_case("dense removal and replacement across all sixteen byte masks");
  for ( u32 mask = 0; mask < 65536; ++mask ) {
    char input[51];
    const usize n = 35 + (mask & 15u);
    for ( usize i = 0; i < n; ++i ) {
      const bool marked = i < 4 || (i >= 17 && i < 33 && (mask & (1u << (i - 17)))) || i == 33;
      input[i] = marked ? '!' : static_cast<char>(i + 127);
    }
    micron::sstring<52> text;
    text.try_append(input, n);
    for ( usize width = 1; width <= 2; ++width ) {
      auto removed = text;
      auto replaced = text;
      removed.remove_all(width == 1 ? "!" : "!!");
      if ( width == 2 ) replaced.replace_all("!!", "x");
      usize a = 0, b = 0;
      bool ok = true;
      for ( usize i = 0; i < n; ) {
        if ( input[i] == '!' && (width == 1 || (i + 1 < n && input[i + 1] == '!')) ) {
          if ( width == 2 ) ok &= replaced[b++] == 'x';
          i += width;
        } else {
          ok &= removed[a++] == input[i];
          if ( width == 2 ) ok &= replaced[b++] == input[i];
          ++i;
        }
      }
      sb::require_true(ok && a == removed.size() && removed[a] == 0);
      if ( width == 2 ) sb::require_true(b == replaced.size() && replaced[b] == 0);
    }
  }
  sb::end_test_case();
}

template<typename T>
void
check_sets()
{
  sb::test_case("bounded set search and transforms agree across lane boundaries");
  mtest::prng rng(0x144a8b7u);
  const T alphabet[] = { ' ', '\t', '\n', '\r', 'a', 'Z', 'q', '!', '0', static_cast<T>(0x141), static_cast<T>(0x120) };
  for ( usize n = 0; n <= 130; ++n ) {
    T raw[130];
    for ( usize i = 0; i < n; ++i ) raw[i] = alphabet[rng.next_in(11)];
    micron::sstring<131, T> a;
    a.try_append(raw, n);
    mtest::ref_string<T, 131> ref;
    ref.assign(raw, n);
    for ( usize k = 0; k <= 11; ++k ) {
      const usize pos = rng.next_in(n + 3);
      micron::sstring<12, T> set;
      set.try_append(alphabet, k);
      sb::require(a.find_first_of(set, pos), ref.find_first_of(alphabet, k, pos));
      sb::require(a.find_last_of(set, pos), ref.find_last_of(alphabet, k, pos));
      sb::require(a.find_first_not_of(set, pos), ref.find_first_not_of(alphabet, k, pos));
      sb::require(a.find_last_not_of(set, pos), ref.find_last_not_of(alphabet, k, pos));
      const T *p = set.data();
      sb::require(a.find_first_of(p, pos), ref.find_first_of(alphabet, k, pos));
      sb::require(a.find_last_of(p, pos), ref.find_last_of(alphabet, k, pos));
      sb::require(a.find_first_not_of(p, pos), ref.find_first_not_of(alphabet, k, pos));
      sb::require(a.find_last_not_of(p, pos), ref.find_last_not_of(alphabet, k, pos));
    }
    a.trim().reverse();
    ref.trim();
    ref.reverse();
    sb::require_true(mtest::seq_eq(a, ref));
    a.to_upper();
    for ( usize i = 0; i < ref.len; ++i ) {
      const auto c = ref.buf[i];
      sb::require(a[i], static_cast<T>(c >= 'a' && c <= 'z' ? c - 32 : c));
    }
    a.to_lower();
    for ( usize i = 0; i < ref.len; ++i ) {
      const auto c = ref.buf[i];
      sb::require(a[i], static_cast<T>(c >= 'A' && c <= 'Z' ? c + 32 : c));
    }
  }
  sb::end_test_case();
}

template<typename T>
void
check_edits()
{
  sb::test_case("bounded reverse search and nonoverlapping edits against a scalar oracle");
  mtest::prng rng(0xfaa10961u);
  for ( usize run = 0; run < 4000; ++run ) {
    const usize n = rng.next_in(257);
    const usize m = rng.next_in(10);
    const usize k = rng.next_in(m + 1);
    const usize pos = rng.next_in(275);
    T raw[256], key[10], sub[10];
    mtest::gen_string_with_nuls(rng, raw, n, mtest::alpha::small);
    mtest::gen_string_with_nuls(rng, key, m, mtest::alpha::small);
    mtest::gen_string_with_nuls(rng, sub, k, mtest::alpha::small);
    if ( m && m <= n && (run & 1) ) micron::memcpy(key, raw + rng.next_in(n - m + 1), m);

    micron::sstring<257, T> a;
    micron::hstring<T> b;
    micron::sstring<10, T> needle;
    micron::sstring<33, T> replacement;
    a.try_append(raw, n);
    b.append(raw, n);
    needle.try_append(key, m);
    replacement.try_append(sub, k);
    mtest::ref_string<T, 257> ref;
    ref.assign(raw, n);
    sb::require(a.count(needle), ref.count_seq(key, m));
    sb::require(a.rfind(needle, pos), ref.rfind_seq(key, m, pos));
    sb::require(a.rfind(needle), ref.rfind_seq(key, m));

    auto edited = a;
    edited.replace_all(needle, replacement);
    if ( m ) {
      usize idx = 0;
      while ( (idx = ref.find_seq(key, m, idx)) != micron::npos ) {
        ref.replace(idx, m, sub, k);
        idx += k;
      }
    }
    sb::require_true(mtest::seq_eq(edited, ref));
    sb::require(edited[edited.size()], T{});

    ref.assign(raw, n);
    ref.remove_all(key, m);
    a.remove_all(needle);
    b.remove_all(needle);
    sb::require_true(mtest::seq_eq(a, ref) && mtest::seq_eq(b, ref));
    for ( usize j = ref.len; j <= n; ++j ) {
      sb::require(a.data()[j], T{});
      sb::require(b.data()[j], T{});
    }
  }
  sb::end_test_case();
}
}

int
main()
{
  sb::test_case("adjacent unequal bytes do not contribute to match counts");
  const micron::sstring<9> text8("bcbcbcbc");
  sb::require(text8.count('b'), usize{ 4 });
  sb::require(text8.count("b"), usize{ 4 });
  sb::end_test_case();
  check_masks();
  check_sets<char>();
  check_sets<unicode16>();
  check_sets<unicode32>();
  check_edits<char>();
  check_edits<unicode16>();
  check_edits<unicode32>();

  sb::test_case("aliased patterns and replacements retain their original contents");
  micron::string h("abcabcabc");
  h.remove_all(h.data() + 6);
  sb::require_true(h.empty());
  micron::sstring<64> s("aaaaaaa");
  s.remove_all(s.c_str() + 5);
  sb::require_true(s == "a");
  s = "aXaXbc";
  s.replace_all("X", s.c_str() + 4);
  sb::require_true(s == "abcabcbc");
  s = "abcdabcd";
  s.replace_all(s.c_str() + 4, "xy");
  sb::require_true(s == "xyxy");
  s = "aba";
  s.replace_all("b", s.c_str());
  sb::require_true(s == "aabaa");
  sb::end_test_case();

  sb::test_case("narrow patterns compare by element value in wide strings");
  const char *key = "xy";
  const micron::istring<unicode16> immutable(u"xy");
  const micron::istring<> narrow("xy");
  sb::require_true(immutable == key && immutable == narrow && narrow == immutable);
  const micron::sstring<8, unicode32> wide_stack(U"xy");
  const micron::sstring<8> narrow_stack("xy");
  sb::require_true(wide_stack == narrow_stack && !(narrow_stack != wide_stack));
  sb::require_true(narrow_stack != micron::sstring<8, unicode16>(u"\u0178y"));
  micron::hstring<unicode32> u(U"xyaaxybbxy");
  micron::sstring<32, unicode16> v(u"xyaaxybbxy");
  sb::require(u.find(micron::string("xy"), 2), usize{ 4 });
  sb::require(micron::string("xy").find(micron::hstring<unicode16>(u"\u0178y")), micron::npos);
  u.remove(key).remove_all(key);
  v.remove(key).remove_all(key);
  sb::require_true(u.size() == 4 && v.size() == 4);
  for ( usize i = 0; i < 4; ++i ) sb::require_true(u[i] == U"aabb"[i] && v[i] == u"aabb"[i]);
  micron::rope<unicode16> r("xyaaxybbxy");
  auto reduced = r.remove(key).remove_all(key);
  sb::require(reduced.size(), usize{ 4 });
  sb::require_true(reduced[0] == u'a' && reduced[3] == u'b');
  sb::require(r.size(), usize{ 10 });
  const micron::fixed_string<16> short_key("xy", 2);
  sb::require(r.remove_all(short_key).size(), usize{ 4 });
  sb::require(r.append(short_key).size(), usize{ 12 });
  micron::slice<char> slice(key, key + 2);
  sb::require(r.append(slice, 2).size(), usize{ 12 });
  sb::require_throw([&] { (void)r.append(slice, 3); });
  sb::end_test_case();

  sb::test_case("repeat checks capacity before writing and reuses reserved storage");
  using tracked = mtest::tracking_allocator<46>;
  micron::hstring<char, true, tracked> text(1024);
  text.append("xyz", 3);
  const usize before = tracked::allocations;
  text *= 341;
  sb::require(tracked::allocations, before);
  sb::require(text.size(), usize{ 1023 });
  for ( usize i = 0; i < text.size(); ++i ) sb::require(text[i], "xyz"[i % 3]);
  sb::require(text.data()[1023], '\0');
  sb::require_throw([&] { text *= micron::npos; });
  sb::require(text.size(), usize{ 1023 });
  micron::sstring<16> stack("abc");
  sb::require_throw([&] { stack.repeat(6); });
  sb::require_throw([&] { stack *= micron::npos; });
  sb::require_true(stack == "abc");
  micron::sstring<6> tight("abc");
  sb::require_throw([&] { tight.repeat(2); });
  sb::require_true(tight == "abc");
  stack *= 5;
  sb::require_true(stack == "abcabcabcabcabc");
  sb::require(stack[15], '\0');
  micron::istring<> empty;
  sb::require_true((empty * micron::npos).empty());
  sb::end_test_case();
  return 1;
}
