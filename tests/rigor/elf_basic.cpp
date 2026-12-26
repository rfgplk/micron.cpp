// elf_basic.cpp
// Smoke test for micron::dso / micron::elf::handle_t.
//
// Load the base system libz and inspect its symbols without calling into it.

#include "../../src/bsd/dynamic.hpp"
#include "../../src/bsd/elf/search.hpp"

#include "../../src/io/console.hpp"
#include "../snowball/snowball.hpp"

using sb::end_test_case;
using sb::require;
using sb::require_false;
using sb::require_throw;
using sb::require_true;
using sb::test_case;

int
main()
{
  sb::print("=== ELF LOADER BASIC ===");

  require_false(micron::elf::resolve_soname("libz.so.6").empty());

  test_case("rejects nonexistent soname");
  {
    require_throw([] { micron::dso d("this-soname-does-not-exist-12345.so"); });
  }
  end_test_case();

  test_case("loads libz.so.6 by soname");
  {
    micron::dso zlib("libz.so.6");
    require_true(zlib.valid());
  }
  end_test_case();

  test_case("resolves zlibVersion");
  {
    micron::dso zlib("libz.so.6");
    void *fn = zlib.sym("zlibVersion");
    require_true(fn != nullptr);
  }
  end_test_case();

  test_case("missing symbol returns nullptr");
  {
    micron::dso zlib("libz.so.6");
    void *fn = zlib.sym("totally-not-a-real-symbol-9999");
    require_true(fn == nullptr);
  }
  end_test_case();

  test_case("absolute path load");
  {

    auto path = micron::elf::resolve_soname("libz.so.6");
    require_false(path.empty());
    micron::dso zlib = micron::dso::from_path(path.c_str());
    require_true(zlib.valid());
  }
  end_test_case();

  test_case("a wrong-class library is refused, not silently mapped");
  {

    const char *other = sizeof(void *) == 8 ? "/usr/lib32/libz.so.6" : "/lib/libz.so.6";
    auto probe = micron::elf::__file_exists(other);
    if ( probe ) {
      require_throw([&] { (void)micron::dso::from_path(other); });
    } else {
      sb::print("no opposite-class libz on this box -- wrong-class check skipped");
    }
  }
  end_test_case();

  sb::print("=== ALL TESTS PASSED ===");
  return 1;
}
