//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/strings.hpp"
#include "../snowball/snowball.hpp"
#include "../support/string_rigor.hpp"

namespace
{
namespace fmt = micron::format;
using view = micron::string_view<micron::string>;

template<class S>
concept byte_text = requires(const S &text) {
  fmt::remove_prefix(text, "abc");
  fmt::expandtabs(text);
  fmt::rsplit_to(text, "::");
};

static_assert(byte_text<micron::string> && byte_text<micron::sstring<32>> && byte_text<view>);
static_assert(!byte_text<micron::vector<char>> && !byte_text<micron::hstring<unicode16>>);
static_assert(!byte_text<micron::string_view<micron::sstring<32, unicode32>>>);

template<typename S>
void
check_parts(const S &text)
{
  const auto parts = fmt::rsplit_to(text, "::", 2);
  sb::require(parts.size(), usize{ 3 });
  sb::require_true(parts[0] == "::a::" && parts[1] == "b" && parts[2].empty());
  const auto all = fmt::rsplit_to(text, micron::sstring<8>("::"));
  sb::require(all.size(), usize{ 5 });
  sb::require_true(all[0].empty() && all[1] == "a" && all[2].empty() && all[3] == "b" && all[4].empty());
  const auto one = fmt::rsplit_to(text, "::", 0);
  sb::require_true(one.size() == 1 && one[0] == "::a::::b::");
}

void
oracle()
{
  sb::test_case("tab expansion matches a byte loop across vector tails");
  mtest::prng tab_rng(0x10ba7a13u);
  constexpr char alphabet[] = { 'x', 'y', ' ', '\r', '\n', '\t', '\0', 'z' };
  for ( usize run = 0; run < 1500; ++run ) {
    const usize n = tab_rng.next_in(256);
    const i64 width = static_cast<i64>(tab_rng.next_in(18)) - 2;
    char input[256];
    micron::string expected;
    usize col = 0;
    for ( usize i = 0; i < n; ++i ) {
      char c = input[i] = alphabet[tab_rng.next_in(8)];
      if ( c != '\t' ) {
        expected += c;
        col = (c == '\r' || c == '\n') ? 0 : col + 1;
      } else if ( width > 0 ) {
        do {
          expected += ' ';
          ++col;
        } while ( col % static_cast<usize>(width) );
      }
    }
    sb::require_true(fmt::expandtabs(view(input, n), width) == expected);
  }
  sb::end_test_case();

  sb::test_case("right split matches a backwards scalar scan including embedded zero bytes");
  mtest::prng rng(0x24ad797u);
  for ( usize run = 0; run < 3000; ++run ) {
    const usize n = rng.next_in(130);
    const usize m = 1 + rng.next_in(6);
    const i64 limit = static_cast<i64>(rng.next_in(7)) - 2;
    char data[130], sep[6];
    mtest::gen_string_with_nuls(rng, data, n, mtest::alpha::small);
    mtest::gen_string_with_nuls(rng, sep, m, mtest::alpha::small);
    if ( n >= m && (run & 1) ) micron::memcpy(sep, data + rng.next_in(n - m + 1), m);
    const auto parts = fmt::rsplit_to(view(data, n), view(sep, m), limit);
    if ( !n ) {
      sb::require_true(parts.empty());
      continue;
    }
    usize remaining = parts.size(), end = n;
    i64 count = 0;
    for ( usize i = n; i >= m && (limit < 0 || count < limit); ) {
      usize j = 0;
      while ( j < m && data[i - m + j] == sep[j] ) ++j;
      if ( j < m ) {
        --i;
        continue;
      }
      sb::require_true(remaining > 1);
      const auto &last = parts[--remaining];
      sb::require(last.size(), end - i);
      for ( usize k = i; k < end; ++k ) sb::require(last[k - i], data[k]);
      i -= m;
      end = i;
      ++count;
    }
    sb::require(remaining, usize{ 1 });
    sb::require(parts[0].size(), end);
    for ( usize i = 0; i < end; ++i ) sb::require(parts[0][i], data[i]);
  }
  sb::end_test_case();
}
}

int
main()
{
  sb::test_case("mixed character text uses logical lengths and bounded views");
  micron::string text("abc.abc");
  micron::sstring<12> stack("abc");
  micron::fixed_string<32> short_text("abc", 3);
  const char raw[] = { 'a', 'b', 'c', '!', 'x' };
  const view first(raw, 3);
  sb::require_true(fmt::starts_with(text, stack));
  sb::require_true(fmt::starts_with(first, short_text));
  sb::require_true(fmt::ends_with(text, short_text));
  sb::require_true(fmt::ends_with("abc", first));
  sb::require_true(fmt::contains(first, "bc"));
  sb::require_true(!fmt::contains(first, "c!"));
  sb::require_true(!fmt::contains(text, view(raw, usize{ 0 })));
  sb::require_true(fmt::remove_prefix("ababX", "ab") == "abX");
  sb::require_true(fmt::remove_suffix(text, first) == "abc.");
  sb::require_true(fmt::remove_prefix(text, short_text) == ".abc");
  sb::require_true(fmt::remove_prefix(first, "abcz") == "abc");
  sb::require_true(fmt::remove_suffix(first, "") == "abc");
  sb::require_true(fmt::remove_suffix(first, stack).empty());
  sb::require_true(text == "abc.abc");
  sb::end_test_case();

  sb::test_case("tab stops reset at carriage return and newline");
  sb::require_true(fmt::expandtabs("a\tb") == "a       b");
  sb::require_true(fmt::expandtabs("1234\t\tZ\rX\tY\n\t", 4) == "1234        Z\rX   Y\n    ");
  sb::require_true(fmt::expandtabs("a\tb", 0) == "ab");
  sb::require_true(fmt::expandtabs("a\tb", -3) == "ab");
  const auto expanded = fmt::expandtabs(view("x\0\ty!", 4), 4);
  sb::require_true(expanded.size() == 5 && expanded[1] == 0 && expanded[2] == ' ' && expanded[3] == ' ' && expanded[4] == 'y');
  sb::end_test_case();

  sb::test_case("explicit nonempty separators split from the right");
  check_parts("::a::::b::");
  check_parts(micron::string("::a::::b::"));
  check_parts(micron::istring<>("::a::::b::"));
  check_parts(micron::rope<>("::a::::b::"));
  check_parts(micron::sstring<16>("::a::::b::"));
  check_parts(micron::fixed_string<32>("::a::::b::", 10));
  check_parts(view("::a::::b::!", 10));
  const auto overlap = fmt::rsplit_to("ababa", "aba");
  sb::require_true(overlap.size() == 2 && overlap[0] == "ab" && overlap[1].empty());
  const auto nohit = fmt::rsplit_to(text, "abcd");
  sb::require_true(nohit.size() == 1 && nohit[0] == text);
  sb::require_true(fmt::rsplit_to("", "abc").empty());
  sb::require_throw([&] { (void)fmt::rsplit_to(text, ""); });
  const auto original = fmt::rsplit_to(text, '.', 1);
  sb::require_true(original.size() == 2 && original[0] == "abc" && original[1] == "abc");
  const auto nul = fmt::rsplit_to(text, 0);
  sb::require_true(nul.size() == 1 && nul[0] == text);
  sb::require_true(fmt::join(original, view("::!", 2)) == "abc::abc");
  sb::end_test_case();
  oracle();
  return 1;
}
