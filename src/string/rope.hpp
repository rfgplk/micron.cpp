//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#pragma once

#include "../concepts.hpp"
#include "../memory/actions.hpp"
#include "../memory/addr.hpp"
#include "../memory/allocation/resources.hpp"
#include "../memory/memory.hpp"
#include "../memory/new.hpp"
#include "../memory_block.hpp"

#include "../except.hpp"
#include "../tags.hpp"
#include "../type_traits.hpp"
#include "../types.hpp"

#include "../algorithm/memory.hpp"
#include "../simd/bitwise.hpp"
#include "../simd/intrin.hpp"
#include "../simd/strings.hpp"
#include "../slice.hpp"

#include "unitypes.hpp"

namespace micron
{

//^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^^
// rope is a persistent immutable string implemented as a balanced binary tree (rope, get it?) with refcounted nodes
//
// leaf nodes hold contiguous character segments (up to __max_leaf bytes)
// internal nodes store total subtree length

constexpr const char __rope_null_str[1] = "";
constexpr const wide __rope_null_wstr[1] = L"";
constexpr const unicode32 __rope_null_u32str[1] = U"";

template<is_scalar_literal T = schar, bool Sf = true> class rope
{
public:
  static constexpr usize npos = ~usize(0);

  using category_type = string_tag;
  using mutability_type = immutable_tag;
  using memory_type = heap_tag;
  typedef T value_type;
  typedef usize size_type;
  typedef const T &reference;
  typedef const T &ref;
  typedef const T &const_reference;
  typedef const T &const_ref;
  typedef const T *pointer;
  typedef const T *const_pointer;

private:
  // maximum size of each leaf
  static constexpr usize __max_leaf = 256;

  //  64-bit
  //    [0]   left        (nullptr for leaf)
  //    [8]   right       (nullptr for leaf)
  //    [16]  refs
  //    [20]  pad
  //    [24]  __length    (total chars in subtree)
  //    [32]  T data[]    (leaf only, variable length)

  struct __node {
    __node *left;
    __node *right;
    mutable u32 refs;
    usize __length;
  };

  static_assert(alignof(__node) >= alignof(T), "node alignment must satisfy T alignment");

  struct __node_stack {
    static constexpr usize __sbo = 64;
    const __node *__inl[__sbo];
    const __node **__heap;      // nullptr while using __inl
    usize __cap;
    usize __sz;

    __node_stack() noexcept : __heap(nullptr), __cap(__sbo), __sz(0) { }

    ~__node_stack() noexcept
    {
      if ( __heap ) abc::dealloc(reinterpret_cast<byte *>(__heap));
    }

    const __node **
    __buf() noexcept
    {
      return __heap ? __heap : __inl;
    }

    const __node *const *
    __buf() const noexcept
    {
      return __heap ? __heap : __inl;
    }

    void
    __grow()
    {
      usize ncap = __cap * 2;
      auto *nb = reinterpret_cast<const __node **>(abc::alloc(ncap * sizeof(const __node *)));
      if ( !nb ) [[unlikely]]
        exc<except::memory_error>("micron::rope walker stack out of memory");
      const __node **src = __buf();
      for ( usize i = 0; i < __sz; ++i ) nb[i] = src[i];
      if ( __heap ) abc::dealloc(reinterpret_cast<byte *>(__heap));
      __heap = nb;
      __cap = ncap;
    }

    inline void
    push(const __node *n)
    {
      if ( __sz == __cap ) [[unlikely]]
        __grow();
      __buf()[__sz++] = n;
    }

    inline const __node *
    pop() noexcept
    {
      return __buf()[--__sz];
    }

    inline bool
    empty() const noexcept
    {
      return __sz == 0;
    }

    __node_stack(const __node_stack &o) : __heap(nullptr), __cap(__sbo), __sz(0) { __copy_from(o); }

    __node_stack &
    operator=(const __node_stack &o)
    {
      if ( this != &o ) [[likely]] {
        if ( __heap ) abc::dealloc(reinterpret_cast<byte *>(__heap));
        __heap = nullptr;
        __cap = __sbo;
        __sz = 0;
        __copy_from(o);
      }
      return *this;
    }

    __node_stack(__node_stack &&o) noexcept : __heap(o.__heap), __cap(o.__cap), __sz(o.__sz)
    {
      if ( !__heap )
        for ( usize i = 0; i < __sz; ++i ) __inl[i] = o.__inl[i];
      o.__heap = nullptr;
      o.__cap = __sbo;
      o.__sz = 0;
    }

    __node_stack &
    operator=(__node_stack &&o) noexcept
    {
      if ( this != &o ) [[likely]] {
        if ( __heap ) abc::dealloc(reinterpret_cast<byte *>(__heap));
        __heap = o.__heap;
        __cap = o.__cap;
        __sz = o.__sz;
        if ( !__heap )
          for ( usize i = 0; i < __sz; ++i ) __inl[i] = o.__inl[i];
        o.__heap = nullptr;
        o.__cap = __sbo;
        o.__sz = 0;
      }
      return *this;
    }

  private:
    void
    __copy_from(const __node_stack &o)
    {
      if ( o.__sz > __sbo ) {
        __heap = reinterpret_cast<const __node **>(abc::alloc(o.__cap * sizeof(const __node *)));
        if ( !__heap ) [[unlikely]]
          exc<except::memory_error>("micron::rope walker stack out of memory");
        __cap = o.__cap;
      }
      const __node *const *src = o.__buf();
      const __node **dst = __buf();
      for ( usize i = 0; i < o.__sz; ++i ) dst[i] = src[i];
      __sz = o.__sz;
    }
  };

  static inline __attribute__((always_inline)) bool
  __is_leaf(const __node *n) noexcept
  {
    return n->left == nullptr;
  }

  static inline __attribute__((always_inline)) T *
  __leaf_data(__node *n) noexcept
  {
    return reinterpret_cast<T *>(reinterpret_cast<byte *>(n) + sizeof(__node));
  }

  static inline __attribute__((always_inline)) const T *
  __leaf_data(const __node *n) noexcept
  {
    return reinterpret_cast<const T *>(reinterpret_cast<const byte *>(n) + sizeof(__node));
  }

  static inline usize
  __leaf_bytes(usize len)
  {
    if ( len > (npos - sizeof(__node)) / sizeof(T) ) [[unlikely]]
      exc<except::memory_error>("micron::rope leaf size overflow");
    return sizeof(__node) + len * sizeof(T);
  }

  static inline __node *
  __alloc_node(usize bytes)
  {
    auto *n = reinterpret_cast<__node *>(abc::alloc(bytes));
    if ( !n ) [[unlikely]]
      exc<except::memory_error>("micron::rope node allocation failed");
    return n;
  }

  static inline __node *
  __make_leaf(const T *data, usize len)
  {
    return __make_leaf<T>(data, len);
  }

  template<typename F>
  static __node *
  __make_leaf(const F *data, usize len)
  {
    auto *n = __alloc_node(__leaf_bytes(len));
    n->left = nullptr;
    n->right = nullptr;
    n->refs = 1;
    n->__length = len;
    if ( len ) micron::memcpy(__leaf_data(n), data, len);
    return n;
  }

  static inline __node *
  __make_leaf_fill(T ch, usize len)
  {
    auto *n = __alloc_node(__leaf_bytes(len));
    n->left = nullptr;
    n->right = nullptr;
    n->refs = 1;
    n->__length = len;
    micron::typeset<T>(__leaf_data(n), ch, len);
    return n;
  }

  static inline __node *
  __make_leaf_concat(const __node *a, const __node *b)
  {
    if ( a->__length > npos - b->__length ) [[unlikely]]
      exc<except::memory_error>("micron::rope length overflow");
    usize total = a->__length + b->__length;
    auto *n = __alloc_node(__leaf_bytes(total));
    n->left = nullptr;
    n->right = nullptr;
    n->refs = 1;
    n->__length = total;
    micron::memcpy(__leaf_data(n), __leaf_data(a), a->__length);
    micron::memcpy(__leaf_data(n) + a->__length, __leaf_data(b), b->__length);
    return n;
  }

  static inline __node *
  __make_leaf_push(const __node *src, T ch)
  {
    usize newlen = src->__length + 1;
    auto *n = __alloc_node(__leaf_bytes(newlen));
    n->left = nullptr;
    n->right = nullptr;
    n->refs = 1;
    n->__length = newlen;
    micron::memcpy(__leaf_data(n), __leaf_data(src), src->__length);
    __leaf_data(n)[src->__length] = ch;
    return n;
  }

  static inline __node *
  __make_branch(__node *l, __node *r)
  {
    auto *n = reinterpret_cast<__node *>(abc::alloc(sizeof(__node)));
    if ( !n ) [[unlikely]] {
      __release(l);
      __release(r);
      exc<except::memory_error>("micron::rope branch allocation failed");
    }
    n->left = l;
    n->right = r;
    n->refs = 1;
    n->__length = (l ? l->__length : 0) + (r ? r->__length : 0);
    return n;
  }

  static inline __attribute__((always_inline)) __node *
  __retain(__node *n) noexcept
  {
    if ( n ) [[likely]]
      ++n->refs;
    return n;
  }

  static inline void
  __release(__node *n) noexcept
  {
    __node_stack pend;

    for ( ;; ) {
      while ( n ) {
        if ( --n->refs != 0 ) {
          n = nullptr;
          break;
        }
        if ( __is_leaf(n) ) {
          abc::dealloc(reinterpret_cast<byte *>(n));
          n = nullptr;
          break;
        }
        __node *l = n->left;
        __node *r = n->right;
        abc::dealloc(reinterpret_cast<byte *>(n));
        if ( l ) pend.push(l);
        n = r;
      }
      if ( pend.empty() ) break;
      n = const_cast<__node *>(pend.pop());
    }
  }

  // construct a balanced tree from contiguous data
  static __node *
  __build_balanced(const T *data, usize len)
  {
    return __build_balanced<T>(data, len);
  }

  template<typename F>
  static __node *
  __build_balanced(const F *data, usize len)
  {
    if ( len == 0 ) return nullptr;
    if ( len <= __max_leaf ) return __make_leaf(data, len);
    usize mid = len / 2;
    __node *left = __build_balanced(data, mid);
    __node *right = __build_balanced(data + mid, len - mid);
    return __make_branch(left, right);
  }

  // construct a balanced tree filled with ch
  static __node *
  __build_fill(T ch, usize len)
  {
    if ( len == 0 ) return nullptr;
    if ( len <= __max_leaf ) return __make_leaf_fill(ch, len);
    usize mid = len / 2;
    __node *left = __build_fill(ch, mid);
    __node *right = __build_fill(ch, len - mid);
    return __make_branch(left, right);
  }

  static __node *
  __concat(__node *l, __node *r)
  {
    if ( !l ) return r;
    if ( !r ) return l;

    // merge small leaves to prevent degenerate single-char chains
    if ( __is_leaf(l) && __is_leaf(r) && l->__length + r->__length <= __max_leaf ) {
      __node *merged = __make_leaf_concat(l, r);
      __release(l);
      __release(r);
      return merged;
    }

    return __make_branch(l, r);
  }

  // NOTE : does _NOT_ consume n
  struct __split_result {
    __node *left;
    __node *right;
  };

  struct __split_frame {
    const __node *other;      // sibling subtree to recombine with on the way back up
    bool went_left;
  };

  struct __frame_stack {
    static constexpr usize __sbo = 64;
    __split_frame __inl[__sbo];
    __split_frame *__heap;      // nullptr while using __inl
    usize __cap;
    usize __sz;

    __frame_stack() noexcept : __heap(nullptr), __cap(__sbo), __sz(0) { }

    ~__frame_stack() noexcept
    {
      if ( __heap ) abc::dealloc(reinterpret_cast<byte *>(__heap));
    }

    __frame_stack(const __frame_stack &) = delete;
    __frame_stack &operator=(const __frame_stack &) = delete;

    __split_frame *
    __buf() noexcept
    {
      return __heap ? __heap : __inl;
    }

    void
    __grow()
    {
      usize ncap = __cap * 2;
      auto *nb = reinterpret_cast<__split_frame *>(abc::alloc(ncap * sizeof(__split_frame)));
      if ( !nb ) [[unlikely]]
        exc<except::memory_error>("micron::rope split stack out of memory");
      __split_frame *src = __buf();
      for ( usize i = 0; i < __sz; ++i ) nb[i] = src[i];
      if ( __heap ) abc::dealloc(reinterpret_cast<byte *>(__heap));
      __heap = nb;
      __cap = ncap;
    }

    inline void
    push(const __node *o, bool wl)
    {
      if ( __sz == __cap ) [[unlikely]]
        __grow();
      __buf()[__sz++] = { o, wl };
    }

    inline __split_frame
    pop() noexcept
    {
      return __buf()[--__sz];
    }

    inline bool
    empty() const noexcept
    {
      return __sz == 0;
    }
  };

  static __split_result
  __split(const __node *n, usize idx)
  {
    __frame_stack frames;
    __node *L = nullptr;
    __node *R = nullptr;

    for ( ;; ) {
      if ( !n ) {
        L = nullptr;
        R = nullptr;
        break;
      }
      if ( idx == 0 ) {
        L = nullptr;
        R = __retain(const_cast<__node *>(n));
        break;
      }
      if ( idx >= n->__length ) {
        L = __retain(const_cast<__node *>(n));
        R = nullptr;
        break;
      }
      if ( __is_leaf(n) ) {
        const T *data = __leaf_data(n);
        L = __make_leaf(data, idx);
        R = __make_leaf(data + idx, n->__length - idx);
        break;
      }
      usize left_len = n->left->__length;
      if ( idx < left_len ) {
        frames.push(n->right, true);
        n = n->left;
      } else if ( idx > left_len ) {
        frames.push(n->left, false);
        idx -= left_len;
        n = n->right;
      } else {
        L = __retain(n->left);
        R = __retain(n->right);
        break;
      }
    }

    // unwind deepest-first, recombining exactly as the recursion's return path did
    while ( !frames.empty() ) {
      __split_frame f = frames.pop();
      if ( f.went_left )
        R = __concat(R, __retain(const_cast<__node *>(f.other)));
      else
        L = __concat(__retain(const_cast<__node *>(f.other)), L);
    }
    return { L, R };
  }

  static inline const T &
  __char_at(const __node *n, usize idx)
  {
    while ( !__is_leaf(n) ) {
      usize left_len = n->left->__length;
      if ( idx < left_len )
        n = n->left;
      else {
        idx -= left_len;
        n = n->right;
      }
    }
    return __leaf_data(n)[idx];
  }

  // pathcopy the right spine, extend or append the rightmost leaf
  static __node *
  __push_back_impl(const __node *n, T ch)
  {
    __node_stack lefts;      // left siblings to re-attach on the way back up
    __node *cur = nullptr;

    for ( ;; ) {
      if ( !n ) {
        cur = __make_leaf(&ch, 1);
        break;
      }
      if ( __is_leaf(n) ) {
        if ( n->__length < __max_leaf ) {
          cur = __make_leaf_push(n, ch);
        } else {
          __node *tail = __make_leaf(&ch, 1);
          cur = __make_branch(__retain(const_cast<__node *>(n)), tail);
        }
        break;
      }
      lefts.push(n->left);
      n = n->right;
    }

    while ( !lefts.empty() ) {
      __node *l = const_cast<__node *>(lefts.pop());
      cur = __make_branch(__retain(l), cur);
    }
    return cur;
  }

  // apply fn to to each leaf
  template<typename Fn>
  static bool
  __for_each_chunk(const __node *root, Fn &&fn)
  {
    if ( !root ) return true;

    __node_stack stack;      // height-robust: SBO + heap spill
    const __node *cur = root;

    for ( ;; ) {
      while ( cur && !__is_leaf(cur) ) {
        stack.push(cur);
        cur = cur->left;
      }
      if ( cur ) {
        if ( !fn(__leaf_data(cur), cur->__length) ) return false;
      }
      if ( !stack.empty() )
        cur = stack.pop()->right;
      else
        break;
    }
    return true;
  }

  static inline int
  __cmp_raw(const __node *root, usize alen, const T *b, usize blen) noexcept
  {
    const usize common = alen < blen ? alen : blen;
    usize pos = 0;
    int result = 0;

    __for_each_chunk(root, [&](const T *data, usize len) -> bool {
      usize check = len;
      if ( pos + check > common ) check = common - pos;
      if ( check ) {
        i64 d;
        if constexpr ( sizeof(T) == 1 ) {
          d = micron::memcmp<byte>(reinterpret_cast<const byte *>(data), reinterpret_cast<const byte *>(b + pos), check);
        } else {
          d = micron::simd::lexcmp_elem<T>(data, check, b + pos, check);
        }
        if ( d != 0 ) {
          result = d < 0 ? -1 : 1;
          return false;
        }
      }
      pos += check;
      return pos < common;
    });

    if ( result != 0 ) return result;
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

  template<micron::simd::__byte_op Op>
  rope
  __bitop(const __bspan &k) const
  {
    if ( __length == 0 ) return rope();
    __ensure_flat();
    if ( __length > npos / sizeof(T) ) [[unlikely]]
      exc<except::memory_error>("micron::rope bitop size overflow");
    T *tmp = reinterpret_cast<T *>(abc::alloc(__length * sizeof(T)));
    if ( !tmp ) [[unlikely]]
      exc<except::memory_error>("micron::rope bitop allocation failed");
    micron::simd::__bytes_cycle<Op>(reinterpret_cast<byte *>(tmp), reinterpret_cast<const byte *>(__flat), __length * sizeof(T), k.p, k.n);
    rope out(__build_balanced(tmp, __length), __length);
    abc::dealloc(reinterpret_cast<byte *>(tmp));
    return out;
  }

  //%%%%%%%%%%%%%%%%%%%%%%%%
  // safeties

  inline constexpr __attribute__((always_inline)) bool
  __index_check(usize n) const
  {
    return n >= __length;
  }

  inline constexpr __attribute__((always_inline)) bool
  __empty_check(void) const
  {
    return __length == 0 || __root == nullptr;
  }

  inline constexpr __attribute__((always_inline)) bool
  __valid_cnt(usize cnt) const
  {
    return cnt > micron::numeric_limits<ssize_t>::max();
  }

  inline constexpr __attribute__((always_inline)) bool
  __range_pos_cnt(usize pos, usize cnt) const
  {
    return pos > __length || (pos + cnt) > __length;
  }

  inline constexpr __attribute__((always_inline)) bool
  __null_check(const void *ptr) const
  {
    return ptr == nullptr;
  }

  inline constexpr __attribute__((always_inline)) bool
  __erase_check(usize ind, usize cnt) const
  {
    return ind > __length || cnt > __length - ind;
  }

  template<auto Fn, typename E, typename... Args>
  inline __attribute__((always_inline)) void
  __safety_check(const char *msg, Args &&...args) const
  {
    if constexpr ( Sf == true ) {
      if ( (this->*Fn)(micron::forward<Args>(args)...) ) exc<E>(msg);
    }
  }

  __node *__root;
  usize __length;
  mutable T *__flat;

  // private constructor for internal copying
  rope(__node *root, usize len) : __root(root), __length(len), __flat(nullptr) { }

  void
  __free_flat(void) const
  {
    if ( __flat ) {
      abc::dealloc(reinterpret_cast<byte *>(__flat));
      __flat = nullptr;
    }
  }

  void
  __ensure_flat(void) const
  {
    if ( __atomic_load_n(&__flat, __ATOMIC_ACQUIRE) ) return;

    if ( __length > npos / sizeof(T) - 1 ) [[unlikely]]
      exc<except::memory_error>("micron::rope flatten size overflow");
    T *buf = reinterpret_cast<T *>(abc::alloc((__length + 1) * sizeof(T)));
    if ( !buf ) [[unlikely]]
      exc<except::memory_error>("micron::rope flatten allocation failed");

    usize pos = 0;
    __for_each_chunk(__root, [&](const T *data, usize len) -> bool {
      micron::memcpy(&buf[pos], data, len);
      pos += len;
      return true;
    });
    buf[__length] = T(0);

    T *expected = nullptr;
    if ( !__atomic_compare_exchange_n(&__flat, &expected, buf, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE) ) [[unlikely]] {
      // another thread published first; drop ours and use theirs.
      abc::dealloc(reinterpret_cast<byte *>(buf));
    }
  }

public:
  class const_iterator
  {
    __node_stack __stack;
    const __node *__leaf;
    size_type __pos;
    size_type __index;      // global character index

    void
    __push_to_leftmost(const __node *n)
    {
      while ( n && !__is_leaf(n) ) {
        __stack.push(n);
        n = n->left;
      }
      __leaf = n;
      __pos = 0;
    }

  public:
    const_iterator() : __leaf(nullptr), __pos(0), __index(0) { }

    explicit const_iterator(const __node *root, size_type start_index = 0) : __leaf(nullptr), __pos(0), __index(start_index)
    {
      if ( root ) __push_to_leftmost(root);
    }

    size_type
    index(void) const
    {
      return __index;
    }

    bool
    operator==(const const_iterator &o) const
    {
      if ( !__leaf && !o.__leaf ) return true;
      return __leaf == o.__leaf && __pos == o.__pos;
    }

    bool
    operator!=(const const_iterator &o) const
    {
      return !(*this == o);
    }

    const T &
    operator*(void) const
    {
      return __leaf_data(__leaf)[__pos];
    }

    const T *
    operator->(void) const
    {
      return &__leaf_data(__leaf)[__pos];
    }

    const_iterator &
    operator++(void)
    {
      ++__index;
      if ( ++__pos < __leaf->__length ) return *this;
      if ( !__stack.empty() ) {
        const __node *parent = __stack.pop();
        __push_to_leftmost(parent->right);
      } else {
        __leaf = nullptr;
        __pos = 0;
      }
      return *this;
    }

    const_iterator
    operator++(int)
    {
      const_iterator tmp = *this;
      ++(*this);
      return tmp;
    }
  };

  using iterator = const_iterator;

  // destructor first always
  ~rope(void)
  {
    __free_flat();
    __release(__root);
  }

  rope(void) : __root(nullptr), __length(0), __flat(nullptr) { }

  constexpr rope([[maybe_unused]] const size_type n) : __root(nullptr), __length(0), __flat(nullptr) { }

  rope(size_type cnt, T ch) : __root(__build_fill(ch, cnt)), __length(cnt), __flat(nullptr) { }

  rope(const char *str) : __flat(nullptr)
  {
    size_type len = micron::strlen(str);
    __root = __build_balanced(str, len);
    __length = len;
  }

  template<size_type M, typename F> rope(const F (&str)[M]) : __flat(nullptr)
  {
    size_type len = M - 1;      // exclude null terminator
    __root = __build_balanced(str, len);
    __length = len;
  }

  // O(1) copy
  rope(const rope &o) : __root(__retain(o.__root)), __length(o.__length), __flat(nullptr) { }

  rope(rope &&o) noexcept : __root(o.__root), __length(o.__length), __flat(o.__flat)
  {
    o.__root = nullptr;
    o.__length = 0;
    o.__flat = nullptr;
  }

  template<typename F>
    requires(sizeof(F) == sizeof(T))
  rope(const rope<F> &o) : __root(__retain(reinterpret_cast<__node *>(o.__root))), __length(o.__length), __flat(nullptr)
  {
  }

  template<is_string S>
    requires(sizeof(typename S::value_type) == sizeof(T))
  rope(const S &o) : __flat(nullptr)
  {
    const usize n = micron::string_len(o);
    __root = __build_balanced(reinterpret_cast<const typename S::value_type *>(o.c_str()), n);
    __length = n;
  }

  template<is_container C>
    requires(sizeof(typename C::value_type) == sizeof(T))
  rope(const C &o) : __flat(nullptr)
  {
    __root = __build_balanced(reinterpret_cast<const T *>(o.data()), o.size());
    __length = o.size();
  }

  rope(const T *restrict __start, const T *__end) : __flat(nullptr)
  {
    if ( __start >= __end ) {
      __root = nullptr;
      __length = 0;
      return;
    }
    size_type len = static_cast<size_type>(__end - __start);
    __root = __build_balanced(__start, len);
    __length = len;
  }

  rope &
  operator=(const rope &o)
  {
    if ( this != &o ) [[likely]] {
      __free_flat();
      __release(__root);
      __root = __retain(o.__root);
      __length = o.__length;
    }
    return *this;
  }

  rope &
  operator=(rope &&o) noexcept
  {
    if ( this != &o ) [[likely]] {
      __free_flat();
      __release(__root);
      __root = o.__root;
      __length = o.__length;
      __flat = o.__flat;
      o.__root = nullptr;
      o.__length = 0;
      o.__flat = nullptr;
    }
    return *this;
  }

  template<size_type M, typename F = T>
  rope &
  operator=(const F (&str)[M])
  {
    __node *next = __build_balanced(str, M - 1);
    __free_flat();
    __release(__root);
    __root = next;
    __length = M - 1;
    return *this;
  }

  chunk<byte>
  operator*(void)
  {
    __ensure_flat();
    return { reinterpret_cast<byte *>(__flat), __length };
  }

  inline bool
  operator!(void) const
  {
    return empty();
  }

  bool
  empty(void) const
  {
    return __length == 0;
  }

  size_type
  size(void) const
  {
    return __length;
  }

  size_type
  len(void) const
  {
    return __length;
  }

  size_type
  max_size(void) const
  {
    return __length;
  }

  size_type
  capacity() const noexcept
  {
    return __length;
  }

  const T *
  data(void) const
  {
    __ensure_flat();
    return __flat;
  }

  const T *
  cdata(void) const
  {
    return data();
  }

  inline const char *
  c_str(void) const
  {
    if ( !__root ) return __rope_null_str;
    __ensure_flat();
    return reinterpret_cast<const char *>(__flat);
  }

  template<typename U = T>
    requires(sizeof(U) == sizeof(wide))
  inline const wide *
  w_str(void) const
  {
    if ( !__root ) return __rope_null_wstr;
    __ensure_flat();
    return reinterpret_cast<const wide *>(__flat);
  }

  template<typename U = T>
    requires(sizeof(U) == sizeof(unicode32))
  inline const unicode32 *
  uni_str(void) const
  {
    if ( !__root ) return __rope_null_u32str;
    __ensure_flat();
    return reinterpret_cast<const unicode32 *>(__flat);
  }

  inline slice<T>
  into_chars(void) const
  {
    __ensure_flat();
    return slice<T>(&__flat[0], &__flat[__length]);      // was slice<const T>: violates slice's is_movable_object<T>
  }

  inline slice<byte>
  into_bytes(void) const
  {
    __ensure_flat();
    return slice<byte>(reinterpret_cast<const byte *>(&__flat[0]), reinterpret_cast<const byte *>(&__flat[__length]));
  }

  inline rope
  clone(void) const
  {
    return rope(*this);
  }

  template<typename F>
  inline F
  clone(void) const
  {
    return F(*this);
  }

  rope
  flatten(void) const
  {
    if ( !__root ) return rope();
    __ensure_flat();
    return rope(__build_balanced(__flat, __length), __length);
  }

  inline const T &
  front(void) const
  {
    __safety_check<&rope::__empty_check, except::library_error>("micron::rope front() on empty rope");
    return __char_at(__root, 0);
  }

  inline const T &
  back(void) const
  {
    __safety_check<&rope::__empty_check, except::library_error>("micron::rope back() on empty rope");
    return __char_at(__root, __length - 1);
  }

  inline const T &
  at(const size_type n) const
  {
    __safety_check<&rope::__index_check, except::library_error>("micron::rope at() out of range", n);
    return __char_at(__root, n);
  }

  inline T
  operator[](const size_type n) const
  {
    __safety_check<&rope::__index_check, except::library_error>("micron::rope operator[] out of range", n);
    return __char_at(__root, n);
  }

  template<typename F>
  size_type
  find(F ch, size_type pos = 0) const
  {
    if ( !__root || pos >= __length ) return npos;
    size_type idx = 0;
    size_type result = npos;

    __for_each_chunk(__root, [&](const T *data, size_type len) -> bool {
      const size_type start = (pos > idx) ? pos - idx : 0;
      if ( start < len ) {
        const size_type scan_len = len - start;
        size_type r;
        if constexpr ( sizeof(T) == 1 ) {
#if defined(__micron_x86_avx2)
          r = micron::simd::find_first_set_256(data + start, scan_len, static_cast<char>(ch));
#else
          r = micron::simd::find_first_set_128(data + start, scan_len, static_cast<char>(ch));
#endif
        } else {
          r = micron::simd::find_first_elem<T>(data + start, scan_len, static_cast<T>(ch));
        }
        if ( r < scan_len ) {
          result = idx + start + r;
          return false;
        }
      }
      idx += len;
      return true;
    });

    return result;
  }

  inline size_type
  find_substr(const T *needle, size_type needle_len, size_type pos = 0) const
  {
    if ( needle_len == 0 || needle_len > __length ) return npos;
    if ( pos > __length - needle_len ) return npos;
    __ensure_flat();
    if constexpr ( sizeof(T) != 1 ) {
      const size_type rr = micron::simd::find_substr_elem<T>(__flat + pos, __length - pos, needle, needle_len);
      return rr == (__length - pos) ? npos : pos + rr;
    }
    auto *r = micron::memmem<byte>(reinterpret_cast<const byte *>(__flat + pos), __length - pos, reinterpret_cast<const byte *>(needle),
                                   needle_len);
    return r == nullptr ? npos : static_cast<size_type>(reinterpret_cast<const T *>(r) - __flat);
  }

  template<typename F>
  size_type
  find(const rope<F> &str, size_type pos = 0) const
  {
    if ( str.empty() ) return npos;
    return __impl::__string_find(*this, str.data(), str.size(), pos);
  }

  const_iterator
  begin(void) const
  {
    return const_iterator(__root);
  }

  const_iterator
  end(void) const
  {
    return const_iterator();
  }

  const_iterator
  cbegin(void) const
  {
    return const_iterator(__root);
  }

  const_iterator
  cend(void) const
  {
    return const_iterator();
  }

  const_iterator
  last(void) const
  {
    // NOTE: prefer back() for accessing the last element
    return const_iterator(__root, __length > 0 ? __length - 1 : 0);
  }

  rope
  clear(void) const
  {
    return rope();
  }

  rope
  fast_clear(void) const
  {
    return rope();
  }

  template<typename F = T>
  rope
  push_back(F ch) const
  {
    __node *nr = __push_back_impl(__root, static_cast<T>(ch));
    return rope(nr, __length + 1);
  }

  template<typename F = T, size_type M>
  rope
  push_back(const F (&str)[M]) const
  {
    size_type len = M - 1;
    if ( len == 0 ) return *this;
    __node *leaf = __make_leaf(str, len);
    return rope(__concat(__retain(__root), leaf), __length + len);
  }

  template<typename F = T>
  rope
  push_back(const rope<F> &o) const
  {
    if ( o.empty() ) return *this;
    return rope(__concat(__retain(__root), __retain(o.__root)), __length + o.__length);
  }

  rope
  pop_back(void) const
  {
    if ( __length == 0 ) return rope();
    auto [left, right] = __split(__root, __length - 1);
    __release(right);
    return rope(left, __length - 1);
  }

  inline rope
  append(const buffer &f, size_type n) const
  {
    if ( n == 0 ) return *this;
    if constexpr ( Sf )
      if ( n > f.size() ) exc<except::library_error>("micron::rope append() source too short");
    __node *leaf = __build_balanced(f.data(), n);
    return rope(__concat(__retain(__root), leaf), __length + n);
  }

  template<typename F>
  inline rope
  append(const slice<F> &f, size_type n) const
  {
    if ( n == 0 ) return *this;
    if constexpr ( Sf )
      if ( n > f.size() ) exc<except::library_error>("micron::rope append() source too short");
    __node *leaf = __build_balanced(f.data(), n);
    return rope(__concat(__retain(__root), leaf), __length + n);
  }

  template<typename F>
  inline rope
  append(const F *f, size_type n) const
  {
    if ( n == 0 ) return *this;
    size_type len = n - 1;      // match hstring convention (includes null)
    __node *leaf = __build_balanced(f, len);
    return rope(__concat(__retain(__root), leaf), __length + len);
  }

  template<typename F = T, size_type M>
  inline rope
  append(const F (&str)[M]) const
  {
    size_type len = M - 1;
    if ( len == 0 ) return *this;
    __node *leaf = __build_balanced(str, len);
    return rope(__concat(__retain(__root), leaf), __length + len);
  }

  template<typename F = T>
  inline rope
  append(const rope<F> &o) const
  {
    if ( o.empty() ) return *this;
    return rope(__concat(__retain(__root), __retain(o.__root)), __length + o.__length);
  }

  template<is_string S>
  inline rope
  append(const S &o) const
  {
    const usize n = micron::string_len(o);
    if ( n == 0 ) return *this;
    __node *leaf = __build_balanced(reinterpret_cast<const typename S::value_type *>(o.c_str()), n);
    return rope(__concat(__retain(__root), leaf), __length + n);
  }

  template<typename F = T>
  rope
  insert(size_type ind, F ch, size_type cnt = 1) const
  {
    __safety_check<&rope::__valid_cnt, except::library_error>("micron::rope insert() invalid count", cnt);

    __node *fill = __build_fill(static_cast<T>(ch), cnt);
    auto [left, right] = __split(__root, ind);
    __node *result = __concat(__concat(left, fill), right);
    return rope(result, __length + cnt);
  }

  template<typename F = T, size_type M>
  rope
  insert(size_type ind, const F (&str)[M], size_type cnt = 1) const
  {
    __safety_check<&rope::__valid_cnt, except::library_error>("micron::rope insert() invalid count", cnt);

    size_type str_len = M - 1;
    if ( str_len != 0 && cnt > npos / str_len ) [[unlikely]]
      exc<except::memory_error>("micron::rope insert() size overflow");
    size_type total = str_len * cnt;
    if ( total == 0 ) return *this;

    // build the insertion payload (repeat str cnt times)
    __node *payload = nullptr;
    for ( size_type i = 0; i < cnt; ++i ) {
      __node *seg = __make_leaf(str, str_len);
      payload = payload ? __concat(payload, seg) : seg;
    }

    auto [left, right] = __split(__root, ind);
    __node *result = __concat(__concat(left, payload), right);
    return rope(result, __length + total);
  }

  template<typename F = T>
  rope
  insert(size_type ind, const rope<F> &o) const
  {
    if ( o.empty() ) return *this;
    auto [left, right] = __split(__root, ind);
    __node *result = __concat(__concat(left, __retain(o.__root)), right);
    return rope(result, __length + o.__length);
  }

  template<is_string S>
  rope
  insert(size_type ind, const S &o) const
  {
    const usize n = micron::string_len(o);
    if ( n == 0 ) return *this;
    __node *seg = __build_balanced(reinterpret_cast<const typename S::value_type *>(o.c_str()), n);
    auto [left, right] = __split(__root, ind);
    __node *result = __concat(__concat(left, seg), right);
    return rope(result, __length + n);
  }

  template<typename F = T>
  rope
  insert(const_iterator itr, F ch, size_type cnt = 1) const
  {
    return insert(itr.index(), ch, cnt);
  }

  template<typename F = T, size_type M>
  rope
  insert(const_iterator itr, const F (&str)[M], size_type cnt = 1) const
  {
    return insert(itr.index(), str, cnt);
  }

  template<typename F = T>
  rope
  insert(const_iterator itr, const rope<F> &o) const
  {
    return insert(itr.index(), o);
  }

  template<is_string S>
  rope
  insert(const_iterator itr, const S &o) const
  {
    return insert(itr.index(), o);
  }

  template<typename F = T, typename I = size_type>
    requires micron::is_arithmetic_v<I>
  rope
  erase(I __ind, size_type cnt = 1) const
  {
    size_type ind = static_cast<size_type>(__ind);

    __safety_check<&rope::__valid_cnt, except::library_error>("micron::rope erase() invalid count", cnt);
    __safety_check<&rope::__erase_check, except::library_error>("micron::rope erase() out of range", ind, cnt);

    if ( cnt == 0 ) return *this;

    auto [left, rest] = __split(__root, ind);
    auto [removed, right] = __split(rest ? rest : nullptr, cnt);
    __release(rest);
    __release(removed);
    __node *result = __concat(left, right);
    return rope(result ? result : nullptr, __length - cnt);
  }

  template<typename F = T>
  rope
  erase(const_iterator itr, size_type cnt = 1) const
  {
    return erase(itr.index(), cnt);
  }

  template<typename F = T>
  rope
  substr(size_type pos = 0, size_type cnt = npos) const
  {
    if ( cnt == npos ) cnt = (pos <= __length) ? __length - pos : 0;

    __safety_check<&rope::__range_pos_cnt, except::library_error>("micron::rope substr() invalid range", pos, cnt);

    if ( pos == 0 && cnt == __length ) return *this;

    auto [left, rest] = __split(__root, pos);
    auto [sub, right] = __split(rest, cnt);
    __release(left);
    __release(rest);
    __release(right);
    return rope(sub, cnt);
  }

  template<typename F = T>
  rope
  substr(const_iterator _start, const_iterator _end) const
  {
    size_type pos = _start.index();
    size_type end_pos = _end.index();
    if ( end_pos <= pos ) return rope();
    return substr(pos, end_pos - pos);
  }

  template<typename F = T, typename I = size_type>
    requires micron::is_arithmetic_v<I>
  rope
  truncate(I n) const
  {
    size_type idx = static_cast<size_type>(n);
    if ( idx >= __length ) return *this;
    auto [left, right] = __split(__root, idx);
    __release(right);
    return rope(left, idx);
  }

  rope
  truncate(const_iterator itr) const
  {
    return truncate(itr.index());
  }

  void reserve(size_type) = delete;

  void try_reserve(size_type) const = delete;

  rope
  resize(size_type n, const T ch) const
  {
    if ( n <= __length ) return truncate(n);
    size_type fill = n - __length;
    __node *tail = __build_fill(ch, fill);
    return rope(__concat(__retain(__root), tail), n);
  }

  template<typename F = T>
  rope
  remove(const char *needle) const
  {
    __safety_check<&rope::__null_check, except::library_error>("micron::rope remove() null needle", static_cast<const void *>(needle));

    size_type needle_len = micron::strlen(needle);
    if ( needle_len == 0 || !__root ) return *this;

    size_type pos = __impl::__string_find(*this, needle, needle_len);
    if ( pos == npos ) return *this;

    return erase(pos, needle_len);
  }

  template<typename F = T>
  rope
  remove(const rope<F> &needle) const
  {
    if ( needle.empty() ) return *this;

    size_type pos = __impl::__string_find(*this, needle.data(), needle.size());
    if ( pos == npos ) return *this;

    return erase(pos, needle.size());
  }

  template<is_string S>
  rope
  remove(const S &needle) const
  {
    const usize n = micron::string_len(needle);
    if ( n == 0 ) return *this;

    size_type pos = __impl::__string_find(*this, reinterpret_cast<const typename S::value_type *>(needle.c_str()), n);
    if ( pos == npos ) return *this;

    return erase(pos, n);
  }

  template<typename F = T>
  rope
  remove_all(const char *needle) const
  {
    __safety_check<&rope::__null_check, except::library_error>("micron::rope remove_all() null needle", static_cast<const void *>(needle));

    size_type needle_len = micron::strlen(needle);
    if ( needle_len == 0 || !__root ) return *this;

    rope cur = *this;
    size_type pos = 0;
    while ( (pos = __impl::__string_find(cur, needle, needle_len, pos)) != npos ) cur = cur.erase(pos, needle_len);
    return cur;
  }

  template<typename F = T>
  rope
  remove_all(const rope<F> &needle) const
  {
    if ( needle.empty() ) return *this;

    rope cur = *this;
    size_type pos = 0;
    while ( (pos = __impl::__string_find(cur, needle.data(), needle.size(), pos)) != npos ) cur = cur.erase(pos, needle.size());
    return cur;
  }

  template<is_string S>
  rope
  remove_all(const S &needle) const
  {
    const usize n = micron::string_len(needle);
    if ( n == 0 ) return *this;

    rope cur = *this;
    size_type pos = 0;
    while ( (pos = __impl::__string_find(cur, reinterpret_cast<const typename S::value_type *>(needle.c_str()), n, pos)) != npos )
      cur = cur.erase(pos, n);
    return cur;
  }

  rope &
  operator+=(const T d)
  {
    *this = push_back(d);
    return *this;
  }

  template<typename F = T>
  rope &
  operator+=(const F *&data)
  {
    size_type len = micron::strlen(data);
    __node *leaf = __build_balanced(data, len);
    *this = rope(__concat(__retain(__root), leaf), __length + len);
    return *this;
  }

  template<typename F = T, size_type M>
  rope &
  operator+=(const F (&str)[M])
  {
    *this = append(str);
    return *this;
  }

  template<typename F = T>
  rope &
  operator+=(const rope<F> &data)
  {
    *this = append(data);
    return *this;
  }

  template<is_string S>
  rope &
  operator+=(const S &data)
  {
    *this = append(data);
    return *this;
  }

  rope &
  operator+=(const buffer &data)
  {
    *this = append(data, data.size());
    return *this;
  }

  template<typename F = T>
  rope &
  operator+=(const slice<F> &data)
  {
    __node *leaf = __build_balanced(&data[0], data.size());
    *this = rope(__concat(__retain(__root), leaf), __length + data.size());
    return *this;
  }

  template<typename R>
  rope
  operator-(const R &rhs) const
  {
    return remove_all(rhs);
  }

  template<typename R>
  rope &
  operator-=(const R &rhs)
  {
    *this = remove_all(rhs);
    return *this;
  }

  template<typename I>
    requires micron::integral<I> && (!micron::is_pointer_v<I>)
  rope
  operator*(I n) const
  {
    rope out;
    for ( I k = 0; k < n; ++k ) out = out.append(*this);
    return out;
  }

  template<typename I>
    requires micron::integral<I> && (!micron::is_pointer_v<I>)
  rope &
  operator*=(I n)
  {
    *this = (*this) * n;
    return *this;
  }

  template<typename R>
  rope
  operator/(R &&rhs) const
  {
    rope out(*this);
    out += static_cast<R &&>(rhs);
    return out;
  }

  template<typename R>
  rope &
  operator/=(R &&rhs)
  {
    return (*this) += static_cast<R &&>(rhs);
  }

  template<typename R>
    requires requires(const R &__r) { __as_key(__r); }
  rope
  operator^(const R &rhs) const
  {
    return __bitop<micron::simd::__byte_op::__xor>(__as_key(rhs));
  }

  template<typename R>
    requires requires(const R &__r) { __as_key(__r); }
  rope &
  operator^=(const R &rhs)
  {
    *this = __bitop<micron::simd::__byte_op::__xor>(__as_key(rhs));
    return *this;
  }

  template<typename R>
    requires requires(const R &__r) { __as_key(__r); }
  rope
  operator&(const R &rhs) const
  {
    return __bitop<micron::simd::__byte_op::__and>(__as_key(rhs));
  }

  template<typename R>
    requires requires(const R &__r) { __as_key(__r); }
  rope &
  operator&=(const R &rhs)
  {
    *this = __bitop<micron::simd::__byte_op::__and>(__as_key(rhs));
    return *this;
  }

  template<typename R>
    requires requires(const R &__r) { __as_key(__r); }
  rope
  operator|(const R &rhs) const
  {
    return __bitop<micron::simd::__byte_op::__or>(__as_key(rhs));
  }

  template<typename R>
    requires requires(const R &__r) { __as_key(__r); }
  rope &
  operator|=(const R &rhs)
  {
    *this = __bitop<micron::simd::__byte_op::__or>(__as_key(rhs));
    return *this;
  }

  const void *
  identity() const noexcept
  {
    return __root;
  }

  explicit inline
  operator bool() const noexcept
  {
    return !empty();
  }

  bool
  operator==(const rope &o) const
  {
    if ( __root == o.__root ) [[unlikely]]
      return true;
    if ( __length != o.__length ) return false;
    if ( __length == 0 ) return true;
    o.__ensure_flat();
    return __cmp_raw(__root, __length, o.__flat, o.__length) == 0;
  }

  bool
  operator!=(const rope &o) const
  {
    return !(*this == o);
  }

  inline bool
  operator==(const T *data) const
  {
    __safety_check<&rope::__null_check, except::library_error>("micron::rope operator==() null pointer", static_cast<const void *>(data));
    return __cmp_raw(__root, __length, data, micron::strlen(data)) == 0;
  }

  inline bool
  operator!=(const T *data) const
  {
    __safety_check<&rope::__null_check, except::library_error>("micron::rope operator!=() null pointer", static_cast<const void *>(data));
    return __cmp_raw(__root, __length, data, micron::strlen(data)) != 0;
  }

  inline bool
  operator<(const T *data) const
  {
    __safety_check<&rope::__null_check, except::library_error>("micron::rope operator<() null pointer", static_cast<const void *>(data));
    return __cmp_raw(__root, __length, data, micron::strlen(data)) < 0;
  }

  inline bool
  operator>(const T *data) const
  {
    __safety_check<&rope::__null_check, except::library_error>("micron::rope operator>() null pointer", static_cast<const void *>(data));
    return __cmp_raw(__root, __length, data, micron::strlen(data)) > 0;
  }

  inline bool
  operator<=(const T *data) const
  {
    __safety_check<&rope::__null_check, except::library_error>("micron::rope operator<=() null pointer", static_cast<const void *>(data));
    return __cmp_raw(__root, __length, data, micron::strlen(data)) <= 0;
  }

  inline bool
  operator>=(const T *data) const
  {
    __safety_check<&rope::__null_check, except::library_error>("micron::rope operator>=() null pointer", static_cast<const void *>(data));
    return __cmp_raw(__root, __length, data, micron::strlen(data)) >= 0;
  }

  template<typename F = T, size_type M>
    requires(sizeof(F) == sizeof(T))
  inline bool
  operator==(const F (&data)[M]) const
  {
    return __cmp_raw(__root, __length, reinterpret_cast<const T *>(&data[0]), M - 1) == 0;
  }

  template<typename F = T, size_type M>
    requires(sizeof(F) == sizeof(T))
  inline bool
  operator!=(const F (&data)[M]) const
  {
    return __cmp_raw(__root, __length, reinterpret_cast<const T *>(&data[0]), M - 1) != 0;
  }

  template<typename F = T, size_type M>
    requires(sizeof(F) == sizeof(T))
  inline bool
  operator<(const F (&data)[M]) const
  {
    return __cmp_raw(__root, __length, reinterpret_cast<const T *>(&data[0]), M - 1) < 0;
  }

  template<typename F = T, size_type M>
    requires(sizeof(F) == sizeof(T))
  inline bool
  operator>(const F (&data)[M]) const
  {
    return __cmp_raw(__root, __length, reinterpret_cast<const T *>(&data[0]), M - 1) > 0;
  }

  template<typename F = T, size_type M>
    requires(sizeof(F) == sizeof(T))
  inline bool
  operator<=(const F (&data)[M]) const
  {
    return __cmp_raw(__root, __length, reinterpret_cast<const T *>(&data[0]), M - 1) <= 0;
  }

  template<typename F = T, size_type M>
    requires(sizeof(F) == sizeof(T))
  inline bool
  operator>=(const F (&data)[M]) const
  {
    return __cmp_raw(__root, __length, reinterpret_cast<const T *>(&data[0]), M - 1) >= 0;
  }

  template<typename F = T>
    requires(sizeof(F) == sizeof(T))
  inline bool
  operator==(const rope<F> &data) const
  {
    if ( __root == data.__root ) [[unlikely]]
      return true;
    if ( __length != data.__length ) return false;
    data.__ensure_flat();
    return __cmp_raw(__root, __length, reinterpret_cast<const T *>(data.__flat), data.__length) == 0;
  }

  template<typename F = T>
    requires(sizeof(F) == sizeof(T))
  inline bool
  operator!=(const rope<F> &data) const
  {
    return !(*this == data);
  }

  template<typename F = T>
    requires(sizeof(F) == sizeof(T))
  inline bool
  operator<(const rope<F> &data) const
  {
    data.__ensure_flat();
    return __cmp_raw(__root, __length, reinterpret_cast<const T *>(data.__flat), data.__length) < 0;
  }

  template<typename F = T>
    requires(sizeof(F) == sizeof(T))
  inline bool
  operator>(const rope<F> &data) const
  {
    data.__ensure_flat();
    return __cmp_raw(__root, __length, reinterpret_cast<const T *>(data.__flat), data.__length) > 0;
  }

  template<typename F = T>
    requires(sizeof(F) == sizeof(T))
  inline bool
  operator<=(const rope<F> &data) const
  {
    data.__ensure_flat();
    return __cmp_raw(__root, __length, reinterpret_cast<const T *>(data.__flat), data.__length) <= 0;
  }

  template<typename F = T>
    requires(sizeof(F) == sizeof(T))
  inline bool
  operator>=(const rope<F> &data) const
  {
    data.__ensure_flat();
    return __cmp_raw(__root, __length, reinterpret_cast<const T *>(data.__flat), data.__length) >= 0;
  }

  template<is_string S>
    requires(sizeof(typename S::value_type) == sizeof(T))
  inline bool
  operator==(const S &str) const
  {
    return __cmp_raw(__root, __length, reinterpret_cast<const T *>(str.c_str()), micron::string_len(str)) == 0;
  }

  template<is_string S>
    requires(sizeof(typename S::value_type) == sizeof(T))
  inline bool
  operator!=(const S &str) const
  {
    return __cmp_raw(__root, __length, reinterpret_cast<const T *>(str.c_str()), micron::string_len(str)) != 0;
  }

  template<is_string S>
    requires(sizeof(typename S::value_type) == sizeof(T))
  inline bool
  operator<(const S &str) const
  {
    return __cmp_raw(__root, __length, reinterpret_cast<const T *>(str.c_str()), micron::string_len(str)) < 0;
  }

  template<is_string S>
    requires(sizeof(typename S::value_type) == sizeof(T))
  inline bool
  operator>(const S &str) const
  {
    return __cmp_raw(__root, __length, reinterpret_cast<const T *>(str.c_str()), micron::string_len(str)) > 0;
  }

  template<is_string S>
    requires(sizeof(typename S::value_type) == sizeof(T))
  inline bool
  operator<=(const S &str) const
  {
    return __cmp_raw(__root, __length, reinterpret_cast<const T *>(str.c_str()), micron::string_len(str)) <= 0;
  }

  template<is_string S>
    requires(sizeof(typename S::value_type) == sizeof(T))
  inline bool
  operator>=(const S &str) const
  {
    return __cmp_raw(__root, __length, reinterpret_cast<const T *>(str.c_str()), micron::string_len(str)) >= 0;
  }

  template<typename Fn>
  void
  for_each(Fn &&fn) const
  {
    __for_each_chunk(__root, [&](const T *data, size_type len) -> bool {
      for ( size_type i = 0; i < len; ++i ) fn(static_cast<const T &>(data[i]));
      return true;
    });
  }

  template<typename Fn>
  void
  for_each_chunk(Fn &&fn) const
  {
    __for_each_chunk(__root, [&](const T *data, size_type len) -> bool {
      fn(data, len);
      return true;
    });
  }

  template<is_scalar_literal F, bool> friend class rope;
};

};      // namespace micron
