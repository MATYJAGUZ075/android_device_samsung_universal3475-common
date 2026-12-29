#pragma once
#include <errno.h>
#include <stddef.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>

#define ANDROID_SOCKET_NAMESPACE_ABSTRACT 0

// Solo espacio de nombres abstracto, que es el unico que usa este HAL.
static inline int osi_socket_local_client_connect(int fd, const char* name,
                                                  int /*namespace_id*/,
                                                  int /*type*/) {
  struct sockaddr_un addr;
  memset(&addr, 0, sizeof(addr));
  const size_t len = strlen(name);
  if (len + 1 > sizeof(addr.sun_path)) return -1;
  memcpy(addr.sun_path + 1, name, len);
  addr.sun_family = AF_LOCAL;
  const socklen_t alen = offsetof(struct sockaddr_un, sun_path) + 1 + len;
  int err;
  do {
    err = connect(fd, reinterpret_cast<struct sockaddr*>(&addr), alen);
  } while (err == -1 && errno == EINTR);
  return err < 0 ? -1 : fd;
}
