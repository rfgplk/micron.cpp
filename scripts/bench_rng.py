#  Copyright (c) 2026- David Lucius Severus
#
#  Distributed under the Boost Software License, Version 1.0.
#  See accompanying file LICENSE_1_0.txt or copy at
#  http://www.boost.org/LICENSE_1_0.txt
"""Compare two builds of benches/micro/rng.cpp on a pinned Linux CPU."""
if __package__:
    from .bench_micro import main
else:
    from bench_micro import main


if __name__ == "__main__":
    main()
