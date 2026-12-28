#if defined(__wii__)
#include "wii_sockets.h"
#undef close
#undef fcntl

#include <gccore.h>
#include <deque>
#include <string>
#include <stdlib.h>
#include <unistd.h>

void WiiDebugLog(const char* format, ...);

namespace
{
    struct Packet
    {
        std::string data;
        struct sockaddr_in where;
    };
    struct Socket
    {
        bool used, running, closing, dead, datagrams;
        s32 number;// the Wii's own
        std::deque<Packet> in, out;
    };

    const int kSockets = 4;
    const size_t kPackets = 200;// waiting, before new ones are dropped
    Socket sSockets[kSockets];
    mutex_t sLock = LWP_MUTEX_NULL;
    lwp_t sThread = LWP_THREAD_NULL;
    u8 sStack[16 * 1024] ATTRIBUTE_ALIGN(32);
    u8 sIn[8 * 1024] ATTRIBUTE_ALIGN(32);
    u8 sOut[8 * 1024] ATTRIBUTE_ALIGN(32);

    struct Lock
    {
        Lock() { LWP_MutexLock(sLock); }
        ~Lock() { LWP_MutexUnlock(sLock); }
    };

    bool isLater(s32 result) { return result == -EAGAIN || result == -EWOULDBLOCK || result == -EINPROGRESS; }

    // One round for a socket. True if there was anything to do.
    bool serve(Socket& s)
    {
        bool busy = false;
        for(int i = 0; i < 32; ++i)
        {
            size_t size = 0;
            struct sockaddr_in to;
            {
                Lock lock;
                if(s.out.empty() || s.dead)
                    break;
                const Packet& p = s.out.front();
                size = p.data.size() < sizeof(sOut) ? p.data.size() : sizeof(sOut);
                memcpy(sOut, p.data.data(), size);
                to = p.where;
            }
            const s32 sent = s.datagrams ? net_sendto(s.number, sOut, size, 0, reinterpret_cast<struct sockaddr*>(&to), 8) :
                                           net_send(s.number, sOut, size, 0);
            if(!s.datagrams && isLater(sent))
                break;
            Lock lock;
            busy = true;
            if(s.datagrams || sent == static_cast<s32>(s.out.front().data.size()))
                s.out.pop_front();
            else if(sent > 0)
                s.out.front().data.erase(0, sent);
            else
                s.dead = true;
        }
        for(int i = 0; i < 32 && !s.dead && !s.closing; ++i)
        {
            struct sockaddr_in from;
            memset(&from, 0, sizeof(from));
            socklen_t length = 8;
            const s32 got = s.datagrams ? net_recvfrom(s.number, sIn, sizeof(sIn), 0, reinterpret_cast<struct sockaddr*>(&from), &length) :
                                          net_recv(s.number, sIn, sizeof(sIn), 0);
            if(got > 0)
            {
                Packet p;
                p.data.assign(reinterpret_cast<const char*>(sIn), got);
                p.where = from;
                Lock lock;
                busy = true;
                if(!s.datagrams || s.in.size() < kPackets)
                    s.in.push_back(p);
                continue;
            }
            if(!s.datagrams && !isLater(got))
            {
                Lock lock;
                s.dead = true;
            }
            break;
        }
        return busy;
    }

    void* work(void*)
    {
        for(;;)
        {
            bool busy = false;
            for(int i = 0; i < kSockets; ++i)
            {
                Socket& s = sSockets[i];
                bool isRunning, isClosing;
                {
                    Lock lock;
                    isRunning = s.used && s.running;
                    isClosing = s.used && s.closing;
                }
                if(isRunning && !(s.closing && s.dead))
                    busy = serve(s) || busy;
                if(isClosing)
                {
                    Lock lock;
                    if(!s.running || s.dead || s.out.empty())
                    {
                        net_close(s.number);
                        s.in.clear();
                        s.out.clear();
                        s.used = false;
                    }
                }
            }
            usleep(busy ? 500 : 4000);
        }
        return NULL;
    }

    Socket* get(int s) { return s >= 0 && s < kSockets && sSockets[s].used && !sSockets[s].closing ? &sSockets[s] : NULL; }

    // From here on the thread looks after it.
    void run(Socket& s)
    {
        u32 yes = 1;
        net_ioctl(s.number, FIONBIO, &yes);
        Lock lock;
        s.running = true;
    }
}

namespace WiiSockets
{
    bool up()
    {
        static bool isAsked = false;
        if(net_gethostip())
            return true;
        if(sLock == LWP_MUTEX_NULL)
            LWP_MutexInit(&sLock, false);
        if(!isAsked || net_get_status() != -EBUSY)
        {
            net_init_async(NULL, NULL);
            const bool isFirst = !isAsked;
            isAsked = true;
            const u64 until = gettime() + secs_to_ticks(isFirst ? 15 : 1);
            while(net_get_status() == -EBUSY && gettime() < until)
                usleep(20000);
            WiiDebugLog("[NET] network: %d, address %08x\n", static_cast<int>(net_get_status()), static_cast<unsigned int>(net_gethostip()));
        }
        return net_gethostip() != 0;
    }

