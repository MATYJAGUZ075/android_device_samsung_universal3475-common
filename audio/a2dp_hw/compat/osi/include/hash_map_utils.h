#pragma once
#include <string>
#include <unordered_map>

// "clave1=valor1;clave2=valor2" -> mapa (equivalente al de libosi)
static inline std::unordered_map<std::string, std::string>
hash_map_utils_new_from_string_params(const char* params) {
  std::unordered_map<std::string, std::string> map;
  if (params == nullptr) return map;
  const std::string s(params);
  size_t start = 0;
  while (start < s.size()) {
    size_t end = s.find(';', start);
    if (end == std::string::npos) end = s.size();
    const std::string pair = s.substr(start, end - start);
    const size_t eq = pair.find('=');
    if (!pair.empty() && eq != 0) {
      map[pair.substr(0, eq)] =
          (eq == std::string::npos) ? "" : pair.substr(eq + 1);
    }
    start = end + 1;
  }
  return map;
}
