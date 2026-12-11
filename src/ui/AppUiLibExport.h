#pragma once

#if defined(_WIN32) && defined(_MSC_VER) && !defined(DSE_STATIC)
#  if defined(APPUILIB_BUILD)
#    define APPUILIB_EXPORT __declspec(dllexport)
#  else
#    define APPUILIB_EXPORT __declspec(dllimport)
#  endif
#else
#  define APPUILIB_EXPORT
#endif
