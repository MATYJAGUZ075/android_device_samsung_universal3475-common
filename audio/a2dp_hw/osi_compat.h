#ifndef _OSI_COMPAT_H
#define _OSI_COMPAT_H

#include <stdint.h>
#include <sys/socket.h>

#ifdef __cplusplus
extern "C" {
#endif

int osi_socket_local_client_connect(int fd, const char *path, int namespace, int type);
int osi_property_get_bool(const char *prop, bool default_value);

#ifdef __cplusplus
}
#endif

#endif /* _OSI_COMPAT_H */
