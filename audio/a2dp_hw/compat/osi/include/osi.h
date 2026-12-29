#pragma once
#include <errno.h>
#define UNUSED_ATTR __attribute__((unused))
#define INVALID_FD (-1)
#define OSI_NO_INTR(fn) \
  do {                  \
  } while ((fn) == -1 && errno == EINTR)
