#include "osi_compat.h"

#include <errno.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <log/log.h>

int osi_socket_local_client_connect(int fd, const char *path, int namespace, int type) {
    struct sockaddr_un addr;
    memset(&addr, 0, sizeof(addr));
    addr.sun_family = AF_LOCAL;
    strncpy(addr.sun_path, path, sizeof(addr.sun_path) - 1);

    if (connect(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        ALOGE("failed to connect to %s: %s", path, strerror(errno));
        return -1;
    }
    return 0;
}

int osi_property_get_bool(const char *prop, bool default_value) {
    char value[PROPERTY_VALUE_MAX];
    int len = __system_property_get(prop, value);
    if (len <= 0) return default_value;
    return (value[0] == '1' || value[0] == 'y' || value[0] == 'Y' ||
            value[0] == 't' || value[0] == 'T');
}
