#ifndef CAPTIVEPORTAL_H
#define CAPTIVEPORTAL_H

#include <cstring>
#include <strings.h>

// While the access point is open, its DNS answers every name with the display's address, so a phone's check for the
// internet lands here, and each maker uses a host and a path of its own.
// Pure, no Arduino: test/fork/test_captive_portal.
namespace captive_portal {

// Whether a request's Host header names some site on the internet. The display's own address is an IP address, a bare
// name or a .local name.
inline bool isForeignHost(const char *host) {
    if (host[0] == '[') // an IPv6 address
        return false;
    size_t length = strcspn(host, ":");        // without the port
    if (length > 0 && host[length - 1] == '.') // the DNS root, as in "gaggimate.local."
        length--;
    if (strspn(host, "0123456789.") >= length || memchr(host, '.', length) == nullptr)
        return false;
    constexpr char LOCAL[] = ".local";
    constexpr size_t LOCAL_LENGTH = sizeof(LOCAL) - 1;
    return length < LOCAL_LENGTH || strncasecmp(host + length - LOCAL_LENGTH, LOCAL, LOCAL_LENGTH) != 0;
}

} // namespace captive_portal

#endif // CAPTIVEPORTAL_H
