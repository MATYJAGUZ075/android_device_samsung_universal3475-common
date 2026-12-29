#pragma once
#include <cutils/properties.h>

static inline bool osi_property_get_bool(const char* key, bool def) {
  return property_get_bool(key, def);
}
