echo "Formatting all .hpp, .cpp., .h, and .c files in src/"
find src/ \
  \( -path 'src/memory/allocation/bbmalloc' -o -path 'src/memory/allocation/wasmalloc/upstream' \) -prune -o \
  -type f \( -iname '*.hpp' -o -iname '*.cpp' -o -iname '*.h' -o -iname '*.c' \) -exec clang-format -i {} +
echo "Formatting all .hpp, .cpp., .h, and .c files in start/"
find start/ -type f  -iname '*.hpp' -o -iname '*.cpp' -o -iname '*.h' -o -iname '*.c' | xargs clang-format -i
echo "Formatting all .hpp, .cpp., .h, and .c files in tests/"
find tests/ -type f  -iname '*.hpp' -o -iname '*.cpp' -o -iname '*.h' -o -iname '*.c' | xargs clang-format -i
echo "Formatting all .hpp, .cpp., .h, and .c files in benches/"
find benches/ -type f  -iname '*.hpp' -o -iname '*.cpp' -o -iname '*.h' -o -iname '*.c' | xargs clang-format -i
