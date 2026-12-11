#pragma once

#if defined(_WIN32) && defined(_MSC_VER) && !defined(DSE_STATIC)
#  if defined(AUDIOENGINE_BUILD)
#    define AUDIOENGINE_EXPORT __declspec(dllexport)
#  else
#    define AUDIOENGINE_EXPORT __declspec(dllimport)
#  endif
#else
#  define AUDIOENGINE_EXPORT
#endif
