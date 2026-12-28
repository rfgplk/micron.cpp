//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt

#include "../../src/strings.hpp"
#include "../snowball/snowball.hpp"

namespace
{
namespace fmt = micron::format;
using view = micron::string_view<micron::string>;

struct capture {
  micron::string text;

  max_t
  put(char c)
  {
    text += c;
    return 1;
  }

  max_t
  put(const char *p, usize n)
  {
    text.append(p, n);
    return static_cast<max_t>(n);
  }

  max_t
  flush()
  {
    return 0;
  }
};

template<typename S>
void
check(const S &field, const micron::string &expected)
{
  sb::require_true(fmt::format("{}", field) == expected);
  sb::require_true(fmt::format_value(field) == expected);
  capture sink;
  sb::require(micron::io::format_to(sink, "{}", field), static_cast<max_t>(expected.size()));
  sb::require_true(sink.text == expected);
}
}

int
main()
{
  sb::test_case("text fields use their full length in strings and sinks");
  const usize sizes[] = { 0, 1, 71, 72, 73, 255, 256, 511, 512, 513, 4097 };
  for ( usize n : sizes ) {
    micron::string field(n, 'a');
    for ( usize i = 0; i < n; ++i ) field[i] = static_cast<char>('a' + i % 23);
    check(field, field);
    check(field.data(), field);
    check(field.c_str(), field);
    check(view(field), field);
    if ( n < 512 ) {
      check(micron::sstring<512>(field), field);
      check(micron::fixed_string<512>(field.c_str(), n), field);
    }
    const auto padded = fmt::format("{:*>90.80s}", field);
    const auto keep = micron::min(n, usize{ 80 });
    sb::require(padded.size(), usize{ 90 });
    for ( usize i = 0; i < 90; ++i ) sb::require(padded[i], i < 90 - keep ? '*' : field[i - (90 - keep)]);
    sb::require_true(fmt::format("{:.0s}", field).empty());
  }
  constexpr char literal[] = "abcdef0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef0123456789";
  check(literal, micron::string(literal));
  check(micron::rope<>(literal), micron::string(literal));
  const char *null = nullptr;
  sb::require_true(fmt::format("{}", null) == "(null)");
  sb::end_test_case();

  sb::test_case("views and nested fields preserve embedded zeros and explicit bounds");
  char bytes[111];
  for ( char &ch : bytes ) ch = 'x';
  bytes[10] = '\0';
  bytes[110] = 'z';
  view part(bytes + 1, bytes + 110);
  micron::string expected(bytes + 1, bytes + 110);
  check(part, expected);
  check(expected, expected);
  sb::require_true(fmt::format("{:.90s}", part) == expected.substr(usize{ 0 }, usize{ 90 }));
  const micron::pair<micron::string, int> item(expected, 42);
  micron::string pair_text("[");
  pair_text += expected;
  pair_text += ", 42]";
  check(item, pair_text);
  micron::vector<micron::string> items;
  items.push_back(expected);
  items.push_back(micron::string{});
  items.push_back(expected);
  micron::string joined(expected);
  joined += "::";
  joined += expected;
  sb::require_true(fmt::join(items, ":") == joined);
  sb::require_true(fmt::join(items, micron::fixed_string<32>(":", 1)) == joined);
  sb::end_test_case();

  sb::test_case("bounded writers leave bytes outside the requested span intact");
  char out[80];
  for ( usize cap = 0; cap < sizeof(out) - 1; ++cap ) {
    for ( char &c : out ) c = '!';
    const auto n = fmt::formatter<micron::string>::write(out + 1, cap, expected, {});
    sb::require(n, cap);
    sb::require(out[0], '!');
    sb::require(out[cap + 1], '!');
    for ( usize i = 0; i < cap; ++i ) sb::require(out[i + 1], expected[i]);
  }
  sb::end_test_case();
  return 1;
}
