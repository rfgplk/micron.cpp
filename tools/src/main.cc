#include <micron/linux/std.hpp>
#include <micron/std.hpp>

#include "recipe.hh"

#include "commands.hh"

int
main(int argc, char **argv)
{
  try {
    return parse_main(argc, argv);
  } catch ( ... ) {
    return 2;
  }
}