    int open(int type)
    {
        const s32 number = net_socket(AF_INET, type, IPPROTO_IP);
        if(number < 0)
        {
            WiiDebugLog("[NET] no socket: %d\n", static_cast<int>(number));
            return -1;
        }
        Lock lock;
        if(sThread == LWP_THREAD_NULL)
            LWP_CreateThread(&sThread, work, NULL, sStack, sizeof(sStack), 80);
        for(int i = 0; i < kSockets; ++i)
        {
            Socket& s = sSockets[i];
            if(s.used)
                continue;
            s.used = true;
            s.running = s.closing = s.dead = false;
            s.datagrams = type == SOCK_DGRAM;
            s.number = number;
            return i;
        }
        net_close(number);
        return -1;
    }

    int option(int s, int level, int name, const void* value, socklen_t size)
    {
        Socket* const k = get(s);
        return k ? net_setsockopt(k->number, level, name, value, size) : -1;
    }

    int connect(int s, const struct sockaddr* to, socklen_t)
    {
        Socket* const k = get(s);
        if(!k)
            return -1;
        struct sockaddr_in place = *reinterpret_cast<const struct sockaddr_in*>(to);
        place.sin_len = 8;
        const s32 result = net_connect(k->number, reinterpret_cast<struct sockaddr*>(&place), 8);
        if(result < 0)
        {
            WiiDebugLog("[NET] can't connect: %d\n", static_cast<int>(result));
            return -1;
        }
        run(*k);
        return 0;
    }

    int bind(int s, const struct sockaddr* at, socklen_t)
    {
        Socket* const k = get(s);
        if(!k)
            return -1;
        struct sockaddr_in place = *reinterpret_cast<const struct sockaddr_in*>(at);
        place.sin_len = 8;
        // The Wii does not pick a port by itself.
        for(int i = 0; i < 20; ++i)
        {
            if(!reinterpret_cast<const struct sockaddr_in*>(at)->sin_port)
                place.sin_port = htons(static_cast<u16>(49152 + (gettime() / 7 + i * 977) % 16000));
            if(net_bind(k->number, reinterpret_cast<struct sockaddr*>(&place), 8) >= 0)
            {
                run(*k);
                return 0;
            }
        }
        return -1;
    }

    int send(int s, const void* data, size_t size, const struct sockaddr* to)
    {
        Socket* const k = get(s);
        Packet p;
        p.data.assign(static_cast<const char*>(data), size);
        memset(&p.where, 0, sizeof(p.where));
        if(to)
        {
            p.where = *reinterpret_cast<const struct sockaddr_in*>(to);
            p.where.sin_len = 8;
        }
        if(k)
        {
            Lock lock;
            if(!k->dead)
            {
                if(!k->datagrams || k->out.size() < kPackets)
                    k->out.push_back(p);
                return static_cast<int>(size);
            }
        }
        errno = ECONNRESET;
        return -1;
    }

    int receive(int s, void* data, size_t size, struct sockaddr* from)
    {
        Socket* const k = get(s);
        if(!k)
            return 0;
        Lock lock;
        if(k->in.empty())
        {
            errno = EAGAIN;
            return k->dead ? 0 : -1;
        }
        Packet& p = k->in.front();
        const size_t got = p.data.size() < size ? p.data.size() : size;
        memcpy(data, p.data.data(), got);
        if(from)
            *reinterpret_cast<struct sockaddr_in*>(from) = p.where;
        if(got == p.data.size() || k->datagrams)
            k->in.pop_front();
        else
            p.data.erase(0, got);
        return static_cast<int>(got);
    }

    int poll(struct pollfd* what, int count, int milliseconds)
    {
        const u64 until = gettime() + millisecs_to_ticks(milliseconds);
        for(;;)
        {
            for(int i = 0; i < count; ++i)
            {
                Socket* const k = get(what[i].fd);
                if(!k || (what[i].events & POLLOUT))
                    return 1;
                Lock lock;
                if(!k->in.empty() || k->dead)
                    return 1;
            }
            if(gettime() >= until)
                return 0;
            usleep(2000);
        }
    }

    void close(int s)
    {
        if(Socket* const k = get(s))
        {
            Lock lock;
            k->closing = true;
        }
    }

    bool lookUp(const char* name, uint32_t& address)
    {
        if(!up())
            return false;
        const struct hostent* const found = net_gethostbyname(name);
        if(!found || found->h_addrtype != AF_INET || !found->h_addr_list || !found->h_addr_list[0])
            return false;
        memcpy(&address, found->h_addr_list[0], 4);
        return true;
    }
}

extern "C"
{
    int socket(int, int type, int) { return WiiSockets::up() ? WiiSockets::open(type) : -1; }
    int connect(int s, const struct sockaddr* to, socklen_t size) { return WiiSockets::connect(s, to, size); }
    int bind(int s, const struct sockaddr* at, socklen_t size) { return WiiSockets::bind(s, at, size); }
    int setsockopt(int s, int level, int name, const void* value, socklen_t size) { return WiiSockets::option(s, level, name, value, size); }
    int send(int s, const void* data, size_t size, int) { return WiiSockets::send(s, data, size, NULL); }
    int sendto(int s, const void* data, size_t size, int, const struct sockaddr* to, socklen_t) { return WiiSockets::send(s, data, size, to); }
    int recv(int s, void* data, size_t size, int) { return WiiSockets::receive(s, data, size, NULL); }
    int recvfrom(int s, void* data, size_t size, int, struct sockaddr* from, socklen_t*) { return WiiSockets::receive(s, data, size, from); }
}
#endif
