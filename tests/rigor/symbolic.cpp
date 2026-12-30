//  Copyright (c) 2026- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#include <micron/math/symbolic.hpp>
#include <snowball/snowball.hpp>

namespace sym = micron::math::symbolic;

namespace
{

sym::node_id
ok(sym::result value)
{
  sb::require(value.code, sym::error::none);
  sb::require_true(static_cast<bool>(value));
  return value.id;
}

void
require_kind(const sym::arena &owner, sym::node_id id, sym::kind expected)
{
  const auto *node = owner.get(id);
  sb::require_true(node && node->type == expected);
}

void
require_fraction(const sym::arena &owner, sym::node_id id, i64 numerator, i64 denominator)
{
  const auto *q = owner.coefficient(id);
  sb::require_true(q && *q == micron::math::make_rational(numerator, denominator).value);
}

void
require_integer(const sym::arena &owner, sym::node_id id, i64 expected)
{
  const auto *q = owner.coefficient(id);
  sb::require_true(q && q->is_integer() && q->numerator() == expected);
}

struct tracked_term {
  static inline usize live = 0;
  tracked_term() { ++live; }
  ~tracked_term() { --live; }
};

struct output {
  char bytes[4096]{};
  usize length = 0;
  usize capacity = 4096;

  bool
  operator()(const char *source, usize count)
  {
    if ( count > capacity - length ) return false;
    for ( usize i = 0; i < count; ++i ) bytes[length++] = source[i];
    return true;
  }

  template<usize N>
  bool
  equal(const char (&text)[N]) const
  {
    if ( length != N - 1 ) return false;
    for ( usize i = 0; i < length; ++i )
      if ( bytes[i] != text[i] ) return false;
    return true;
  }
};

}      // namespace

