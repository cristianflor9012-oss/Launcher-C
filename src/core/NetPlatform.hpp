#pragma once

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <cstring>
#include <string>

namespace mc {

using SocketHandle = SOCKET;
constexpr SocketHandle kInvalidSocket = INVALID_SOCKET;
using SocketPollFd = WSAPOLLFD;

inline bool initNetPlatform() {
    static const bool ok = []() {
        WSADATA wsa{};
        return WSAStartup(MAKEWORD(2, 2), &wsa) == 0;
    }();
    return ok;
}

inline void netCloseSocket(SocketHandle& fd) {
    if (fd != INVALID_SOCKET) {
        closesocket(fd);
        fd = INVALID_SOCKET;
    }
}

inline void netSetNonBlocking(SocketHandle fd) {
    u_long mode = 1;
    ioctlsocket(fd, FIONBIO, &mode);
}

inline int netPoll(SocketPollFd* fds, unsigned long nfds, int timeoutMs) {
    return WSAPoll(fds, nfds, timeoutMs);
}

inline int netLastError() { return WSAGetLastError(); }

inline bool netWouldBlock(int err = netLastError()) {
    return err == WSAEWOULDBLOCK || err == WSAEINTR;
}

inline bool netInProgress(int err = netLastError()) {
    return err == WSAEWOULDBLOCK || err == WSAEINPROGRESS;
}

inline std::string netErrorString(int err) {
    return "WSA error " + std::to_string(err);
}

} // namespace mc

#else

#include <arpa/inet.h>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <string>
#include <sys/socket.h>
#include <unistd.h>

namespace mc {

using SocketHandle = int;
constexpr SocketHandle kInvalidSocket = -1;
using SocketPollFd = struct pollfd;

inline bool initNetPlatform() { return true; }

inline void netCloseSocket(SocketHandle& fd) {
    if (fd >= 0) {
        ::close(fd);
        fd = -1;
    }
}

inline void netSetNonBlocking(SocketHandle fd) {
    int flags = ::fcntl(fd, F_GETFL, 0);
    if (flags >= 0) ::fcntl(fd, F_SETFL, flags | O_NONBLOCK);
    else ::fcntl(fd, F_SETFL, O_NONBLOCK);
}

inline int netPoll(SocketPollFd* fds, unsigned long nfds, int timeoutMs) {
    return ::poll(fds, static_cast<nfds_t>(nfds), timeoutMs);
}

inline int netLastError() { return errno; }

inline bool netWouldBlock(int err = netLastError()) {
    return err == EAGAIN || err == EWOULDBLOCK || err == EINTR;
}

inline bool netInProgress(int err = netLastError()) {
    return err == EINPROGRESS || err == EWOULDBLOCK;
}

inline std::string netErrorString(int err) {
    return std::string(std::strerror(err));
}

} // namespace mc

#endif
