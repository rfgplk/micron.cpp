//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#define CL_TARGET_OPENCL_VERSION 310
#define CL_ENABLE_BETA_EXTENSIONS
#define CL_USE_DEPRECATED_OPENCL_1_0_APIS
#define CL_USE_DEPRECATED_OPENCL_1_1_APIS
#define CL_USE_DEPRECATED_OPENCL_1_2_APIS
#define CL_USE_DEPRECATED_OPENCL_2_0_APIS
#define CL_USE_DEPRECATED_OPENCL_2_1_APIS
#define CL_USE_DEPRECATED_OPENCL_2_2_APIS
#include <CL/cl_egl.h>
#include <CL/cl_function_types.h>
#include <CL/cl_layer.h>
#include <CL/opencl.h>
#include <micron/gfx/opencl.hpp>
#include <stddef.h>
namespace reg = micron::gfx::opencl::api;

template<class T> struct sdk {
  using type = T;
};

template<class T> struct sdk<const T> {
  using type = const typename sdk<T>::type;
};

template<class T> struct sdk<T *> {
  using type = typename sdk<T>::type *;
};

template<class R, class... A> struct sdk<R(A...)> {
  using type = typename sdk<R>::type(typename sdk<A>::type...);
};

#include "../../bin/opencl_sdk.inc"

int
main()
{
  return 1;
}
