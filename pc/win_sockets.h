// The usual socket calls for x360/net/multislider_small.cpp, by Winsock's names.
#pragma once
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <time.h>
#undef errno
#define errno WSAGetLastError()
#undef EAGAIN
#undef EWOULDBLOCK
#define EAGAIN WSAEWOULDBLOCK
#define EWOULDBLOCK WSAEWOULDBLOCK
enum { F_SETFL = 4, O_NONBLOCK = 2048 };

namespace WinSockets
{
    inline int open(int family, int type, int protocol)
    {
        static WSADATA data;
        static const int started = WSAStartup(MAKEWORD(2, 2), &data);
        if(started != 0)
            return -1;
        const SOCKET s = ::socket(family, type, protocol);
        if(s == INVALID_SOCKET)
            return -1;
        // Otherwise a datagram that reached nobody makes the next receive fail.
        BOOL off = FALSE;
        DWORD got = 0;
        if(type == SOCK_DGRAM)
            WSAIoctl(s, _WSAIOW(IOC_VENDOR, 12), &off, sizeof(off), NULL, 0, &got, NULL, NULL);
        return static_cast<int>(s);// handles fit in 32 bits
    }
    inline int option(int s, int level, int name, const void* value, int size) { return ::setsockopt(s, level, name, static_cast<const char*>(value), size); }
    inline int fcntl(int s, int, int)
    {
        u_long on = 1;
        return ioctlsocket(s, FIONBIO, &on);
    }
}
inline int poll(struct pollfd* what, int count, int milliseconds)
{
    if(count == 0)
    {
        Sleep(milliseconds);
        return 0;
    }
    return WSAPoll(what, count, milliseconds);
}
#define socket WinSockets::open
#define setsockopt WinSockets::option
#define fcntl WinSockets::fcntl
#define close closesocket
