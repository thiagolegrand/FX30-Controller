// =============================================================================
//  PosixTcpTransport.h — implementação de core::ITransport sobre sockets POSIX.
//
//  SOMENTE PARA TESTES (env `native`). Permite rodar o cliente PtpIp real no PC
//  contra o mock server (MockCamera), sem hardware. Header-only para simplificar
//  o build de teste.
// =============================================================================
#pragma once
#include "core/Transport.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <fcntl.h>
#include <unistd.h>
#include <cerrno>
#include <cstring>

namespace nativetest {

class PosixTcpTransport : public core::ITransport {
public:
  ~PosixTcpTransport() override { close(); }

  bool connect(const char* host, uint16_t port, uint32_t /*timeoutMs*/) override {
    _fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (_fd < 0) return false;

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);
    if (::inet_pton(AF_INET, host, &addr.sin_addr) != 1) { close(); return false; }

    // Localhost: connect bloqueante é instantâneo; depois vira não-bloqueante.
    if (::connect(_fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
      close();
      return false;
    }
    int fl = ::fcntl(_fd, F_GETFL, 0);
    ::fcntl(_fd, F_SETFL, fl | O_NONBLOCK);
    _open = true;
    return true;
  }

  int read(uint8_t* dst, size_t n) override {
    if (_fd < 0) return -1;
    ssize_t r = ::recv(_fd, dst, n, 0);
    if (r > 0) return int(r);
    if (r == 0) { _open = false; return -1; }        // peer fechou
    if (errno == EAGAIN || errno == EWOULDBLOCK) return 0;  // nada agora
    return -1;                                        // erro real
  }

  size_t write(const uint8_t* src, size_t n) override {
    if (_fd < 0) return 0;
    size_t sent = 0;
    while (sent < n) {
      ssize_t w = ::send(_fd, src + sent, n - sent, 0);
      if (w > 0) { sent += size_t(w); continue; }
      if (w < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) continue; // retry
      break;
    }
    return sent;
  }

  bool connected() const override { return _open && _fd >= 0; }

  void close() override {
    if (_fd >= 0) { ::close(_fd); _fd = -1; }
    _open = false;
  }

  void setNoDelay(bool on) override {
    if (_fd < 0) return;
    int v = on ? 1 : 0;
    ::setsockopt(_fd, IPPROTO_TCP, TCP_NODELAY, &v, sizeof(v));
  }

private:
  int  _fd = -1;
  bool _open = false;
};

class PosixTcpTransportFactory : public core::ITransportFactory {
public:
  std::unique_ptr<core::ITransport> create() override {
    return std::unique_ptr<core::ITransport>(new PosixTcpTransport());
  }
};

} // namespace nativetest
