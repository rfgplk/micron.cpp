#include "../../src/io/console.hpp"
#include "../../src/std.hpp"
#include "../../src/type_traits.hpp"

int
main()
{
  mc::console("is_null_pointer_v [int]: ", mc::is_null_pointer_v<int>);
  mc::console("is_null_pointer_v [nullptr]: ", mc::is_null_pointer_v<nullptr_t>);
  return 0;
}
