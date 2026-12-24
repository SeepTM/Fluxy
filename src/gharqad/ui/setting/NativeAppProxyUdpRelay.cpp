#include <nekobox/ui/setting/NativeAppProxyUdpRelay.h>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <string>

namespace nativeapp {
namespace {
using Bytes = unsigned char;
using Clock = std::chrono::steady_clock;
using Deadline = Clock::time_point;
constexpr int kTimeoutMs = 4000;
constexpr std::size_t kMaxWire = 65507; // supports the IPv4 SOCKS association including its header

int remaining(Deadline until) {
    auto t = Clock::now();
    if (t >= until) return 0;
    // Round up so select() never times out early on a sub-millisecond remainder.
    return static_cast<int>(std::chrono::duration_cast<std::chrono::milliseconds>(until - t).count()) + 1;
}
bool nonBlocking(SOCKET s) {
    u_long flag = 1;
    return ioctlsocket(s, FIONBIO, &flag) == 0;
}
int ready(SOCKET s, bool write, Deadline until) {
    for (;;) {
        fd_set io, bad;
        FD_ZERO(&io); FD_SET(s, &io); FD_ZERO(&bad); FD_SET(s, &bad);
        const int ms = remaining(until);
        timeval tv{ms / 1000, (ms % 1000) * 1000};
        const int n = select(0, write ? nullptr : &io, write ? &io : nullptr, &bad, &tv);
        if (n == SOCKET_ERROR && WSAGetLastError() == WSAEINTR && Clock::now() < until) continue;
        return n > 0 && FD_ISSET(s, &bad) ? -1 : n;
    }
}
bool connectWithin(SOCKET s, const sockaddr* address, int len, Deadline until) {
    if (::connect(s, address, len) == 0) return true;
    const int e = WSAGetLastError();
    if (e != WSAEWOULDBLOCK && e != WSAEINPROGRESS && e != WSAEALREADY) return false;
    int opt = 0, n = sizeof(opt);
    return ready(s, true, until) > 0 && getsockopt(s, SOL_SOCKET, SO_ERROR,
        reinterpret_cast<char*>(&opt), &n) == 0 && opt == 0;
}
bool writeAll(SOCKET s, const Bytes* p, int len, Deadline until) {
    while (len > 0 && Clock::now() < until) {
        const int n = ::send(s, reinterpret_cast<const char*>(p), len, 0);
        if (n > 0) { p += n; len -= n; continue; }
        if (n == 0 || WSAGetLastError() != WSAEWOULDBLOCK || ready(s, true, until) <= 0) return false;
    }
    return len == 0;
}
bool readAll(SOCKET s, Bytes* p, int len, Deadline until) {
    while (len > 0 && Clock::now() < until) {
        const int n = ::recv(s, reinterpret_cast<char*>(p), len, 0);
        if (n > 0) { p += n; len -= n; continue; }
        if (n == 0 || WSAGetLastError() != WSAEWOULDBLOCK || ready(s, false, until) <= 0) return false;
    }
    return len == 0;
}

// Only the bundled SOCKS server is trusted. Never resolve arbitrary DNS names
// or send encapsulated application traffic to a non-loopback BND.ADDR.
struct Endpoint {
    sockaddr_storage ss{};
    int len = 0;
    bool make(int family, const Bytes* addr, const Bytes* port) {
        if (port[0] == 0 && port[1] == 0) return false;
        if (family == AF_INET) {
            sockaddr_in a{}; a.sin_family = AF_INET;
            std::memcpy(&a.sin_addr, addr, 4);
            if (a.sin_addr.s_addr == 0) a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
            if ((ntohl(a.sin_addr.s_addr) >> 24) != 127) return false;
            std::memcpy(&a.sin_port, port, 2);
            len = sizeof(a); std::memcpy(&ss, &a, len); return true;
        }
        if (family == AF_INET6) {
            sockaddr_in6 a{}; a.sin6_family = AF_INET6;
            std::memcpy(&a.sin6_addr, addr, 16);
            if (IN6_IS_ADDR_V4MAPPED(&a.sin6_addr)) return make(AF_INET, addr + 12, port);
            if (IN6_IS_ADDR_UNSPECIFIED(&a.sin6_addr)) a.sin6_addr = in6addr_loopback;
            if (!IN6_IS_ADDR_LOOPBACK(&a.sin6_addr)) return false;
            std::memcpy(&a.sin6_port, port, 2);
            len = sizeof(a); std::memcpy(&ss, &a, len); return true;
        }
        return false;
    }
};

bool readEndpoint(SOCKET s, Bytes type, Endpoint& ep, Deadline deadline) {
    std::array<Bytes, 16> addr{};
    Bytes port[2]{};
    int family = AF_UNSPEC;
    if (type == 1 || type == 4) {
        family = type == 1 ? AF_INET : AF_INET6;
        if (!readAll(s, addr.data(), type == 1 ? 4 : 16, deadline)) return false;
    } else if (type == 3) {
        Bytes length = 0;
        if (!readAll(s, &length, 1, deadline) || length == 0) return false;
        std::string host(length, '\0');
        if (!readAll(s, reinterpret_cast<Bytes*>(&host[0]), length, deadline) ||
            host.find('\0') != std::string::npos) return false;
        if (_stricmp(host.c_str(), "localhost") == 0) {
            family = AF_INET; addr[0] = 127; addr[3] = 1;
        } else if (InetPtonA(AF_INET, host.c_str(), addr.data()) == 1) family = AF_INET;
        else if (InetPtonA(AF_INET6, host.c_str(), addr.data()) == 1) family = AF_INET6;
        else return false;
    } else return false;
    return readAll(s, port, 2, deadline) && ep.make(family, addr.data(), port);
}
} // namespace

struct UdpRelay::Impl {
    SOCKET ctrl = INVALID_SOCKET, udp = INVALID_SOCKET;
    std::array<Bytes, 22> hdr{}; // RSV,FRAG,ATYP, DST.ADDR, DST.PORT
    std::size_t hdrSize = 0;
    std::array<Bytes, kMaxWire> packet;
    ~Impl() {
        if (udp != INVALID_SOCKET) closesocket(udp);
        if (ctrl != INVALID_SOCKET) closesocket(ctrl);
    }
};
UdpRelay::UdpRelay() = default;
UdpRelay::~UdpRelay() = default;
void UdpRelay::close() { impl_.reset(); }

bool UdpRelay::open(std::uint16_t proxyPort, bool ipv6,
                    const std::array<Bytes, 16>& remoteAddress, std::uint16_t remotePort) {
    close();
    if (!proxyPort || !remotePort) return false;
    auto q = std::make_unique<Impl>();
    Deadline until = Clock::now() + std::chrono::milliseconds(kTimeoutMs);
    q->ctrl = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (q->ctrl == INVALID_SOCKET || !nonBlocking(q->ctrl)) return false;
    sockaddr_in server{};
    server.sin_family = AF_INET; server.sin_port = htons(proxyPort); server.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (!connectWithin(q->ctrl, reinterpret_cast<const sockaddr*>(&server), sizeof(server), until)) return false;
    const Bytes hello[]{5, 1, 0}; // SOCKS5, no authentication on private loopback endpoint
    Bytes choice[2]{};
    if (!writeAll(q->ctrl, hello, sizeof(hello), until) || !readAll(q->ctrl, choice, 2, until)
        || choice[0] != 5 || choice[1] != 0) return false;
    const Bytes request[]{5, 3, 0, 1, 0, 0, 0, 0, 0, 0}; // UDP ASSOCIATE, client endpoint not yet known
    Bytes reply[4]{};
    Endpoint ep;
    if (!writeAll(q->ctrl, request, sizeof(request), until) || !readAll(q->ctrl, reply, 4, until)
        || reply[0] != 5 || reply[1] != 0 || reply[2] != 0 || !readEndpoint(q->ctrl,reply[3],ep,until)) return false;
    q->udp = ::socket(ep.ss.ss_family, SOCK_DGRAM, IPPROTO_UDP);
    if (q->udp == INVALID_SOCKET || !nonBlocking(q->udp) ||
        !connectWithin(q->udp,reinterpret_cast<const sockaddr*>(&ep.ss),ep.len,until)) return false;
    const int alen = ipv6 ? 16 : 4;
    q->hdr[3] = ipv6 ? 4 : 1;
    std::memcpy(q->hdr.data() + 4, remoteAddress.data(), alen);
    q->hdr[4 + alen] = static_cast<Bytes>(remotePort >> 8);
    q->hdr[5 + alen] = static_cast<Bytes>(remotePort & 0xff);
    q->hdrSize = 6 + alen;
    impl_ = std::move(q);
    return true;
}
bool UdpRelay::send(const char* data, std::size_t len) {
    auto* p = impl_.get();
    if (!p || (!data && len) || len > kMaxWire - p->hdrSize) return false;
    std::memcpy(p->packet.data(),p->hdr.data(),p->hdrSize);
    if (len) std::memcpy(p->packet.data()+p->hdrSize, data, len);
    const int n = static_cast<int>(p->hdrSize + len);
    const char* wire = reinterpret_cast<const char*>(p->packet.data());
    int sent = ::send(p->udp,wire,n,0);
    if (sent == SOCKET_ERROR && WSAGetLastError() == WSAEWOULDBLOCK &&
        ready(p->udp,true,Clock::now()+std::chrono::milliseconds(100)) > 0)
        sent = ::send(p->udp,wire,n,0);
    return sent == n;
}
int UdpRelay::receive(char* buffer, std::size_t cap, int timeoutMs) {
    auto* p=impl_.get();
    if (!p || (!buffer && cap)) return -2;
    const Deadline until = Clock::now() + std::chrono::milliseconds(std::max(timeoutMs,0));
    // Bound the discard loop on malformed packets even if the relay is flooded.
    for (unsigned attempt=0;attempt<64;++attempt) {
        fd_set reads;
        FD_ZERO(&reads);FD_SET(p->ctrl,&reads);FD_SET(p->udp,&reads);
        const int ms = remaining(until);
        timeval tv{ms/1000,(ms%1000)*1000};
        int count = select(0,&reads,nullptr,nullptr,&tv);
        if (count < 0 && WSAGetLastError() == WSAEINTR && Clock::now() < until) continue;
        if (count < 0) return -2;
        if (count == 0) return -1;
        if (FD_ISSET(p->ctrl,&reads)) return -2; // EOF, reset, or unsolicited control bytes
        const int got=::recv(p->udp,reinterpret_cast<char*>(p->packet.data()),static_cast<int>(p->packet.size()),0);
        if (got < 0) {
            const int e=WSAGetLastError();
            if (e!=WSAEWOULDBLOCK && e!=WSAEMSGSIZE && e!=WSAEINTR) return -2;
        } else if (static_cast<std::size_t>(got)>=p->hdrSize &&
                   std::memcmp(p->packet.data(),p->hdr.data(),p->hdrSize)==0) {
            // Connected UDP filters the relay IP:port. This additionally checks
            // both reserved bytes, FRAG==0, address family, remote IP and port.
            const auto payload=static_cast<std::size_t>(got)-p->hdrSize;
            if (payload<=cap) {
                if (payload) std::memcpy(buffer,p->packet.data()+p->hdrSize,payload);
                return static_cast<int>(payload);
            }
        }
        if (Clock::now() >= until) return -1;
    }
    return -1;
}
} // namespace nativeapp
#else
namespace nativeapp {
struct UdpRelay::Impl {};
UdpRelay::UdpRelay()=default;
UdpRelay::~UdpRelay()=default;
bool UdpRelay::open(std::uint16_t,bool,const std::array<unsigned char,16>&,std::uint16_t){return false;}
bool UdpRelay::send(const char*,std::size_t){return false;}
int UdpRelay::receive(char*,std::size_t,int){return -2;}
void UdpRelay::close() {}
}
#endif