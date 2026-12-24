#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>

namespace nativeapp {

// One instance per remote IP:port. All calls belong to the same worker thread.
// The caller owns WSAStartup/WSACleanup. Nothing is installed or intercepted here.
class UdpRelay final {
public:
    UdpRelay();
    ~UdpRelay();
    UdpRelay(const UdpRelay&) = delete;
    UdpRelay& operator=(const UdpRelay&) = delete;

    bool open(std::uint16_t proxyPort, bool ipv6,
              const std::array<unsigned char, 16>& remoteAddress, std::uint16_t remotePort);
    bool send(const char* data, std::size_t len);
    // >=0: complete payload size (zero is a valid datagram).
    // -1: timeout/no matching packet, -2: association unusable.
    int receive(char* buffer, std::size_t cap, int timeoutMs);
    void close();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace nativeapp