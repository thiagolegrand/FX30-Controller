// =============================================================================
//  Transport.h — abstração de stream de bytes para o transporte PTP-IP.
//
//  Propósito: desacoplar a camada `protocol/` do WiFiClient do Arduino, para
//  que TODO o transporte PTP-IP possa ser compilado e testado no PC (env
//  `native`) contra um mock server, sem hardware (ver test/native/).
//
//  No dispositivo:  net/WiFiTransport implementa ITransport sobre WiFiClient.
//  No PC (testes):  test/native/mock/PosixTcpTransport sobre sockets POSIX.
//
//  Referência de protocolo: CIPA DC-X005 (PTP-IP) / ISO 15740 (PTP).
//  Identificadores em inglês; comentários em PT-BR (padrão do projeto).
// =============================================================================
#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>

namespace core {

// Stream de bytes orientado a conexão (um canal TCP).
// Semântica de read: retorna nº de bytes lidos (>0), 0 se nada disponível
// agora, e -1 em erro/desconexão. Nunca bloqueia por mais que o socket.
class ITransport {
public:
  virtual ~ITransport() = default;

  // Abre a conexão com host:port. `host` é textual (ex.: "192.168.1.1").
  virtual bool connect(const char* host, uint16_t port, uint32_t timeoutMs) = 0;

  // Lê até `n` bytes (não-bloqueante). >0 = bytes; 0 = nada agora; -1 = erro.
  virtual int read(uint8_t* dst, size_t n) = 0;

  // Escreve `n` bytes; retorna quantos foram escritos.
  virtual size_t write(const uint8_t* src, size_t n) = 0;

  // Força envio (equivalente a flush do socket), quando aplicável.
  virtual void flush() {}

  virtual bool connected() const = 0;
  virtual void close() = 0;

  // Desliga o algoritmo de Nagle (latência menor por operação PTP).
  virtual void setNoDelay(bool /*on*/) {}
};

// Fábrica de transportes: PtpIp precisa abrir DOIS canais (comando + evento)
// para o mesmo host:port, então recebe uma fábrica e não sockets prontos.
class ITransportFactory {
public:
  virtual ~ITransportFactory() = default;
  virtual std::unique_ptr<ITransport> create() = 0;
};

} // namespace core
