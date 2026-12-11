#pragma once

#if defined(_WIN32) && defined(_MSC_VER) && !defined(DSE_STATIC)
#  if defined(CORELIB_BUILD)
#    define CORELIB_EXPORT __declspec(dllexport)
#  else
#    define CORELIB_EXPORT __declspec(dllimport)
#  endif
#else
#  define CORELIB_EXPORT
#endif
