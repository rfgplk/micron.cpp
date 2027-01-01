//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../../../types.hpp"
#include "../impl.hpp"

namespace micron
{
namespace math
{
namespace mkbits
{
namespace coeff
{
namespace log_f32_data
{

inline constexpr f32 ln2_hi = 0x1.62e000p-1f;
inline constexpr f32 ln2_lo = 0x1.0bfbe8p-15f;

// bsd system headers may define this name as a packing attribute
#pragma push_macro("__packed")
#undef __packed
// quadratic remainder coefficients for the reduced interval from minus one third to one third
inline constexpr f32 __packed[] = { -0x1.000000p-1f, 0x1.555556p-2f,  -0x1.ffff28p-3f, 0x1.9997d8p-3f,  -0x1.55913ep-3f,
                                    0x1.24e94cp-3f,  -0x1.f483fap-4f, 0x1.b98686p-4f,  -0x1.04cba2p-3f, 0x1.e7c4f8p-4f };
#pragma pop_macro("__packed")


inline constexpr f32 Lg1 = 0xaaaaaa.0p-24f;
inline constexpr f32 Lg2 = 0xccce13.0p-25f;
inline constexpr f32 Lg3 = 0x91e9eep-25f;
inline constexpr f32 Lg4 = 0xf89e26.0p-26f;

};      // namespace log_f32_data
};      // namespace coeff
};      // namespace mkbits
};      // namespace math
};      // namespace micron
