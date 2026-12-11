#pragma once

#if defined(_WIN32) && defined(_MSC_VER) && !defined(DSE_STATIC)
#  if defined(VST3HOST_BUILD)
#    define VST3HOST_EXPORT __declspec(dllexport)
#  else
#    define VST3HOST_EXPORT __declspec(dllimport)
#  endif
#else
#  define VST3HOST_EXPORT
#endif
