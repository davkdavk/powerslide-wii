// Just enough of the usual socket calls for x360/net/multislider_small.cpp, the network code of both consoles, over
// those of the Wii. There every call goes to another processor and takes up to a millisecond, too long for a game
// that has sixteen for a picture. So a thread of its own does them all, and the game only looks at what has come.
#pragma once
#if defined(__wii__)
#include <errno.h>
#include <network.h>
#include <ogc/lwp_watchdog.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#ifndef INET_ADDRSTRLEN
#define INET_ADDRSTRLEN 16
#endif
#ifndef INADDR_BROADCAST
#define INADDR_BROADCAST 0xffffffffUL
#endif
#undef POLLIN
#undef POLLOUT
#undef O_NONBLOCK
#undef F_SETFL
enum { POLLIN = 1, POLLOUT = 4, O_NONBLOCK = 2048, F_SETFL = 4 };
struct pollfd { int fd; short events, revents; };

namespace WiiSockets
{
    bool up();// waits for the network the first time; false if there is none
    int open(int type);
    int connect(int s, const struct sockaddr* to, socklen_t size);
    int bind(int s, const struct sockaddr* at, socklen_t size);
    int option(int s, int level, int name, const void* value, socklen_t size);
    int send(int s, const void* data, size_t size, const struct sockaddr* to);
    int receive(int s, void* data, size_t size, struct sockaddr* from);
    int poll(struct pollfd* what, int count, int milliseconds);
    void close(int s);
    bool lookUp(const char* name, uint32_t& address);
}

// The usual names, for sockets only.
extern "C"
{
    int socket(int family, int type, int protocol);
    int connect(int s, const struct sockaddr* to, socklen_t size);
    int bind(int s, const struct sockaddr* at, socklen_t size);
    int setsockopt(int s, int level, int name, const void* value, socklen_t size);
    int send(int s, const void* data, size_t size, int flags);
    int sendto(int s, const void* data, size_t size, int flags, const struct sockaddr* to, socklen_t length);
    int recv(int s, void* data, size_t size, int flags);
    int recvfrom(int s, void* data, size_t size, int flags, struct sockaddr* from, socklen_t* length);
}
static inline int poll(struct pollfd* what, int count, int milliseconds) { return WiiSockets::poll(what, count, milliseconds); }
static inline int wiiFcntl(int, int, int) { return 0; }
static inline int inet_pton(int, const char* text, struct in_addr* address) { return inet_aton(text, address) != 0; }
static inline const char* inet_ntop(int, const struct in_addr* address, char* text, size_t size)
{
    strncpy(text, inet_ntoa(*address), size - 1);
    text[size - 1] = 0;
    return text;
}
#define close WiiSockets::close
#define fcntl wiiFcntl
#endif
