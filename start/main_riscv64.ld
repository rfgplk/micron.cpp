/*  Copyright (c) 2026 David Lucius Severus
 *
 *  Distributed under the Boost Software License, Version 1.0.
 *  See accompanying file LICENSE_1_0.txt or copy at
 *  http://www.boost.org/LICENSE_1_0.txt
 */

/* NOTE: freestanding clang gives main ordinary cxx linkage */
/* NOTE: prefer an existing c entry then the common cxx signatures */
PROVIDE(_Z4mainiPPKc = _Z4mainiPPcS0_);
PROVIDE(_Z4mainiPPc = _Z4mainiPPKc);
PROVIDE(_Z4mainv = _Z4mainiPPc);
PROVIDE(main = _Z4mainv);
