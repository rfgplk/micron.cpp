//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../except.hpp"
#include "../type_traits.hpp"

#include "../algorithm/memory.hpp"
#include "../concepts.hpp"
#include "../memory/memory.hpp"
#include "../pointer.hpp"
#include "../span.hpp"

#include "../memory_block.hpp"

#include "../simd/bitwise.hpp"
#include "../simd/intrin.hpp"
#include "../simd/strings.hpp"

#include "__compact.hpp"
#include "unitypes.hpp"

namespace micron
{
namespace __impl
{
template<typename T>
inline void
__repeat_string(T *data, usize filled, usize total)
{
  while ( filled < total ) {
    const usize n = micron::min(filled, total - filled);
    micron::memcpy(data + filled, data, n);
    filled += n;
  }
  data[total] = T{};
}

}

// string on the stack, inplace (sstring means stackstring), interally SIMD dispatched
template<usize N, is_scalar_literal T = schar, bool Sf = true>
struct alignas(N * sizeof(T) >= 32   ? 32
               : N * sizeof(T) >= 16 ? 16
                                     : (alignof(T) > alignof(usize) ? alignof(T) : alignof(usize))) sstring {
  using category_type = string_tag;
  using contiguous_tag = void;
  using mutability_type = mutable_tag;
  using memory_type = stack_tag;
  typedef T value_type;
  typedef T *iterator;
  typedef const T *const_iterator;
  typedef T *pointer;
  typedef const T *const_pointer;
  typedef usize size_type;
  typedef T &reference;
  typedef const T &const_reference;

  T memory[N];
  size_type length;

private:
  inline size_type
  __rfind_substr(const T *needle, size_type needle_len, size_type pos = npos) const noexcept
  {
    if ( needle_len == 0 ) return micron::min(pos, length);
    if ( needle_len > length ) return npos;
    const size_type end = micron::min(pos, length - needle_len) + needle_len;
    const size_type found = micron::simd::find_last_substr_elem(memory, end, needle, needle_len);
    return found == end ? npos : found;
  }

  inline sstring &
  __replace_impl(size_type pos, size_type cnt, const T *with, size_type with_len)
  {
    if constexpr ( Sf ) {
      if ( with_len > (N - 1) - (length - cnt) ) exc<except::library_error>("micron::sstring replace() result exceeds capacity");
    }
    const size_type tail = length - pos - cnt;
    if ( with_len <= cnt ) {
      if ( with_len ) micron::memmove(memory + pos, with, with_len);
      if ( with_len < cnt ) {
        micron::memmove(memory + pos + with_len, memory + pos + cnt, tail);
        micron::typeset<T>(memory + pos + with_len + tail, T{}, cnt - with_len);
      }
    } else {
      micron::memmove(memory + pos + with_len, memory + pos + cnt, tail);
      if ( with >= memory && with < memory + length ) {
        // NOTE: an aliased source can straddle the start of the shifted tail
        const auto first = static_cast<size_type>(with - memory);
        const auto left = first < pos + cnt ? micron::min(with_len, pos + cnt - first) : 0;
        if ( left ) micron::memmove(memory + pos, with, left);
        if ( left < with_len ) micron::memmove(memory + pos + left, with + left + (with_len - cnt), with_len - left);
      } else {
        micron::memcpy(memory + pos, with, with_len);
      }
    }
    length = length - cnt + with_len;
    __nul_term();
    return *this;
  }

  inline sstring &
  __replace_ranges(const T *needle, size_type n, const T *with, size_type k)
  {
    if ( k <= n ) return __impl::__compact_string(*this, needle, n, with, k);
    size_type pos = 0;
    while ( (pos = find_substr(needle, n, pos)) != npos ) {
      __replace_impl(pos, n, with, k);
      pos += k;
    }
    return *this;
  }

  [[gnu::noinline]] sstring &
  __replace_from_self(const T *needle, size_type n, const T *with, size_type k)
  {
    sstring copy(*this);
    if ( needle >= memory && needle < memory + length ) needle = copy.memory + (needle - memory);
    if ( with >= memory && with < memory + length ) with = copy.memory + (with - memory);
    return __replace_ranges(needle, n, with, k);
  }

  inline sstring &
  __replace_all(const T *needle, size_type n, const T *with, size_type k)
  {
    if ( !n ) return *this;
    if ( (k && with >= memory && with < memory + length) || (k > n && needle >= memory && needle < memory + length) )
      return __replace_from_self(needle, n, with, k);
    return __replace_ranges(needle, n, with, k);
  }

  inline __attribute__((always_inline)) bool
  __null_check(const void *ptr) const noexcept
  {
    return (ptr == nullptr);
  }

  inline __attribute__((always_inline)) bool
  __index_check(size_type n) const noexcept
  {
    return (n >= length);
  }

  inline __attribute__((always_inline)) bool
  __size_check(size_type cnt) const noexcept
  {
    return (cnt > (N - 1) - length);
  }

  inline __attribute__((always_inline)) bool
  __range_pos_cnt(size_type pos, size_type cnt) const noexcept
  {
    return (pos > length or cnt > length or (pos + cnt) > length);
  }

  inline __attribute__((always_inline)) bool
  __mul_size_check(size_type cnt, size_type unit) const noexcept
  {
    if ( unit == 0 ) return false;
    const size_type room = (N - 1) - length;      // never underflows: length < N
    return (cnt > room / unit);
  }

  inline __attribute__((always_inline)) bool
  __capacity_exceed(size_type n) const noexcept
  {
    return (n > N);
  }

  inline __attribute__((always_inline)) bool
  __iterator_check(const T *itr) const noexcept
  {
    return (itr < &memory[0] or itr > &memory[length]);
  }

  inline __attribute__((always_inline)) bool
  __erase_ind_check(size_type ind, size_type cnt) const noexcept
  {
    return (ind >= length or cnt > (length - ind));
  }

  inline __attribute__((always_inline)) bool
  __erase_iter_check(const T *itr, size_type cnt) const noexcept
  {
    return (itr < &memory[0] or itr > &memory[length] or static_cast<max_t>(cnt) > (&memory[length] - itr));
  }

  inline __attribute__((always_inline)) bool
  __iter_substr_check(const T *start, const T *end_) const noexcept
  {
    return (start < &memory[0] or end_ > &memory[length] or start > end_);
  }

  inline __attribute__((always_inline)) bool
  __at_iter_check(const T *itr) const noexcept
  {
    return __iterator_check(itr);
  }

  inline __attribute__((always_inline)) bool
  __insert_ind_check(size_type ind, size_type cnt) const noexcept
  {
    return (ind > length or cnt > (N - 1) - length);
  }

  inline __attribute__((always_inline)) bool
  __insert_iter_check(const T *itr, size_type required) const noexcept
  {
    return (itr < &memory[0] or itr > &memory[length] or required > (N - 1) - length);
  }

  template<auto Fn, typename E, typename... Args>
  inline __attribute__((always_inline)) void
  __safety_check(const char *msg, Args &&...args) const
  {
    if constexpr ( Sf == true ) {
      if ( (this->*Fn)(micron::forward<Args>(args)...) ) {
        exc<E>(msg);
      }
    }
  }

  inline __attribute__((always_inline)) int
  __lexcmp(const T *a, size_type alen, const T *b, size_type blen) const noexcept
  {
    if constexpr ( sizeof(T) != 1 ) return micron::simd::lexcmp_elem<T>(a, alen, b, blen);      // byte memcmp mis-orders wide elems
    const size_type common = alen < blen ? alen : blen;
    if ( common ) {
      const i64 d = micron::memcmp<byte>(reinterpret_cast<const byte *>(a), reinterpret_cast<const byte *>(b), common);
      if ( d != 0 ) return d < 0 ? -1 : 1;
    }
    if ( alen < blen ) return -1;
    if ( alen > blen ) return 1;
    return 0;
  }

  struct __bspan {
    const byte *p;
    usize n;
  };

  template<has_cstr S>
  static inline __bspan
  __as_key(const S &s) noexcept
  {
    return { reinterpret_cast<const byte *>(s.c_str()), s.size() * sizeof(typename S::value_type) };
  }

  static inline __bspan
  __as_key(const char *s) noexcept
  {
    return { reinterpret_cast<const byte *>(s), micron::strlen(s) };
  }

  template<size_type M>
  static inline __bspan
  __as_key(const T (&s)[M]) noexcept
  {
    return { reinterpret_cast<const byte *>(&s[0]), (M - 1) * sizeof(T) };
  }

  [[gnu::always_inline]] static inline size_type
  __simd_find_byte(const T *p, size_type len, T ch) noexcept
  {
    if ( len == 0 ) return npos;
    if constexpr ( sizeof(T) == 1 ) {
#if defined(__micron_x86_avx2) && !defined(__micron_simd_generic)
      const size_type i = micron::simd::find_first_set_256(p, len, static_cast<char>(ch));
#else
      const size_type i = micron::simd::find_first_set_128(p, len, static_cast<char>(ch));
#endif
      return i == len ? npos : i;
    } else {
      const size_type i = micron::simd::find_first_elem<T>(p, len, ch);
      return i == len ? npos : i;
    }
  }

  [[gnu::always_inline]] static inline size_type
  __simd_rfind_byte(const T *p, size_type len, T ch) noexcept
  {
    if ( len == 0 ) return npos;
    if constexpr ( sizeof(T) == 1 ) {
#if defined(__micron_x86_avx2) && !defined(__micron_simd_generic)
      auto *r = micron::simd::memrchr256(reinterpret_cast<const byte *>(p), static_cast<u8>(ch), len);
#else
      auto *r = micron::simd::memrchr128(reinterpret_cast<const byte *>(p), static_cast<u8>(ch), len);
#endif
      return r == nullptr ? npos : static_cast<size_type>(reinterpret_cast<const T *>(r) - p);
    } else {
      const size_type i = micron::simd::find_last_elem<T>(p, len, ch);
      return i == len ? npos : i;
    }
  }

  template<size_type K>
  [[gnu::always_inline]] static inline size_type
  __simd_find_first_of_small(const T *p, size_type len, const T *chars, size_type pos) noexcept
  {
    static_assert(K >= 1 && K <= 8);
    const size_type r = micron::simd::find_first_of_elem(p, len, chars, K, pos);
    return r == len ? npos : r;
  }

  // simd routines
  template<size_type K>
  [[gnu::always_inline]] static inline size_type
  __simd_rfind_first_of_small(const T *p, size_type end, const T *chars) noexcept
  {
    static_assert(K >= 1 && K <= 8);
    const size_type r = micron::simd::find_last_of_elem(p, end, chars, K);
    return r == end ? npos : r;
  }

  [[gnu::always_inline]] static inline size_type
  __count_units(const T *p, size_type len, T ch) noexcept
  {
    if constexpr ( sizeof(T) != 1 ) return micron::simd::count_elem(p, len, ch);
#if defined(__micron_simd_generic)
    // NOTE: a word level zero test can flag adjacent bytes through a borrow
    return micron::simd::count_elem(p, len, ch);
#elif defined(__micron_x86_avx2)
    return micron::simd::count_set_256(p, len, static_cast<char>(ch));
#else
    return micron::simd::count_set_128(p, len, static_cast<char>(ch));
#endif
  }

  [[gnu::always_inline]] static inline size_type
  __simd_count_substr(const T *hay, size_type hlen, const T *needle, size_type nlen) noexcept
  {
    if ( nlen == 0 || nlen > hlen ) return 0;
    if constexpr ( sizeof(T) != 1 ) {
      size_type cnt = 0, p = 0;
      while ( p + nlen <= hlen ) {
        const size_type f = micron::simd::find_substr_elem<T>(hay + p, hlen - p, needle, nlen);
        if ( f == hlen - p ) break;
        ++cnt;
        p += f + nlen;      // non-overlapping
      }
      return cnt;
    }
    if ( nlen == 1 ) return __count_units(hay, hlen, needle[0]);
    size_type n = 0, pos = 0;
    const size_type limit = hlen - nlen + 1;
#if defined(__micron_scan_lanes) && !defined(__micron_simd_generic) && !defined(MICRON_NO_SIMD)
    if constexpr ( sizeof(T) == 1 ) {
      using mask_type = micron::simd::__lane_bits_t;
      constexpr usize width = micron::simd::__lane_elems<T>;
      constexpr usize step = sizeof(mask_type) == 8 ? 4 : 1;
      const auto first = micron::simd::__lane_bcast(needle[0]);
      const auto last = micron::simd::__lane_bcast(needle[nlen - 1]);
      while ( pos < limit && limit - pos >= width ) {
        const size_type start = pos;
        pos += width;
        auto hits = micron::simd::__lane_bits(micron::simd::__lane_cmpeq<T>(micron::simd::__lane_load(hay + start), first));
        if ( !hits ) continue;
        hits &= micron::simd::__lane_bits(micron::simd::__lane_cmpeq<T>(micron::simd::__lane_load(hay + start + nlen - 1), last));
        while ( hits ) {
          const size_type offset = micron::simd::__lane_lowest<T>(hits);
          const size_type candidate = start + offset;
          size_type skip = 1;
          if ( nlen == 2
               || micron::memcmp<byte>(reinterpret_cast<const byte *>(hay + candidate + 1), reinterpret_cast<const byte *>(needle + 1),
                                       nlen - 2)
                      == 0 ) {
            ++n;
            skip = nlen;
          }
          if ( offset + skip >= width ) {
            pos = candidate + skip;
            break;
          }
          hits &= ~mask_type{ 0 } << ((offset + skip) * step);
        }
      }
    }
#endif
    while ( pos < limit ) {
      bool match = true;
      for ( size_type j = 0; j < nlen; ++j )
        if ( hay[pos + j] != needle[j] ) {
          match = false;
          break;
        }
      if ( match ) {
        ++n;
        pos += nlen;
      } else {
        ++pos;
      }
    }
    return n;
  }

  [[gnu::always_inline]] static inline void
  __build_charset_bitmap(byte (&bm)[32], const T *chars, size_type k) noexcept
  {
    for ( int i = 0; i < 32; ++i ) bm[i] = 0;
    for ( size_type j = 0; j < k; ++j ) {
      u8 c = static_cast<u8>(chars[j]);
      bm[c >> 3] |= static_cast<byte>(1u << (c & 7));
    }
  }

  [[gnu::always_inline]] static inline bool
  __charset_test(const byte (&bm)[32], u8 c) noexcept
  {
    return (bm[c >> 3] & static_cast<byte>(1u << (c & 7))) != 0;
  }

  template<bool Reverse, bool Negate>
  inline size_type
  __find_in_set(const T *chars, size_type k, size_type pos) const noexcept
  {
    if ( !length || (!Reverse && pos >= length) ) return npos;
    const size_type end = Reverse && pos < length ? pos + 1 : length;
    if ( !k ) return Negate ? (Reverse ? end - 1 : pos) : npos;
    if constexpr ( !Negate ) {
      if ( k == 1 ) {
        if constexpr ( Reverse ) return __simd_rfind_byte(memory, end, chars[0]);
        const size_type r = __simd_find_byte(memory + pos, length - pos, chars[0]);
        return r == npos ? npos : pos + r;
      }
      auto small = [&]<size_type K>() {
        if constexpr ( Reverse )
          return __simd_rfind_first_of_small<K>(memory, end, chars);
        else
          return __simd_find_first_of_small<K>(memory, length, chars, pos);
      };
      switch ( k ) {
      case 2:
        return small.template operator()<2>();
      case 3:
        return small.template operator()<3>();
      case 4:
        return small.template operator()<4>();
      case 5:
        return small.template operator()<5>();
      case 6:
        return small.template operator()<6>();
      case 7:
        return small.template operator()<7>();
      case 8:
        return small.template operator()<8>();
      }
    }
    if constexpr ( sizeof(T) == 1 ) {
      if ( k > 8 ) {
        byte bm[32];
        __build_charset_bitmap(bm, chars, k);
        if constexpr ( Reverse ) {
          for ( size_type i = end; i-- > 0; )
            if ( __charset_test(bm, static_cast<u8>(memory[i])) != Negate ) return i;
        } else {
          for ( size_type i = pos; i < length; ++i )
            if ( __charset_test(bm, static_cast<u8>(memory[i])) != Negate ) return i;
        }
        return npos;
      }
    }
    size_type r;
    if constexpr ( Reverse && Negate )
      r = micron::simd::find_last_not_of_elem(memory, end, chars, k);
    else if constexpr ( Reverse )
      r = micron::simd::find_last_of_elem(memory, end, chars, k);
    else if constexpr ( Negate )
      r = micron::simd::find_first_not_of_elem(memory, end, chars, k, pos);
    else
      r = micron::simd::find_first_of_elem(memory, end, chars, k, pos);
    return r == end ? npos : r;
  }

public:
  constexpr ~sstring()
  {
    if constexpr ( Sf ) {
      micron::czero<N>(&memory[0]);
    }
  }

  constexpr sstring()
  {
    micron::czero<N>(&memory[0]);
    length = 0;
  };

  constexpr sstring(const char *str)
  {
    micron::constexpr_zero(&memory[0], N);
    size_type sz = strlen(str);
    if ( sz >= N ) exc<except::library_error>("sstring::sstring() const char* too large.");
    micron::memcpy(&memory[0], &str[0], sz + 1);
    length = sz;
  };

  constexpr sstring(char *ptr)
  {
    size_type n = micron::strlen(ptr);
    if ( n >= N ) exc<except::library_error>("sstring::sstring(): char* too large.");
    micron::constexpr_zero(&memory[0], N);
    micron::memcpy(&memory[0], ptr, n);
    length = n;
  }

  template<size_type M, typename F> constexpr sstring(const F (&str)[M])
  {
    static_assert(N >= M, "micron::sstring sstring(cconst) too large.");
    micron::memcpy(memory, str, M - 1);
    length = M - 1;
    memory[length] = T{};
  };

  // allow construction from - to iterator (be careful!)

  constexpr sstring(iterator __start, iterator __end)
  {
    if ( __start >= __end ) exc<except::library_error>("micron::sstring sstring() wrong iterators");
    if ( static_cast<usize>(__end - __start) + 1 > N ) exc<except::library_error>("sstring(iter,iter): range too large.");
    micron::constexpr_zero(&memory[0], N);
    micron::memcpy(&memory[0], __start, __end - __start);
    length = __end - __start;
  };

  constexpr sstring(const_iterator __start, const_iterator __end)
  {
    if ( __start >= __end ) exc<except::library_error>("micron::sstring sstring() wrong iterators");
    if ( static_cast<usize>(__end - __start) + 1 > N ) exc<except::library_error>("sstring(iter,iter): range too large.");
    micron::constexpr_zero(&memory[0], N);
    micron::memcpy(&memory[0], __start, __end - __start);
    length = __end - __start;
  };

  template<size_type M, typename F, bool X = Sf> constexpr sstring(const sstring<M, F, X> &o)
  {
    static_assert(sizeof(F) == sizeof(T), "micron::sstring converting ctor: char width mismatch");
    micron::constexpr_zero(&memory[0], N);
    if ( o.empty() ) {
      length = 0;
      return;
    }
    const size_type cap = N - 1;
    const size_type srclen = (o.length < M) ? o.length : M - 1;
    const size_type n = (srclen < cap) ? srclen : cap;
    if ( n ) micron::memcpy(&memory[0], &o.memory[0], n);
    length = n;
  };

  template<is_string S> constexpr sstring(const S &o)
  {
    micron::constexpr_zero(&memory[0], N);
    const size_type srclen = static_cast<size_type>(micron::string_len(o));
    const size_type n = (srclen < N) ? srclen : N - 1;
    if ( n ) micron::memcpy(&memory[0], o.data(), n);
    length = n;
  };

  constexpr sstring(const sstring &o)
  {
    micron::constexpr_zero(&memory[0], N);
    micron::memcpy(&memory[0], &o.memory[0], N);
    length = o.length;
  };

  constexpr sstring(sstring &&o)
  {
    micron::memcpy(&memory[0], &o.memory[0], N);
    micron::constexpr_zero(&o.memory[0], N);
    length = o.length;
    o.length = 0;
  };

  template<size_type M, typename F, bool X = Sf> constexpr sstring(sstring<M, F, X> &&o)
  {
    static_assert(sizeof(F) == sizeof(T), "micron::sstring converting move ctor: char width mismatch");
    micron::constexpr_zero(&memory[0], N);
    const size_type cap = N - 1;
    const size_type srclen = (o.length < M) ? o.length : M - 1;
    const size_type n = (srclen < cap) ? srclen : cap;
    if ( n ) micron::memcpy(&memory[0], &o.memory[0], n);
    micron::constexpr_zero(&o.memory[0], M);      // clear the whole moved-from source (M wide)
    length = n;
    o.length = 0;
  };

  sstring &
  operator=(sstring &&o)
  {
    if ( this == o.addr() ) return *this;      // self-move: clear() would zero the source (operator& is overloaded; use addr())
    if ( o.empty() ) {
      length = 0;
      memory[0] = T{};
      return *this;
    }
    clear();
    micron::memcpy(&memory[0], &o.memory[0], N);
    length = o.length;
    micron::czero<N>(&o.memory[0]);
    o.length = 0;
    return *this;
  }

  sstring &
  operator=(const sstring &o)
  {
    if ( this == o.addr() ) return *this;      // self-assign: clear() would zero the source (operator& is overloaded; use addr())
    if ( o.empty() ) {
      length = 0;
      memory[0] = T{};
      return *this;
    }
    clear();
    micron::memcpy(&memory[0], &o.memory[0], N);
    length = o.length;
    return *this;
  }

  template<typename F>
  sstring &
  operator=(const F &o)
  {
    if ( o.empty() ) {
      length = 0;
      memory[0] = T{};
      return *this;
    }
    clear();
    if ( o.size() < N ) {
      micron::memcpy(&memory[0], &o.cdata()[0], o.size());
      length = o.size();
    } else {
      // reserve the NUL slot: copy at most N-1 so memory[length]==0 holds -> c_str() terminated
      micron::memcpy(&memory[0], &o.cdata()[0], N - 1);
      length = N - 1;
    }
    return *this;
  }

  template<size_type M, typename F, bool X = Sf>
  sstring &
  operator=(const sstring<M, F, X> &o)
  {
    static_assert(sizeof(F) == sizeof(T), "micron::sstring operator=: char width mismatch");
    if ( o.empty() ) {
      length = 0;
      memory[0] = T{};
      return *this;
    }
    static_assert(N >= M, "micron::sstring operator= too large.");
    clear();
    micron::memcpy(&memory[0], &o.memory[0], M);
    length = o.length;
    return *this;
  }

  template<size_type M, typename F, bool X = Sf>
  sstring &
  operator=(sstring<M, F, X> &&o)
  {
    static_assert(sizeof(F) == sizeof(T), "micron::sstring operator=: char width mismatch");
    if ( o.empty() ) {
      length = 0;
      memory[0] = T{};
      return *this;
    }
    static_assert(N >= M, "micron::sstring operator= too large.");
    clear();
    micron::memcpy(&memory[0], &o.memory[0], M);
    micron::constexpr_zero(&o.memory[0], M);
    length = o.length;
    o.length = 0;
    return *this;
  }

  sstring &
  operator=(char *ptr)
  {
    return operator=(static_cast<const char *>(ptr));
  }

  sstring &
  operator=(const char *ptr)
  {
    if ( ptr == nullptr ) return *this;
    const size_type n = micron::strlen(ptr);
    if ( n >= N ) exc<except::library_error>("sstring::operator=(const char*): too large.");
    if ( n ) micron::memmove(memory, ptr, n);
    micron::typeset<T>(memory + n, T{}, N - n);
    length = n;
    return *this;
  }

  template<typename F>
  sstring &
  operator=(const F (&str)[N])
  {
    static_assert(sizeof(F) == sizeof(T), "micron::sstring operator=([]): char width mismatch");
    clear();
    // copy N-1 and reserve the NUL slot so memory[length]==0 holds -> c_str() terminated
    micron::memcpy(&memory[0], &str[0], N - 1);
    length = N - 1;
    return *this;
  }

  constexpr bool
  operator!() const
  {
    return empty();
  }

  // overload this to always point to mem
  byte *
  operator&()
  {
    return reinterpret_cast<byte *>(&memory[0]);
  }

  const byte *
  operator&() const
  {
    return reinterpret_cast<const byte *>(&memory[0]);
  }

  constexpr auto *
  addr()
  {
    return this;
  }

  constexpr const auto *
  addr() const
  {
    return this;
  }

  constexpr bool
  empty() const
  {
    return (bool)length == 0;
  };

  constexpr void
  set_size(size_type n)
  {
    if constexpr ( Sf ) {
      if ( n >= N ) n = N - 1;      // never let length reach/exceed capacity (would skip the NUL slot)
    }
    length = n;
    // WARNING: must set last char to null, otherwise c_str() breaks
    if ( n < N ) memory[n] = T{ 0 };
  }

  constexpr size_type
  len(void) const
  {
    return length;
  }

  constexpr size_type
  size(void) const
  {
    return length;
  }

  constexpr size_type
  capacity() const
  {
    return N;
  }

  constexpr size_type
  max_size(void) const
  {
    return N;
  }

  const auto &
  cdata() const
  {
    return memory;
  }

  auto
  data() -> pointer
  {
    return &memory[0];
  }

  auto
  data() const -> const_pointer
  {
    return &memory[0];
  }

  inline constexpr const char *
  c_str()
  {
    return const_cast<const char *>(reinterpret_cast<char *>(&memory[0]));
  }

  inline constexpr const char *
  c_str() const
  {
    return const_cast<const char *>(reinterpret_cast<const char *>(&memory[0]));
  }

  inline span<char, N * (sizeof(T) / sizeof(char))>
  into_chars()
  {
    return span<char, N * (sizeof(T) / sizeof(char))>(reinterpret_cast<char *>(&memory[0]), reinterpret_cast<char *>(&memory[length]));
  }

  inline span<byte, N * (sizeof(T) / sizeof(byte))>
  into_bytes()
  {
    return span<byte, N * (sizeof(T) / sizeof(byte))>(reinterpret_cast<byte *>(&memory[0]), reinterpret_cast<byte *>(&memory[length]));
  }

  inline auto
  clone()
  {
    return sstring<N, T>(*this);      // copy
  }

  template<typename F>
  inline F
  clone_to()
  {
    return F(*this);      // copy
  }

  inline constexpr void
  _buf_set_length(const size_type s)
  {
    if constexpr ( Sf ) {
      length = (s >= N) ? N - 1 : s;      // never let length reach/exceed capacity
      memory[length] = T{ 0 };            // keep the NUL invariant
      return;
    }
    length = s;
  }

  void
  adjust_size()
  {
    auto ln = micron::strlen(memory);
    length = ln;
  }

  inline size_type
  rfind(char ch, size_type pos = npos) const
  {
    if ( length == 0 ) return npos;
    size_type lim = (pos == npos || pos >= length) ? length : pos + 1;
    return __simd_rfind_byte(memory, lim, static_cast<T>(ch));
  }

  inline size_type
  rfind(const T *needle, size_type pos = npos) const
  {
    __safety_check<&sstring::__null_check, except::library_error>("micron::sstring rfind() null needle", static_cast<const void *>(needle));
    return __rfind_substr(needle, micron::strlen(needle), pos);
  }

  template<size_type M>
  inline size_type
  rfind(const T (&needle)[M], size_type pos = npos) const
  {
    constexpr size_type needle_len = M - 1;
    return __rfind_substr(&needle[0], needle_len, pos);
  }

  template<size_type M, typename F, bool X = Sf>
    requires(sizeof(F) == sizeof(T))
  inline size_type
  rfind(const sstring<M, F, X> &str, size_type pos = npos) const
  {
    return __rfind_substr(reinterpret_cast<const T *>(str.memory), str.length, pos);
  }

  inline size_type
  find_first_of(const T *chars, size_type pos = 0) const
  {
    __safety_check<&sstring::__null_check, except::library_error>("micron::sstring find_first_of() null", static_cast<const void *>(chars));
    return __find_in_set<false, false>(chars, micron::strlen(chars), pos);
  }

  template<size_type M>
  inline size_type
  find_first_of(const T (&chars)[M], size_type pos = 0) const
  {
    return __find_in_set<false, false>(chars, M - 1, pos);
  }

  template<size_type M, typename F, bool X = Sf>
    requires(sizeof(F) == sizeof(T))
  inline size_type
  find_first_of(const sstring<M, F, X> &chars, size_type pos = 0) const
  {
    return __find_in_set<false, false>(reinterpret_cast<const T *>(chars.memory), chars.length, pos);
  }

  inline size_type
  find_last_of(const T *chars, size_type pos = npos) const
  {
    __safety_check<&sstring::__null_check, except::library_error>("micron::sstring find_last_of() null", static_cast<const void *>(chars));
    return __find_in_set<true, false>(chars, micron::strlen(chars), pos);
  }

  template<size_type M>
  inline size_type
  find_last_of(const T (&chars)[M], size_type pos = npos) const
  {
    return __find_in_set<true, false>(chars, M - 1, pos);
  }

  template<size_type M, typename F, bool X = Sf>
    requires(sizeof(F) == sizeof(T))
  inline size_type
  find_last_of(const sstring<M, F, X> &chars, size_type pos = npos) const
  {
    return __find_in_set<true, false>(reinterpret_cast<const T *>(chars.memory), chars.length, pos);
  }

  inline size_type
  find_first_not_of(const T *chars, size_type pos = 0) const
  {
    __safety_check<&sstring::__null_check, except::library_error>("micron::sstring find_first_not_of() null",
                                                                  static_cast<const void *>(chars));
    return __find_in_set<false, true>(chars, micron::strlen(chars), pos);
  }

  template<size_type M>
  inline size_type
  find_first_not_of(const T (&chars)[M], size_type pos = 0) const
  {
    return __find_in_set<false, true>(chars, M - 1, pos);
  }

  template<size_type M, typename F, bool X = Sf>
    requires(sizeof(F) == sizeof(T))
  inline size_type
  find_first_not_of(const sstring<M, F, X> &chars, size_type pos = 0) const
  {
    return __find_in_set<false, true>(reinterpret_cast<const T *>(chars.memory), chars.length, pos);
  }

  inline size_type
  find_last_not_of(const T *chars, size_type pos = npos) const
  {
    __safety_check<&sstring::__null_check, except::library_error>("micron::sstring find_last_not_of() null",
                                                                  static_cast<const void *>(chars));
    return __find_in_set<true, true>(chars, micron::strlen(chars), pos);
  }

  template<size_type M>
  inline size_type
  find_last_not_of(const T (&chars)[M], size_type pos = npos) const
  {
    return __find_in_set<true, true>(chars, M - 1, pos);
  }

  template<size_type M, typename F, bool X = Sf>
    requires(sizeof(F) == sizeof(T))
  inline size_type
  find_last_not_of(const sstring<M, F, X> &chars, size_type pos = npos) const
  {
    return __find_in_set<true, true>(reinterpret_cast<const T *>(chars.memory), chars.length, pos);
  }

  inline bool
  starts_with(T ch) const
  {
    return length > 0 && memory[0] == ch;
  }

  inline bool
  starts_with(const T *prefix) const
  {
    __safety_check<&sstring::__null_check, except::library_error>("micron::sstring starts_with() null", static_cast<const void *>(prefix));
    size_type plen = micron::strlen(prefix);
    if ( plen > length ) return false;
    if ( plen == 0 ) return true;
    return micron::memcmp<byte>(reinterpret_cast<const byte *>(memory), reinterpret_cast<const byte *>(prefix), plen * sizeof(T)) == 0;
  }

  template<size_type M>
  inline bool
  starts_with(const T (&prefix)[M]) const
  {
    constexpr size_type plen = M - 1;
    if constexpr ( plen == 0 ) return true;
    if ( plen > length ) return false;
    return micron::memcmp<byte>(reinterpret_cast<const byte *>(memory), reinterpret_cast<const byte *>(&prefix[0]), plen * sizeof(T)) == 0;
  }

  template<size_type M, typename F, bool X = Sf>
    requires(sizeof(F) == sizeof(T))
  inline bool
  starts_with(const sstring<M, F, X> &prefix) const
  {
    if ( prefix.empty() ) return true;
    if ( prefix.length > length ) return false;
    return micron::memcmp<byte>(reinterpret_cast<const byte *>(memory), reinterpret_cast<const byte *>(prefix.memory),
                                prefix.length * sizeof(T))
           == 0;
  }

  inline bool
  ends_with(T ch) const
  {
    return length > 0 && memory[length - 1] == ch;
  }

  inline bool
  ends_with(const T *suffix) const
  {
    __safety_check<&sstring::__null_check, except::library_error>("micron::sstring ends_with() null", static_cast<const void *>(suffix));
    size_type slen = micron::strlen(suffix);
    if ( slen > length ) return false;
    if ( slen == 0 ) return true;
    return micron::memcmp<byte>(reinterpret_cast<const byte *>(memory + (length - slen)), reinterpret_cast<const byte *>(suffix),
                                slen * sizeof(T))
           == 0;
  }

  template<size_type M>
  inline bool
  ends_with(const T (&suffix)[M]) const
  {
    constexpr size_type slen = M - 1;
    if constexpr ( slen == 0 ) return true;
    if ( slen > length ) return false;
    return micron::memcmp<byte>(reinterpret_cast<const byte *>(memory + (length - slen)), reinterpret_cast<const byte *>(&suffix[0]),
                                slen * sizeof(T))
           == 0;
  }

  template<size_type M, typename F, bool X = Sf>
    requires(sizeof(F) == sizeof(T))
  inline bool
  ends_with(const sstring<M, F, X> &suffix) const
  {
    if ( suffix.empty() ) return true;
    if ( suffix.length > length ) return false;
    return micron::memcmp<byte>(reinterpret_cast<const byte *>(memory + (length - suffix.length)),
                                reinterpret_cast<const byte *>(suffix.memory), suffix.length * sizeof(T))
           == 0;
  }

  inline bool
  contains(T ch) const
  {
    return find(ch) != npos;
  }

  inline bool
  contains(const T *needle) const
  {
    __safety_check<&sstring::__null_check, except::library_error>("micron::sstring contains() null", static_cast<const void *>(needle));
    return find_substr(needle, micron::strlen(needle)) != npos;
  }

  template<size_type M>
  inline bool
  contains(const T (&needle)[M]) const
  {
    constexpr size_type needle_len = M - 1;
    if constexpr ( needle_len == 0 ) return true;
    return find_substr(&needle[0], needle_len) != npos;
  }

  template<size_type M, typename F, bool X = Sf>
    requires(sizeof(F) == sizeof(T))
  inline bool
  contains(const sstring<M, F, X> &needle) const
  {
    if ( needle.empty() ) return true;
    return find_substr(reinterpret_cast<const T *>(needle.memory), needle.length) != npos;
  }

  inline sstring &
  replace(size_type pos, size_type cnt, const T *with)
  {
    __safety_check<&sstring::__null_check, except::library_error>("micron::sstring replace() null replacement",
                                                                  static_cast<const void *>(with));
    __safety_check<&sstring::__range_pos_cnt, except::library_error>("micron::sstring replace() out of range", pos, cnt);
    return __replace_impl(pos, cnt, with, micron::strlen(with));
  }

  template<size_type M>
  inline sstring &
  replace(size_type pos, size_type cnt, const T (&with)[M])
  {
    __safety_check<&sstring::__range_pos_cnt, except::library_error>("micron::sstring replace() out of range", pos, cnt);
    return __replace_impl(pos, cnt, &with[0], M - 1);
  }

  template<size_type M, typename F, bool X = Sf>
    requires(sizeof(F) == sizeof(T))
  inline sstring &
  replace(size_type pos, size_type cnt, const sstring<M, F, X> &with)
  {
    __safety_check<&sstring::__range_pos_cnt, except::library_error>("micron::sstring replace() out of range", pos, cnt);
    return __replace_impl(pos, cnt, reinterpret_cast<const T *>(with.memory), with.length);
  }

  inline sstring &
  replace(iterator first, iterator last, const T *with)
  {
    __safety_check<&sstring::__null_check, except::library_error>("micron::sstring replace() null replacement",
                                                                  static_cast<const void *>(with));
    if ( __iter_substr_check(first, last) ) {
      if constexpr ( Sf )
        exc<except::library_error>("micron::sstring replace() iterator range out of range");
      else
        return *this;
    }
    return __replace_impl(static_cast<size_type>(first - &memory[0]), static_cast<size_type>(last - first), with, micron::strlen(with));
  }

  inline sstring &
  replace_all(const T *needle, const T *with)
  {
    __safety_check<&sstring::__null_check, except::library_error>("micron::sstring replace_all() null needle",
                                                                  static_cast<const void *>(needle));
    __safety_check<&sstring::__null_check, except::library_error>("micron::sstring replace_all() null replacement",
                                                                  static_cast<const void *>(with));
    return __replace_all(needle, micron::strlen(needle), with, micron::strlen(with));
  }

  template<size_type M, size_type K>
  inline sstring &
  replace_all(const T (&needle)[M], const T (&with)[K])
  {
    return __replace_all(needle, M - 1, with, K - 1);
  }

  template<size_type M, size_type K, typename F, typename G, bool X = Sf, bool Y = Sf>
    requires(sizeof(F) == sizeof(T) && sizeof(G) == sizeof(T))
  inline sstring &
  replace_all(const sstring<M, F, X> &needle, const sstring<K, G, Y> &with)
  {
    return __replace_all(reinterpret_cast<const T *>(needle.memory), needle.length, reinterpret_cast<const T *>(with.memory), with.length);
  }

  inline int
  compare(const T *other) const
  {
    __safety_check<&sstring::__null_check, except::library_error>("micron::sstring compare() null", static_cast<const void *>(other));
    return __lexcmp(memory, length, other, micron::strlen(other));
  }

  template<size_type M>
  inline int
  compare(const T (&other)[M]) const
  {
    return __lexcmp(memory, length, reinterpret_cast<const T *>(&other[0]), M - 1);
  }

  template<size_type M, typename F, bool X = Sf>
    requires(sizeof(F) == sizeof(T))
  inline int
  compare(const sstring<M, F, X> &other) const
  {
    return __lexcmp(memory, length, reinterpret_cast<const T *>(other.memory), other.length);
  }

  size_type
  find(char ch, size_type pos = 0) const
  {
    if ( pos >= length ) return npos;
    size_type r = __simd_find_byte(memory + pos, length - pos, static_cast<T>(ch));
    return r == npos ? npos : pos + r;
  }

  template<typename F>
  size_type
  find(F ch, size_type pos = 0) const
  {
    if ( pos >= length ) return npos;
    size_type r = __simd_find_byte(memory + pos, length - pos, static_cast<T>(ch));
    return r == npos ? npos : pos + r;
  }

  size_type
  find(const T *needle, size_type pos = 0) const
  {
    __safety_check<&sstring::__null_check, except::library_error>("micron::sstring find() null needle", static_cast<const void *>(needle));

    size_type needle_len = micron::strlen(needle);
    if ( needle_len == 0 ) return pos;      // vacuous match, mirrors std::string

    return find_substr(reinterpret_cast<const T *>(needle), needle_len, pos);
  }

  template<size_type M>
  size_type
  find(const T (&needle)[M], size_type pos = 0) const
  {
    constexpr size_type needle_len = M - 1;
    if constexpr ( needle_len == 0 ) return pos;

    return find_substr(&needle[0], needle_len, pos);
  }

  template<size_type M, typename F, bool X = Sf>
    requires(sizeof(F) == sizeof(T))
  size_type
  find(const sstring<M, F, X> &str, size_type pos = 0) const
  {
    if ( str.empty() ) return pos;      // vacuous match

    return find_substr(reinterpret_cast<const T *>(str.memory), str.length, pos);
  }

  inline sstring &
  to_lower()
  {
    micron::simd::to_lower_elem(memory, length);
    return *this;
  }

  inline sstring &
  to_upper()
  {
    micron::simd::to_upper_elem(memory, length);
    return *this;
  }

  inline sstring &
  trim_left()
  {
    static constexpr T ws[4] = { ' ', '\t', '\n', '\r' };
    const size_type i = micron::simd::find_first_not_of_elem(memory, length, ws, 4, 0);
    if ( i ) {
      micron::memmove(memory, memory + i, length - i);
      length -= i;
      micron::typeset<T>(memory + length, T{}, i);
    }
    return *this;
  }

  inline sstring &
  trim_right()
  {
    static constexpr T ws[4] = { ' ', '\t', '\n', '\r' };
    const size_type last = micron::simd::find_last_not_of_elem(memory, length, ws, 4);
    const size_type keep = last == length ? 0 : last + 1;
    if ( keep < length ) {
      micron::typeset<T>(memory + keep, T{}, length - keep);
      length = keep;
    }
    return *this;
  }

  inline sstring &
  trim()
  {
    return trim_left().trim_right();
  }

  inline sstring &
  reverse()
  {
    micron::simd::reverse_elem(memory, length);
    return *this;
  }

  inline size_type
  count(T ch) const
  {
    if ( length == 0 ) return 0;
    return __count_units(memory, length, ch);
  }

  inline size_type
  count(const T *needle) const
  {
    __safety_check<&sstring::__null_check, except::library_error>("micron::sstring count() null needle", static_cast<const void *>(needle));
    return __simd_count_substr(memory, length, needle, micron::strlen(needle));
  }

  template<size_type M>
  inline size_type
  count(const T (&needle)[M]) const
  {
    constexpr size_type needle_len = M - 1;
    if constexpr ( needle_len == 0 ) return 0;
    return __simd_count_substr(memory, length, &needle[0], needle_len);
  }

  template<size_type M, typename F, bool X = Sf>
    requires(sizeof(F) == sizeof(T))
  inline size_type
  count(const sstring<M, F, X> &needle) const
  {
    if ( needle.empty() ) return 0;
    return __simd_count_substr(memory, length, reinterpret_cast<const T *>(needle.memory), needle.length);
  }

  inline sstring &
  fill(T ch, size_type cnt = N - 1)
  {
    size_type n = cnt < N ? cnt : N - 1;
    micron::typeset<T>(&memory[0], ch, n);
    memory[n] = 0x0;
    length = n;
    return *this;
  }

  inline sstring &
  repeat(size_type n)
  {
    if ( n == 0 ) {
      clear();
      return *this;
    }
    if ( n == 1 || length == 0 ) return *this;
    if ( n == 2 ) {
      if constexpr ( Sf )
        if ( length > (N - 1) / 2 ) exc<except::library_error>("micron::sstring repeat() result exceeds capacity");
      micron::__memcpy_32(memory + length, memory, length * sizeof(T));
      length += length;
      memory[length] = T{};
      return *this;
    }
    size_type total;
    const bool too_large = __builtin_mul_overflow(length, n, &total);
    if constexpr ( Sf ) {
      if ( too_large || total >= N ) exc<except::library_error>("micron::sstring repeat() result exceeds capacity");
    }
    __impl::__repeat_string(memory, length, total);
    length = total;
    return *this;
  }

  inline constexpr const_iterator
  begin() const
  {
    return const_cast<T *>(&memory[0]);
  }

  inline constexpr const_iterator
  end() const
  {
    return const_cast<T *>(&memory[length]);
  }

  inline constexpr iterator
  begin()
  {
    return const_cast<T *>(&memory[0]);
  }

  inline constexpr iterator
  end()
  {
    return const_cast<T *>(&memory[length]);
  }

  inline constexpr iterator
  last()
  {
    return const_cast<T *>(&memory[length - 1]);
  }

  inline constexpr iterator
  last() const
  {
    return const_cast<T *>(&memory[length - 1]);
  }

  inline constexpr const_iterator
  cbegin() const
  {
    return &(memory)[0];
  }

  inline constexpr const_iterator
  cend() const
  {
    return &(memory)[length];
  }

  inline constexpr void
  clear()
  {
    micron::czero<N>(memory);
    length = 0;
  }

  // NOTE: callers are responsible for zeroing the buffer after a length only reset
  inline constexpr void
  fast_clear()
  {
    length = 0;
  }

  inline sstring &
  pop_back(void)
  {
    if ( (length) > 0 ) (memory)[--length] = 0x0;
    return *this;
  }

  inline sstring &
  push_back(char ch)
  {
    if ( (length + 1) < N ) {
      memory[length++] = ch;
      memory[length] = T{};
    }
    return *this;
  }

  template<typename F>
  inline sstring &
  push_back(F ch)
  {
    if ( (length + 1) < N ) {
      memory[length++] = ch;
      memory[length] = T{};
    }
    return *this;
  }

  template<typename F>
  inline sstring &
  pop_back(void)
  {
    if ( length > 0 ) memory[--length] = 0x0;
    return *this;
  }

  template<typename F = T, typename I = size_type>
    requires(micron::is_arithmetic_v<I>)
  inline sstring &
  erase(I __ind, size_type cnt = 1)
  {
    size_type ind = static_cast<size_type>(__ind);

    if ( cnt == 0 ) [[unlikely]]
      return *this;

    __safety_check<&sstring::__erase_ind_check, except::library_error>("micron::sstring erase() out of range", ind, cnt);
    __safety_check<&sstring::__capacity_exceed, except::library_error>("micron::sstring erase() count exceeds capacity", cnt);

    micron::memmove(&memory[ind], &memory[ind + (1 + (cnt - 1))], length - (ind + 1 + (cnt - 1)));
    micron::typeset<T>(&memory[length - (cnt)], 0x0, cnt);
    length -= cnt;
    return *this;
  }

  template<typename F = T>
  inline sstring &
  erase(iterator itr, size_type cnt = 1)
  {
    if ( cnt == 0 ) [[unlikely]]
      return *this;

    __safety_check<&sstring::__erase_iter_check, except::library_error>("micron::sstring erase() out of range", static_cast<const T *>(itr),
                                                                        cnt);
    __safety_check<&sstring::__capacity_exceed, except::library_error>("micron::sstring erase() count exceeds capacity", cnt);

    micron::memmove(itr, itr + (1 + (cnt - 1)), length - (static_cast<size_type>(itr - &memory[0]) + 1 + (cnt - 1)));
    micron::typeset<T>(&memory[length - cnt], 0x0, cnt);
    length -= cnt;
    return *this;
  }

  template<typename F = T>
  inline sstring &
  erase(const_iterator __itr, size_type cnt = 1)
  {
    iterator itr = const_cast<iterator>(__itr);
    __safety_check<&sstring::__erase_iter_check, except::library_error>("micron::sstring erase() out of range", itr, cnt);
    __safety_check<&sstring::__capacity_exceed, except::library_error>("micron::sstring erase() count exceeds capacity", cnt);

    micron::memmove(itr, itr + (1 + (cnt - 1)), length - (static_cast<size_type>(itr - &memory[0]) + 1 + (cnt - 1)));
    micron::typeset<T>(&memory[length - cnt], 0x0, cnt);
    length -= cnt;
    return *this;
  }

  inline size_type
  find_substr(const T *needle, size_type needle_len, size_type pos = 0) const
  {
    if ( needle_len == 0 || needle_len > length ) return npos;
    if ( pos > length - needle_len ) return npos;
    if constexpr ( sizeof(T) != 1 ) {
      const size_type r = micron::simd::find_substr_elem<T>(memory + pos, length - pos, needle, needle_len);
      return r == (length - pos) ? npos : pos + r;
    }
    auto *r = micron::memmem<byte>(reinterpret_cast<const byte *>(memory + pos), length - pos, reinterpret_cast<const byte *>(needle),
                                   needle_len);
    return r == nullptr ? npos : static_cast<size_type>(reinterpret_cast<const T *>(r) - memory);
  }

  inline sstring &
  remove(const char *needle)
  {
    __safety_check<&sstring::__null_check, except::library_error>("micron::sstring remove() null needle",
                                                                  static_cast<const void *>(needle));

    size_type needle_len = micron::strlen(needle);
    if ( needle_len == 0 ) return *this;

    size_type pos = __impl::__string_find(*this, needle, needle_len);
    if ( pos == npos ) return *this;

    micron::memmove(&memory[pos], &memory[pos + needle_len], length - (pos + needle_len));
    micron::typeset<T>(&memory[length - needle_len], 0x0, needle_len);
    length -= needle_len;
    return *this;
  }

  template<size_type M>
  inline sstring &
  remove(const T (&needle)[M])
  {
    constexpr size_type needle_len = M - 1;
    if constexpr ( needle_len == 0 ) return *this;

    size_type pos = find_substr(&needle[0], needle_len);
    if ( pos == npos ) return *this;

    micron::memmove(&memory[pos], &memory[pos + needle_len], length - (pos + needle_len));
    micron::typeset<T>(&memory[length - needle_len], 0x0, needle_len);
    length -= needle_len;
    return *this;
  }

  template<size_type M, typename F, bool X = Sf>
    requires(sizeof(F) == sizeof(T))
  inline sstring &
  remove(const sstring<M, F, X> &needle)
  {
    if ( needle.empty() ) return *this;

    size_type pos = find_substr(needle.memory, needle.length);
    if ( pos == npos ) return *this;

    micron::memmove(&memory[pos], &memory[pos + needle.length], length - (pos + needle.length));
    micron::typeset<T>(&memory[length - needle.length], 0x0, needle.length);
    length -= needle.length;
    return *this;
  }

  inline sstring &
  remove_all(const char *needle)
  {
    __safety_check<&sstring::__null_check, except::library_error>("micron::sstring remove_all() null needle",
                                                                  static_cast<const void *>(needle));

    return __impl::__compact_string(*this, needle, micron::strlen(needle));
  }

  template<size_type M>
  inline sstring &
  remove_all(const T (&needle)[M])
  {
    return __impl::__compact_string(*this, needle, M - 1);
  }

  template<size_type M, typename F, bool X = Sf>
    requires(sizeof(F) == sizeof(T))
  inline sstring &
  remove_all(const sstring<M, F, X> &needle)
  {
    return __impl::__compact_string(*this, reinterpret_cast<const T *>(needle.memory), needle.length);
  }

  template<typename I, typename F = T>
    requires micron::same_as<micron::remove_cvref_t<F>, T> && micron::convertible_to<I, size_type> && micron::integral<I>
             && (!micron::is_pointer_v<I>)
  inline sstring &
  insert(I ind, F ch, size_type cnt = 1)
  {
    if ( cnt == 0 ) [[unlikely]]
      return *this;

    __safety_check<&sstring::__insert_ind_check, except::library_error>("micron::sstring insert() out of range",
                                                                        static_cast<size_type>(ind), cnt);

    micron::memmove(&memory[ind + cnt], &memory[ind], length - ind);
    micron::typeset<T>(&memory[ind], ch, cnt);
    length += cnt;
    __nul_term();
    return *this;
  }

  template<typename I, typename F = T, size_type M>
    requires micron::convertible_to<I, size_type> && micron::integral<I> && (!micron::is_pointer_v<I>)
  inline sstring &
  insert(I ind, const F (&str)[M], size_type cnt = 1)
  {
    if ( cnt == 0 ) [[unlikely]]
      return *this;

    size_type str_len = M - 1;

    __safety_check<&sstring::__mul_size_check, except::library_error>("micron::sstring insert() out of memory", cnt, str_len);
    __safety_check<&sstring::__insert_ind_check, except::library_error>("micron::sstring insert() out of range",
                                                                        static_cast<size_type>(ind), cnt * str_len);

    micron::memmove(&memory[ind + cnt * str_len], &memory[ind], length - ind);
    for ( size_type i = 0; i < cnt; ++i ) micron::memcpy(&memory[ind + i * str_len], str, str_len);

    length += (cnt * str_len);
    __nul_term();
    return *this;
  }

  template<typename F = T>
    requires true
  inline sstring &
  insert(iterator itr, F ch, size_type cnt = 1)
  {
    if ( cnt == 0 ) [[unlikely]]
      return *this;

    __safety_check<&sstring::__insert_iter_check, except::library_error>("micron::sstring insert() out of range",
                                                                         static_cast<const T *>(itr), cnt);

    micron::memmove(itr + cnt, itr, length - static_cast<size_type>(itr - &memory[0]));
    micron::typeset<T>(itr, ch, cnt);
    length += cnt;
    __nul_term();
    return *this;
  }

  template<typename F = T, size_type M>
  inline sstring &
  insert(iterator itr, const F (&str)[M], size_type cnt = 1)
  {
    size_type str_len = M - 1;

    __safety_check<&sstring::__mul_size_check, except::library_error>("micron::sstring insert() out of memory", cnt, str_len);
    __safety_check<&sstring::__insert_iter_check, except::library_error>("micron::sstring insert() out of range",
                                                                         static_cast<const T *>(itr), cnt * str_len);

    micron::memmove(itr + cnt * str_len, itr, (memory + length) - itr);
    for ( size_type i = 0; i < cnt; ++i ) micron::memcpy(itr + i * str_len, str, str_len);
    length += (cnt * str_len);
    __nul_term();
    return *this;
  }

  template<typename F, size_type M, bool X = Sf>
    requires(sizeof(F) == sizeof(T))
  inline sstring &
  insert(iterator itr, const sstring<M, F, X> &o)
  {
    __safety_check<&sstring::__insert_iter_check, except::library_error>("micron::sstring insert() out of range",
                                                                         static_cast<const T *>(itr), o.length);

    micron::memmove(itr + (o.length), itr, length - static_cast<size_type>(itr - &memory[0]));
    micron::memmove(itr, o.memory, o.length);
    length += o.length;
    __nul_term();
    return *this;
  }

  template<typename F, size_type M, bool X = Sf>
    requires(sizeof(F) == sizeof(T))
  inline sstring &
  insert(iterator itr, sstring<M, F, X> &&o)
  {
    __safety_check<&sstring::__insert_iter_check, except::library_error>("micron::sstring insert() out of range",
                                                                         static_cast<const T *>(itr), o.length);

    micron::memmove(itr + (o.length), itr, length - static_cast<size_type>(itr - &memory[0]));
    micron::memmove(itr, o.memory, o.length);
    length += o.length;
    __nul_term();
    micron::constexpr_zero(o.memory, o.length);
    o.length = 0;
    return *this;
  }

  inline T &
  at(const size_type n)
  {
    __safety_check<&sstring::__index_check, except::library_error>("micron::sstring at() out of range", n);
    return memory[n];
  };

  inline T &
  at(const size_type n) const
  {
    __safety_check<&sstring::__index_check, except::library_error>("micron::sstring at() out of range", n);
    return memory[n];
  };

  template<typename Itr>
    requires(micron::same_as<Itr, const_iterator>)
  inline size_type
  at(Itr n)
  {
    __safety_check<&sstring::__at_iter_check, except::library_error>("micron::sstring at() iterator out of range",
                                                                     static_cast<const T *>(n));
    return n - &memory[0];
  };

  template<typename Itr>
    requires(micron::same_as<Itr, const_iterator>)
  inline size_type
  at(Itr n) const
  {
    __safety_check<&sstring::__at_iter_check, except::library_error>("micron::sstring at() iterator out of range",
                                                                     static_cast<const T *>(n));
    return n - &memory[0];
  };

  template<typename Itr>
    requires(micron::same_as<Itr, iterator>)
  inline size_type
  at(Itr n)
  {
    __safety_check<&sstring::__at_iter_check, except::library_error>("micron::sstring at() iterator out of range",
                                                                     static_cast<const T *>(n));
    return n - &memory[0];
  };

  template<typename Itr>
    requires(micron::same_as<Itr, iterator>)
  inline size_type
  at(Itr n) const
  {
    __safety_check<&sstring::__at_iter_check, except::library_error>("micron::sstring at() iterator out of range",
                                                                     static_cast<const T *>(n));
    return n - &memory[0];
  };

  inline constexpr T &
  operator[](const size_type n)
  {
    return memory[n];
  };

  inline constexpr const T &
  operator[](const size_type n) const
  {
    return memory[n];
  };

  inline sstring &
  operator+=(const sstring &data)
  {
    if ( data.empty() ) return *this;

    __safety_check<&sstring::__size_check, except::library_error>("micron::sstring operator+=() out of memory", data.length);

    micron::memcpy(&memory[length], &data.memory[0], data.length);
    length += data.length;
    __nul_term();
    return *this;
  };

  template<size_type M2, typename F2 = T, bool X2 = Sf>
    requires(sizeof(F2) == sizeof(T))
  inline sstring &
  operator+=(const sstring<M2, F2, X2> &data)
  {
    if ( data.empty() ) return *this;

    __safety_check<&sstring::__size_check, except::library_error>("micron::sstring operator+=() out of memory", data.length);

    micron::memcpy(&memory[length], &data.memory[0], data.length);
    length += data.length;
    __nul_term();
    return *this;
  };

  template<typename F = T>
  inline sstring &
  operator+=(const slice<F> &data)
  {
    if ( data.size() == 0 ) return *this;

    __safety_check<&sstring::__size_check, except::library_error>("micron::sstring operator+=() out of memory", data.size() - 1);

    micron::memcpy(&(memory)[length], data.begin(), data.size() - 1);
    length += data.size() - 1;
    __nul_term();
    return *this;
  };

  inline sstring &
  append(const sstring &o)
  {
    if ( o.empty() ) return *this;

    __safety_check<&sstring::__size_check, except::library_error>("micron::sstring append() out of memory", o.length);

    micron::memcpy(&memory[length], &o.memory[0], o.length);
    length += o.length;
    __nul_term();
    return *this;
  }

  template<typename F>
  inline sstring &
  append(const slice<F> &f, usize n)
  {
    __safety_check<&sstring::__size_check, except::library_error>("micron::sstring append() out of memory", n);

    if constexpr ( Sf )
      if ( n > f.size() ) exc<except::library_error>("micron::sstring append() slice too short");
    if ( n ) micron::memcpy(memory + length, f.data(), n);
    length += n;
    __nul_term();
    return *this;
  }

  template<typename F = T, size_type M>
  inline sstring &
  append_null(const F (&str)[M])
  {
    __safety_check<&sstring::__size_check, except::library_error>("micron::sstring append_null() out of memory", M - 1);

    micron::memcpy(&memory[length], &str[0], M - 1);
    length += M - 1;
    __nul_term();
    return *this;
  }

  inline void
  null_term(void)
  {
    memory[length] = 0x0;
  }

  // %%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%%
  // truncating appends

  // this keeps the write in range for the compiler so stringop-overflow doesn't complain
  inline void
  __nul_term() noexcept
  {
    if ( length < N ) memory[length] = 0x0;
  }

  // free element slots, reserving the NUL slot (mirrors __size_check)
  inline constexpr size_type
  room(void) const noexcept
  {
    return (length < N) ? ((N - 1) - length) : 0;
  }

  inline bool
  try_append(T ch) noexcept
  {
    if ( room() == 0 ) return false;
    memory[length++] = ch;
    __nul_term();
    return true;
  }

  inline bool
  try_append(const T *s, size_type n) noexcept
  {
    if ( s == nullptr ) return false;
    const size_type r = room();
    const size_type k = (n < r) ? n : r;
    if ( k ) micron::memcpy(&memory[length], s, k);
    length += k;
    __nul_term();
    return k == n;
  }

  inline bool
  try_append(const T *s) noexcept
  {
    if ( s == nullptr ) return false;
    size_type n = 0;
    while ( s[n] ) ++n;
    return try_append(s, n);
  }

  template<size_type M, typename F, bool X>
    requires(sizeof(F) == sizeof(T))
  inline bool
  try_append(const sstring<M, F, X> &o) noexcept
  {
    return try_append(reinterpret_cast<const T *>(o.memory), o.length);
  }

  template<typename I>
    requires micron::is_integral_v<I>
  inline bool
  try_append_int(I v) noexcept
  {
    T tmp[24];
    size_type n = 0;
    using U = micron::make_unsigned_t<I>;
    U u;
    bool neg = false;
    if constexpr ( micron::is_signed_v<I> ) {
      if ( v < 0 ) {
        neg = true;
        u = static_cast<U>(-(v + 1)) + 1u;      // UB otherwise
      } else
        u = static_cast<U>(v);
    } else
      u = static_cast<U>(v);
    do {
      tmp[n++] = static_cast<T>('0' + static_cast<unsigned>(u % 10u));
      u /= 10u;
    } while ( u && n < 24 );
    if ( neg && n < 24 ) tmp[n++] = static_cast<T>('-');
    if ( n > room() ) return false;      // all-or-nothing
    while ( n ) memory[length++] = tmp[--n];
    __nul_term();
    return true;
  }

  template<typename I>
    requires micron::is_integral_v<I>
  inline bool
  try_append_hex(I v, bool upper = false) noexcept
  {
    const char *d = upper ? "0123456789ABCDEF" : "0123456789abcdef";
    T tmp[24];
    size_type n = 0;
    auto u = static_cast<micron::make_unsigned_t<I>>(v);
    do {
      tmp[n++] = static_cast<T>(d[u & 0xFu]);
      u >>= 4;
    } while ( u && n < 24 );
    if ( n > room() ) return false;
    while ( n ) memory[length++] = tmp[--n];
    __nul_term();
    return true;
  }

  inline sstring &
  operator+=(char ch)
  {
    __safety_check<&sstring::__size_check, except::library_error>("micron::sstring operator+=() out of memory", static_cast<size_type>(1));

    memory[length++] = ch;
    __nul_term();
    return *this;
  };

  inline sstring &
  operator+=(const buffer &data)
  {
    __safety_check<&sstring::__size_check, except::library_error>("micron::sstring operator+=() out of memory", data.size());

    micron::memcpy(&memory[length], &data, data.size());
    length += data.size();
    __nul_term();
    return *this;
  };

  template<size_type M>
  inline sstring &
  operator+=(const char (&data)[M])
  {
    return append_null(data);
  };

  template<typename F = T>
  inline sstring &
  operator+=(const F *&data)
  {
    const size_type n = micron::strlen(data);
    __safety_check<&sstring::__size_check, except::library_error>("micron::sstring operator+=() out of memory", n);
    micron::memmove(memory + length, data, n);
    length += n;
    __nul_term();
    return *this;
  };

  template<typename R>
  inline sstring
  operator-(const R &rhs) const
  {
    sstring out(*this);
    out.remove_all(rhs);
    return out;
  };

  template<typename R>
  inline sstring &
  operator-=(const R &rhs)
  {
    return remove_all(rhs);
  };

  template<size_type K>
  inline sstring<N * K, T, Sf>
  times() const
  {
    static_assert(K >= 1, "micron::sstring::times<K>() requires K >= 1");
    static_assert(K == 1 || N <= (~static_cast<size_type>(0)) / K, "micron::sstring::times<K>() capacity overflow");
    sstring<N * K, T, Sf> out;
    for ( size_type k = 0; k < K; ++k ) micron::memcpy(&out.memory[k * length], &memory[0], length);
    out._buf_set_length(length * K);
    return out;
  };

  template<typename I>
    requires micron::integral<I> && (!micron::is_pointer_v<I>)
  inline sstring
  operator*(I n) const
  {
    sstring out;
    if ( n > 0 ) {
      out.append(*this);
      out *= n;
    }
    return out;
  };

  template<typename I>
    requires micron::integral<I> && (!micron::is_pointer_v<I>)
  inline sstring &
  operator*=(I n)
  {
    if constexpr ( Sf && sizeof(I) > sizeof(size_type) ) {
      if ( length && n > 0 && static_cast<micron::make_unsigned_t<I>>(n) > npos )
        exc<except::library_error>("micron::sstring repeat() result exceeds capacity");
    }
    return repeat(n < 1 ? 0 : static_cast<size_type>(n));
  };

  template<typename R>
  inline sstring
  operator/(R &&rhs) const
  {
    sstring out(*this);
    out += static_cast<R &&>(rhs);
    return out;
  };

  template<typename R>
  inline sstring &
  operator/=(R &&rhs)
  {
    return (*this) += static_cast<R &&>(rhs);
  };

  template<typename R>
    requires requires(const R &__r) { __as_key(__r); }
  inline sstring
  operator^(const R &rhs) const
  {
    sstring out(*this);
    const __bspan k = __as_key(rhs);
    micron::simd::xor_bytes_cycle(reinterpret_cast<byte *>(&out.memory[0]), reinterpret_cast<const byte *>(&memory[0]), length * sizeof(T),
                                  k.p, k.n);
    return out;
  };

  template<typename R>
    requires requires(const R &__r) { __as_key(__r); }
  inline sstring &
  operator^=(const R &rhs)
  {
    const __bspan k = __as_key(rhs);
    micron::simd::xor_bytes_cycle(reinterpret_cast<byte *>(&memory[0]), reinterpret_cast<const byte *>(&memory[0]), length * sizeof(T), k.p,
                                  k.n);
    return *this;
  };

  template<typename R>
    requires requires(const R &__r) { __as_key(__r); }
  inline sstring
  operator&(const R &rhs) const
  {
    sstring out(*this);
    const __bspan k = __as_key(rhs);
    micron::simd::and_bytes_cycle(reinterpret_cast<byte *>(&out.memory[0]), reinterpret_cast<const byte *>(&memory[0]), length * sizeof(T),
                                  k.p, k.n);
    return out;
  };

  template<typename R>
    requires requires(const R &__r) { __as_key(__r); }
  inline sstring &
  operator&=(const R &rhs)
  {
    const __bspan k = __as_key(rhs);
    micron::simd::and_bytes_cycle(reinterpret_cast<byte *>(&memory[0]), reinterpret_cast<const byte *>(&memory[0]), length * sizeof(T), k.p,
                                  k.n);
    return *this;
  };

  template<typename R>
    requires requires(const R &__r) { __as_key(__r); }
  inline sstring
  operator|(const R &rhs) const
  {
    sstring out(*this);
    const __bspan k = __as_key(rhs);
    micron::simd::or_bytes_cycle(reinterpret_cast<byte *>(&out.memory[0]), reinterpret_cast<const byte *>(&memory[0]), length * sizeof(T),
                                 k.p, k.n);
    return out;
  };

  template<typename R>
    requires requires(const R &__r) { __as_key(__r); }
  inline sstring &
  operator|=(const R &rhs)
  {
    const __bspan k = __as_key(rhs);
    micron::simd::or_bytes_cycle(reinterpret_cast<byte *>(&memory[0]), reinterpret_cast<const byte *>(&memory[0]), length * sizeof(T), k.p,
                                 k.n);
    return *this;
  };

  template<size_type M = N, typename F = T, bool X = Sf>
  inline sstring<M, F>
  substr(usize pos = 0, usize cnt = npos) const
  {
    if ( cnt == npos ) cnt = (pos < length) ? (length - pos) : 0;

    __safety_check<&sstring::__range_pos_cnt, except::library_error>("micron::sstring substr() invalid range", static_cast<size_type>(pos),
                                                                     static_cast<size_type>(cnt));

    if ( cnt >= M ) exc<except::library_error>("micron::sstring substr() result too large for target.");

    sstring<M, F, X> buf;
    micron::memcpy(&buf.data()[0], &memory[pos], cnt);
    buf.set_size(cnt);
    return buf;
  };

  template<size_type M = N, typename F = T, bool X = Sf>
  inline sstring<M, F>
  substr(const_iterator _start, const_iterator _end = nullptr) const
  {
    if ( _end == nullptr ) _end = cend();

    __safety_check<&sstring::__iter_substr_check, except::library_error>("micron::sstring substr() invalid range", _start, _end);

    size_type len = static_cast<size_type>(_end - _start);

    if ( len >= M ) exc<except::library_error>("micron::sstring substr() result too large for target.");

    sstring<M, F, X> buf;
    micron::memcpy(&buf.data()[0], _start, len);
    buf.set_size(len);
    return buf;
  };

  template<typename I>
    requires micron::convertible_to<I, size_type> && micron::integral<I> && (!micron::is_pointer_v<I>)
  inline sstring &
  truncate(I n)
  {
    if ( static_cast<size_type>(n) >= length ) return *this;
    if ( static_cast<size_type>(n) > N ) n = N;
    micron::typeset<T>(&memory[static_cast<size_type>(n)], 0x0, length - static_cast<size_type>(n));
    length = n;
    return *this;
  }

  inline sstring &
  truncate(iterator itr)
  {
    __safety_check<&sstring::__iterator_check, except::library_error>("micron::sstring truncate() iterator out of range", itr);

    if ( itr >= end() ) return *this;

    size_type n = static_cast<size_type>(itr - begin());
    micron::typeset<T>(&memory[n], 0x0, length - n);
    length = n;
    return *this;
  }

  inline sstring &
  truncate(const_iterator itr)
  {
    __safety_check<&sstring::__iterator_check, except::library_error>("micron::sstring truncate() iterator out of range", itr);

    if ( itr >= cend() ) return *this;

    size_type n = static_cast<size_type>(itr - cbegin());
    micron::typeset<T>(&memory[n], 0x0, length - n);
    length = n;
    return *this;
  }

  explicit inline
  operator bool() const noexcept
  {
    return !empty();
  }

  explicit constexpr
  operator const char *() const
  {
    return c_str();
  }

  template<is_string S>
  inline bool
  operator==(const S &str) const
  {
    using F = typename S::value_type;
    if constexpr ( sizeof(F) != sizeof(T) )
      return length == micron::string_len(str) && __impl::__equal_units(memory, reinterpret_cast<const F *>(str.c_str()), length);
    return __lexcmp(memory, length, reinterpret_cast<const T *>(str.c_str()), micron::string_len(str)) == 0;
  }

  template<is_string S>
  inline bool
  operator!=(const S &str) const
  {
    return !operator==(str);
  }

  inline bool
  operator==(const T *data) const
  {
    __safety_check<&sstring::__null_check, except::library_error>("micron::sstring operator==() null pointer",
                                                                  static_cast<const void *>(data));
    return __lexcmp(memory, length, data, micron::strlen(data)) == 0;
  }

  inline bool
  operator!=(const T *data) const
  {
    __safety_check<&sstring::__null_check, except::library_error>("micron::sstring operator!=() null pointer",
                                                                  static_cast<const void *>(data));
    return __lexcmp(memory, length, data, micron::strlen(data)) != 0;
  }

  inline bool
  operator<(const T *data) const
  {
    __safety_check<&sstring::__null_check, except::library_error>("micron::sstring operator<() null pointer",
                                                                  static_cast<const void *>(data));
    return __lexcmp(memory, length, data, micron::strlen(data)) < 0;
  }

  inline bool
  operator>(const T *data) const
  {
    __safety_check<&sstring::__null_check, except::library_error>("micron::sstring operator>() null pointer",
                                                                  static_cast<const void *>(data));
    return __lexcmp(memory, length, data, micron::strlen(data)) > 0;
  }

  inline bool
  operator<=(const T *data) const
  {
    __safety_check<&sstring::__null_check, except::library_error>("micron::sstring operator<=() null pointer",
                                                                  static_cast<const void *>(data));
    return __lexcmp(memory, length, data, micron::strlen(data)) <= 0;
  }

  inline bool
  operator>=(const T *data) const
  {
    __safety_check<&sstring::__null_check, except::library_error>("micron::sstring operator>=() null pointer",
                                                                  static_cast<const void *>(data));
    return __lexcmp(memory, length, data, micron::strlen(data)) >= 0;
  }

  template<typename F = T, size_type M>
  inline bool
  operator==(const F (&data)[M]) const
  {
    return __lexcmp(memory, length, reinterpret_cast<const T *>(&data[0]), M - 1) == 0;
  }

  template<typename F = T, size_type M>
  inline bool
  operator!=(const F (&data)[M]) const
  {
    return __lexcmp(memory, length, reinterpret_cast<const T *>(&data[0]), M - 1) != 0;
  }

  template<typename F = T, size_type M>
  inline bool
  operator<(const F (&data)[M]) const
  {
    return __lexcmp(memory, length, reinterpret_cast<const T *>(&data[0]), M - 1) < 0;
  }

  template<typename F = T, size_type M>
  inline bool
  operator>(const F (&data)[M]) const
  {
    return __lexcmp(memory, length, reinterpret_cast<const T *>(&data[0]), M - 1) > 0;
  }

  template<typename F = T, size_type M>
  inline bool
  operator<=(const F (&data)[M]) const
  {
    return __lexcmp(memory, length, reinterpret_cast<const T *>(&data[0]), M - 1) <= 0;
  }

  template<typename F = T, size_type M>
  inline bool
  operator>=(const F (&data)[M]) const
  {
    return __lexcmp(memory, length, reinterpret_cast<const T *>(&data[0]), M - 1) >= 0;
  }

  template<size_type M, typename F = T, bool X = Sf>
    requires(sizeof(F) == sizeof(T))
  inline bool
  operator==(const sstring<M, F, X> &data) const
  {
    return __lexcmp(memory, length, reinterpret_cast<const T *>(data.memory), data.length) == 0;
  }

  template<size_type M, typename F = T, bool X = Sf>
    requires(sizeof(F) == sizeof(T))
  inline bool
  operator!=(const sstring<M, F, X> &data) const
  {
    return __lexcmp(memory, length, reinterpret_cast<const T *>(data.memory), data.length) != 0;
  }

  template<size_type M, typename F = T, bool X = Sf>
    requires(sizeof(F) == sizeof(T))
  inline bool
  operator<(const sstring<M, F, X> &data) const
  {
    return __lexcmp(memory, length, reinterpret_cast<const T *>(data.memory), data.length) < 0;
  }

  template<size_type M, typename F = T, bool X = Sf>
    requires(sizeof(F) == sizeof(T))
  inline bool
  operator>(const sstring<M, F, X> &data) const
  {
    return __lexcmp(memory, length, reinterpret_cast<const T *>(data.memory), data.length) > 0;
  }

  template<size_type M, typename F = T, bool X = Sf>
    requires(sizeof(F) == sizeof(T))
  inline bool
  operator<=(const sstring<M, F, X> &data) const
  {
    return __lexcmp(memory, length, reinterpret_cast<const T *>(data.memory), data.length) <= 0;
  }

  template<size_type M, typename F = T, bool X = Sf>
    requires(sizeof(F) == sizeof(T))
  inline bool
  operator>=(const sstring<M, F, X> &data) const
  {
    return __lexcmp(memory, length, reinterpret_cast<const T *>(data.memory), data.length) >= 0;
  }
};

};      // namespace micron
