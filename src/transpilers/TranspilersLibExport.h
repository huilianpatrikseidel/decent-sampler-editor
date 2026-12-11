#pragma once

#if defined(_WIN32) && defined(_MSC_VER) && !defined(DSE_STATIC)
#  if defined(TRANSPILERSLIB_BUILD)
#    define TRANSPILERSLIB_EXPORT __declspec(dllexport)
#  else
#    define TRANSPILERSLIB_EXPORT __declspec(dllimport)
#  endif
#else
#  define TRANSPILERSLIB_EXPORT
#endif