int
main()
{
  sb::test_case("symbolic scratch constructs and destroys only live terms");
  {
    sym::__impl::buffer<tracked_term> terms;
    sb::require_true(!terms.initialize(usize(__PTRDIFF_MAX__) + 1));
    sb::require_true(terms.initialize(4) && terms.try_resize(4));
    sb::require_true(terms.try_resize(4) && tracked_term::live == 4);
    sb::require_true(terms.try_resize(1) && tracked_term::live == 1);
    sb::require_true(!terms.try_resize(5) && terms.size() == 1 && tracked_term::live == 1);
    sb::require_true(terms.try_resize(0) && tracked_term::live == 0);
    sb::require_true(terms.try_resize(2) && tracked_term::live == 2);
  }
  sb::require_true(tracked_term::live == 0);
  sb::end_test_case();

  sb::test_case("invalid names and nodes never reach the output sink");
  {
    sym::arena owner;
    sb::require(owner.symbol("").code, sym::error::invalid_symbol);
    sb::require(owner.symbol(sym::text_view{ nullptr, 1 }).code, sym::error::invalid_symbol);
    sb::require_true(!owner.symbol_name(ok(owner.integer(7))).data);
    output text;
    sb::require(owner.write_csexp(sym::invalid_node, text), sym::error::invalid_node);
    sb::require_true(text.equal(""));
    sb::require(owner.write_csexp(ok(owner.symbol("7")), text), sym::error::none);
    sb::require_true(text.equal("(sym.symbol \"7\")"));
  }
  sb::end_test_case();

  sb::test_case("immutable DAG interning stable views and independent owned clones");
  {
    sym::arena owner;
    const auto x = ok(owner.symbol("x", sym::assumptions::real));
    const auto y = ok(owner.symbol("y"));
    const auto *view = owner.get(x);
    const auto name = owner.symbol_name(x);
    sb::require(ok(owner.symbol("x", sym::assumptions::real)), x);
    sb::require(owner.symbol("x", sym::assumptions::positive).code, sym::error::assumption_conflict);
    sb::require(ok(owner.add(x, y)), ok(owner.add(y, x)));
    const auto square = ok(owner.multiply(x, x));
    require_kind(owner, square, sym::kind::power);
    const auto *power = owner.get(square);
    sb::require_true(power && power->exponent == 2);
    for ( i64 i = 0; i < 512; ++i ) ok(owner.integer(i));
    sb::require_true(view == owner.get(x));
    sb::require(name.data[0], 'x');
    sym::expression original(micron::move(owner), square), copied;
    sb::require(original.clone_to(copied), sym::error::none);
    sb::require_true(copied.valid());
    sb::require(copied.root(), original.root());
    sb::require_true(copied.owner().get(copied.root()) != original.owner().get(original.root()));
    output text;
    sb::require(copied.write_csexp(text), sym::error::none);
    sb::require_true(text.equal("(math.pow x 2)"));
  }
  sb::end_test_case();

  sb::test_case("simplifications require their mathematical assumptions");
  {
    sym::arena owner;
    const auto x = ok(owner.symbol("x", sym::assumptions::real));
    const auto z = ok(owner.symbol("z"));
    const auto positive = ok(owner.symbol("p", sym::assumptions::positive));
    require_kind(owner, ok(owner.divide(x, x)), sym::kind::divide);
    require_integer(owner, ok(owner.divide(positive, positive)), 1);
    const auto root = ok(owner.function(sym::kind::sqrt, ok(owner.power(x, 2))));
    require_kind(owner, root, sym::kind::abs);
    require_kind(owner, ok(owner.function(sym::kind::sqrt, ok(owner.power(z, 2)))), sym::kind::sqrt);
    sb::require(ok(owner.function(sym::kind::exp, ok(owner.function(sym::kind::log, positive)))), positive);
    sb::require(ok(owner.function(sym::kind::log, ok(owner.function(sym::kind::exp, x)))), x);
    require_kind(owner, ok(owner.function(sym::kind::log, ok(owner.function(sym::kind::exp, z)))), sym::kind::log);
    sb::require(owner.function(sym::kind::log, ok(owner.integer(0))).code, sym::error::domain);
    sb::require(owner.function(sym::kind::sqrt, ok(owner.integer(-1))).code, sym::error::domain);
    sb::require(owner.divide(x, ok(owner.integer(0))).code, sym::error::domain);
    sb::require(owner.substitute(positive, positive, ok(owner.integer(0))).code, sym::error::assumption_conflict);
  }
  sb::end_test_case();

  sb::test_case("exact derivative product quotient chain and polynomial antiderivative");
  {
    sym::arena owner;
    const auto x = ok(owner.symbol("x", sym::assumptions::real));
    const auto cube = ok(owner.power(x, 3));
    const auto polynomial = ok(owner.add(cube, ok(owner.multiply(ok(owner.integer(4)), x))));
    const auto derivative = ok(owner.differentiate(polynomial, x));
    for ( i64 value = -10; value <= 10; ++value ) {
      const auto evaluated = ok(owner.substitute(derivative, x, ok(owner.integer(value))));
      require_integer(owner, evaluated, 3 * value * value + 4);
    }
    const auto affine_square = ok(owner.power(ok(owner.add(x, ok(owner.integer(1)))), 2));
    const auto primitive = ok(owner.integrate(affine_square, x));
    const auto recovered = ok(owner.differentiate(primitive, x));
    for ( i64 value = -4; value <= 4; ++value )
      require_integer(owner, ok(owner.substitute(recovered, x, ok(owner.integer(value)))), (value + 1) * (value + 1));
    const auto quotient = ok(owner.divide(cube, ok(owner.add(x, ok(owner.integer(1))))));
    const auto quotient_derivative = ok(owner.differentiate(quotient, x));
    const auto actual = ok(owner.substitute(quotient_derivative, x, ok(owner.integer(2))));
    require_fraction(owner, actual, 28, 9);
    const auto sine = ok(owner.function(sym::kind::sin, ok(owner.power(x, 2))));
    const auto chained = ok(owner.differentiate(sine, x));
    require_integer(owner, ok(owner.substitute(chained, x, ok(owner.integer(0)))), 0);
  }
  sb::end_test_case();

  sb::test_case("affine antiderivatives and repeated parts retain exact coefficients and the original real domain");
  {
    sym::arena owner;
    const auto x = ok(owner.symbol("x", sym::assumptions::real)), y = ok(owner.symbol("y"));
    const auto zero = ok(owner.integer(0)), one = ok(owner.integer(1)), two = ok(owner.integer(2));
    const auto argument = ok(owner.add(ok(owner.multiply(x, two)), one));
    const auto at = [&](sym::node_id term, i64 point) { return ok(owner.substitute(term, x, ok(owner.integer(point)))); };
    const auto primitive = [&](sym::node_id term) {
      const auto root = ok(owner.integrate(term, x));
      const auto *node = owner.get(root);
      sb::require_true(node && node->type != sym::kind::integral);
      return root;
    };
    const auto sine = ok(owner.function(sym::kind::sin, x));
    const auto cosine = ok(owner.function(sym::kind::cos, x));
    const auto exponential = ok(owner.function(sym::kind::exp, x));
    require_integer(owner, at(primitive(sine), 0), -1);
    sb::require(primitive(cosine), sine);
    sb::require(primitive(exponential), exponential);
    const auto logarithm = primitive(ok(owner.function(sym::kind::log, argument)));
    const auto radical = primitive(ok(owner.function(sym::kind::sqrt, argument)));
    const auto magnitude = primitive(ok(owner.function(sym::kind::abs, argument)));
    require_fraction(owner, at(logarithm, 0), -1, 2);
    require_fraction(owner, at(radical, 0), 1, 3);
    require_fraction(owner, at(magnitude, -1), -1, 4);
    sb::require(owner.substitute(logarithm, x, ok(owner.integer(-1))).code, sym::error::domain);
    sb::require(owner.substitute(radical, x, ok(owner.integer(-1))).code, sym::error::domain);
    const auto reciprocal = primitive(ok(owner.divide(two, argument)));
    require_integer(owner, at(reciprocal, -1), 0);
    require_integer(owner, at(ok(owner.differentiate(reciprocal, x)), -1), -2);
    const auto inverse_cube = primitive(ok(owner.power(argument, -3)));
    require_fraction(owner, at(inverse_cube, 1), -1, 36);
    require_kind(owner, ok(owner.integrate(ok(owner.power(y, -1)), y)), sym::kind::integral);
    const auto combination = primitive(ok(owner.add(ok(owner.multiply(sine, y)), ok(owner.divide(cosine, two)))));
    require_integer(owner, ok(owner.substitute(at(combination, 0), y, two)), -2);

    // Independent expansion around a zero of a*x+b. For P(x) = x^3+3x+2,
    // a primitive at that point is determined by the four derivatives of P.
    const auto cube = ok(owner.power(x, 3));
    const auto p = ok(owner.add(ok(owner.add(cube, ok(owner.multiply(ok(owner.integer(3)), x)))), two));
    u32 seed = 0x7f191b62;
    for ( usize trial = 0; trial < 72; ++trial ) {
      seed = seed * 1664525u + 1013904223u;
      const i64 t = i64(seed % 15) - 7;
      const i64 a = (seed & 0x80 ? -1 : 1) * (1 + i64((seed >> 8) % 5));
      const auto line = ok(owner.add(ok(owner.multiply(ok(owner.integer(a)), x)), ok(owner.integer(-a * t))));
      const auto phase = trial % 3 == 0 ? sym::kind::exp : trial % 3 == 1 ? sym::kind::sin : sym::kind::cos;
      const auto f = ok(owner.multiply(p, ok(owner.function(phase, line))));
      const auto integrated = primitive(f);
      const auto value = at(integrated, t);
      const auto pa = (t * t * t + 3 * t + 2) * a * a * a, pb = (3 * t * t + 3) * a * a, pc = 6 * t * a;
      const auto expected = phase == sym::kind::exp ? pa - pb + pc - 6 : phase == sym::kind::sin ? -pa + pc : pb - 6;
      require_fraction(owner, value, expected, a * a * a * a);
      sb::require(at(ok(owner.differentiate(integrated, x)), t), at(f, t));
    }
    sb::require(primitive(zero), zero);
  }
  sb::end_test_case();

  sb::test_case("Taylor polynomials keep exact shifted coefficients and refuse invalid centers and budgets");
  {
    sym::arena owner;
    const auto x = ok(owner.symbol("x"));
    const auto zero = ok(owner.integer(0)), one = ok(owner.integer(1)), two = ok(owner.integer(2));
    const auto exponential = ok(owner.function(sym::kind::exp, x));
    const auto logarithm = ok(owner.function(sym::kind::log, x));
    const auto sine = ok(owner.function(sym::kind::sin, x));
    const auto exact = [&](sym::node_id expression, sym::node_id center, u32 degree, sym::node_id point, i64 n, i64 d) {
      const auto expansion = ok(owner.taylor(expression, x, center, degree));
      require_fraction(owner, ok(owner.substitute(expansion, x, point)), n, d);
    };
    exact(exponential, zero, 0, two, 1, 1);
    exact(exponential, zero, 6, one, 1957, 720);
    exact(sine, zero, 5, one, 101, 120);
    exact(logarithm, one, 4, two, 7, 12);
    const auto half = ok(owner.constant(micron::math::make_rational(1, 2).value));
    exact(ok(owner.power(x, 2)), half, 1, two, 7, 4);
    exact(ok(owner.power(x, 2)), half, 8, two, 4, 1);
    sb::require(owner.taylor(logarithm, x, zero, 4).code, sym::error::domain);
    sb::require(owner.taylor(exponential, x, x, 4).code, sym::error::domain);
    sb::require(owner.taylor(exponential, one, zero, 1).code, sym::error::invalid_variable);
    sb::require(owner.taylor(exponential, x, zero, 257).code, sym::error::polynomial_limit);
    const auto positive = ok(owner.symbol("positive", sym::assumptions::positive));
    sb::require(owner.taylor(positive, positive, zero, 1).code, sym::error::assumption_conflict);
    sym::arena limited({ .max_rewrites = 5 });
    const auto t = ok(limited.symbol("t"));
    sb::require(limited.taylor(ok(limited.function(sym::kind::exp, t)), t, ok(limited.integer(0)), 4).code, sym::error::rewrite_limit);
  }
  sb::end_test_case();

  sb::test_case("exact limits cancel only established common zeros and finite ratios at infinity");
  {
    sym::arena owner;
    const auto x = ok(owner.symbol("x"));
    const auto zero = ok(owner.integer(0)), one = ok(owner.integer(1)), two = ok(owner.integer(2));
    const auto square = ok(owner.power(x, 2));
    const auto sine = ok(owner.function(sym::kind::sin, x)), cosine = ok(owner.function(sym::kind::cos, x));
    const auto quotient = [&](sym::node_id top, sym::node_id bottom) { return ok(owner.divide(top, bottom)); };
    require_integer(owner, ok(owner.limit(quotient(sine, x), x, zero)), 1);
    require_integer(owner, ok(owner.limit(quotient(ok(owner.subtract(square, one)), ok(owner.subtract(x, one))), x, one)), 2);
    const auto half = ok(owner.limit(quotient(ok(owner.subtract(one, cosine)), square), x, zero));
    require_fraction(owner, half, 1, 2);
    const auto difference = ok(owner.subtract(x, sine));
    const auto sixth = ok(owner.limit(quotient(difference, ok(owner.power(x, 3))), x, zero));
    require_fraction(owner, sixth, 1, 6);
    sb::require(owner.limit(quotient(x, square), x, zero).code, sym::error::domain);
    sb::require(owner.limit(quotient(one, x), x, zero).code, sym::error::domain);
    sb::require(owner.limit(quotient(ok(owner.function(sym::kind::abs, x)), x), x, zero).code, sym::error::domain);
    sb::require(owner.limit(quotient(ok(owner.function(sym::kind::sqrt, x)), x), x, zero).code, sym::error::domain);
    const auto cancelled = ok(owner.subtract(square, square));
    sb::require(owner.limit(quotient(x, cancelled), x, zero).code, sym::error::domain);
    const auto numerator = ok(owner.add(cancelled, x));
    require_integer(owner, ok(owner.limit_at_infinity(quotient(numerator, square), x)), 0);
    const auto ratio = ok(owner.limit_at_infinity(quotient(numerator, ok(owner.multiply(two, x))), x));
    sb::require(ratio, half);
    sb::require(owner.limit_at_infinity(quotient(two, cancelled), x).code, sym::error::domain);
    sb::require(owner.limit_at_infinity(quotient(square, x), x).code, sym::error::domain);
    sb::require(owner.limit_at_infinity(sine, x).code, sym::error::domain);
    sym::arena bounded({ .max_polynomial_degree = 1 });
    const auto t = ok(bounded.symbol("t"));
    const auto t2 = ok(bounded.power(t, 2));
    sb::require(bounded.limit(ok(bounded.divide(t2, t2)), t, ok(bounded.integer(0))).code, sym::error::polynomial_limit);
  }
  sb::end_test_case();

  sb::test_case("unsupported calculus is explicit and formatting is bounded");
  {
    sym::arena owner;
    const auto x = ok(owner.symbol("x", sym::assumptions::real));
    const auto absolute = ok(owner.function(sym::kind::abs, x));
    require_kind(owner, ok(owner.differentiate(absolute, x)), sym::kind::derivative);
    const auto sine = ok(owner.function(sym::kind::sin, ok(owner.power(x, 2))));
    const auto integral = ok(owner.integrate(sine, x));
    require_kind(owner, integral, sym::kind::integral);
    sb::require(ok(owner.differentiate(integral, x)), sine);
    output text;
    sb::require(owner.write_csexp(integral, text), sym::error::none);
    sb::require_true(text.equal("(sym.integral (math.sin (math.pow x 2)) x)"));
    output short_output;
    short_output.capacity = 3;
    sb::require(owner.write_csexp(integral, short_output), sym::error::output_limit);
    const auto escaped = ok(owner.symbol("a b\"c"));
    output escaped_output;
    sb::require(owner.write_csexp(escaped, escaped_output), sym::error::none);
    sb::require_true(escaped_output.equal("(sym.symbol \"a b\\\"c\")"));
    sb::require(owner.differentiate(x, ok(owner.integer(2))).code, sym::error::invalid_variable);
    sb::require(owner.add(x, sym::invalid_node).code, sym::error::invalid_node);
  }
  sb::end_test_case();

  sb::test_case("node depth symbol text polynomial and rewrite budgets reject work");
  {
    sym::limits configuration;
    configuration.max_nodes = 2;
    sym::arena tiny(configuration);
    const auto x = ok(tiny.symbol("x"));
    const auto one = ok(tiny.integer(1));
    sb::require(tiny.add(x, one).code, sym::error::node_limit);
    sb::require(ok(tiny.integer(1)), one);
    sb::require_true(tiny.get(x) != nullptr);
    sym::arena constants(configuration);
    const auto zero = ok(constants.integer(0));
    ok(constants.integer(1));
    sb::require(ok(constants.integer(0)), zero);
    configuration.max_nodes = 128;
    configuration.max_depth = 3;
    sym::arena shallow(configuration);
    const auto sx = ok(shallow.symbol("x"));
    const auto first = ok(shallow.function(sym::kind::sin, sx));
    const auto second = ok(shallow.function(sym::kind::sin, first));
    sb::require(shallow.function(sym::kind::sin, second).code, sym::error::depth_limit);
    configuration.max_depth = 32;
    configuration.max_rewrites = 1;
    sym::arena bounded(configuration);
    const auto bx = ok(bounded.symbol("x"));
    const auto square = ok(bounded.power(bx, 2));
    sb::require(bounded.differentiate(square, bx).code, sym::error::rewrite_limit);
    configuration.max_rewrites = 1000;
    configuration.max_polynomial_degree = 3;
    sym::arena polynomial(configuration);
    const auto px = ok(polynomial.symbol("x"));
    sb::require(polynomial.integrate(ok(polynomial.power(px, 4)), px).code, sym::error::polynomial_limit);
    configuration.max_symbols = 1;
    configuration.max_text_bytes = 2;
    sym::arena symbols(configuration);
    ok(symbols.symbol("xx"));
    sb::require(symbols.symbol("yy").code, sym::error::text_limit);
    sym::arena texts(configuration);
    sb::require(texts.symbol("xxx").code, sym::error::text_limit);
    configuration.max_text_bytes = 128;
    sym::arena symbol_count(configuration);
    ok(symbol_count.symbol("x"));
    sb::require(symbol_count.symbol("y").code, sym::error::symbol_limit);
    configuration.max_depth = 513;
    sym::arena invalid(configuration);
    sb::require(invalid.status(), sym::error::invalid_limits);
  }
  sb::end_test_case();
  return 1;
}
