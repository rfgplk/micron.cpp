//  Copyright (c) 2024- David Lucius Severus
//
//  Distributed under the Boost Software License, Version 1.0.
//  See accompanying file LICENSE_1_0.txt or copy at
//  http://www.boost.org/LICENSE_1_0.txt
#define CL_TARGET_OPENCL_VERSION 310
#define CL_ENABLE_BETA_EXTENSIONS
#define CL_ENABLE_EXPERIMENTAL_EXTENSIONS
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
#include <micron/bits/__arch.hpp>
#if __micron_has_include("va/va.h") && __micron_has_include("CL/cl_va_api_media_sharing_intel.h")
#include <CL/cl_va_api_media_sharing_intel.h>
#endif
#include <micron/opencl.hpp>
#include <stddef.h>
namespace reg = micron::cl::api;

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

#ifdef cl_intel_va_api_media_sharing
template<> struct sdk<reg::VAImageFormat> {
  using type = VAImageFormat;
};

static_assert(micron::is_same_v<reg::VASurfaceID, VASurfaceID>);
#endif

// Use nonzero fields, the largest representable version and values that
// exercise truncation at each field boundary.
constexpr bool
versions_match(cl_uint major, cl_uint minor, cl_uint patch)
{
  const cl_version version = CL_MAKE_VERSION(major, minor, patch);
  if ( reg::value::cl_make_version(major, minor, patch) != version || reg::value::cl_version_major(version) != CL_VERSION_MAJOR(version)
       || reg::value::cl_version_minor(version) != CL_VERSION_MINOR(version)
       || reg::value::cl_version_patch(version) != CL_VERSION_PATCH(version) )
    return false;
#ifdef cl_khr_extended_versioning
  if ( reg::value::cl_make_version_khr(major, minor, patch) != CL_MAKE_VERSION_KHR(major, minor, patch)
       || reg::value::cl_version_major_khr(version) != CL_VERSION_MAJOR_KHR(version)
       || reg::value::cl_version_minor_khr(version) != CL_VERSION_MINOR_KHR(version)
       || reg::value::cl_version_patch_khr(version) != CL_VERSION_PATCH_KHR(version) )
    return false;
#endif
  return true;
}

static_assert(versions_match(3, 1, 21));
static_assert(versions_match(1023, 1023, 4095));
static_assert(versions_match(1025, 1026, 4099));

#include "../../bin/opencl_sdk.inc"

int
main()
{
  return 1;
}
