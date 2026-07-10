// =============================================================================
//  PtpIp.h — Transporte PTP-IP (CIPA DC-X005 / ISO 15740) sobre TCP 15740.
//
//  Fluxo de conexão (2 canais TCP para a MESMA porta 15740):
//    Canal de comando:  InitCommandRequest -> InitCommandAck
//    Canal de evento:   InitEventRequest   -> InitEventAck
//  Depois: OperationRequest/Response + fases de dados (Start/Data/End).
//
//  Esta classe é FRAMEWORK-AGNÓSTICA: fala apenas com core::ITransport, obtido
//  de uma core::ITransportFactory. Assim roda no ESP32 (WiFiTransport) e no PC
//  (PosixTcpTransport), permitindo testar o cliente contra um mock server.
//
//  NOTA: integridade é do TCP; containers PTP não usam CRC de aplicação.
//  A camada Sony (2º handshake + opcodes proprietários) fica em
//  protocol/sony/SonyCamera.* — ver TODO(FX30) lá.
// =============================================================================
#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include <memory>
#include "core/Transport.h"
#include "protocol/ptpip/Framing.h"

namespace ptpip {

// Resultado de uma operação: código de resposta + eventuais dados (data phase).
struct OpResult {
  bool                 ok = false;
  uint16_t             responseCode = 0;
  bool                 dataTruncated = false; // payload excedeu maxDataLen (descartado)
  std::vector<uint8_t> data;                 // payload da data phase (se houver)
  uint32_t             respParams[5] = {0};  // até 5 parâmetros na resposta
};

class PtpIp {
public:
  // factory: cria os transportes (comando + evento). PtpIp não os possui além
  // do tempo de vida da conexão; usa unique_ptr internamente.
  explicit PtpIp(core::ITransportFactory& factory) : _factory(factory) {}

  // host    : endereço textual da câmera (ex.: "192.168.1.1"; no Wi-Fi Direct
  //           é o gateway). guid: 16 bytes de id do host (persista em NVS).
  // hostName: nome amigável exibido pela câmera (UTF-16LE na wire).
  bool connect(const char* host, const uint8_t guid[16], const char* hostName,
               uint16_t port = 15740, uint32_t timeoutMs = 8000);

  void close();
  bool isConnected() const { return _cmd && _cmd->connected(); }

  // Motivo da última falha de connect() (string estática, sem alocação). Ex.:
  // "cmd:socket", "cmd:init-ack", "evt:socket". "" enquanto não houve falha.
  // Framework-agnóstico: o caller (device) loga isto no Serial p/ diagnóstico.
  const char* lastError() const { return _lastErr; }

  // Executa uma operação PTP no canal de comando.
  //  opcode    : código da operação (ex.: 0x1002 OpenSession, ou Sony 0x92xx)
  //  params    : parâmetros da operação (0..5)
  //  sendData  : dados a enviar na data phase (host->device), pode ser vazio
  //  wantData  : se true, tenta ler data phase (device->host)
  //  maxDataLen: 0 = sem limite; senão, payloads device->host maiores são
  //              DRENADOS e descartados (dataTruncated=true) em vez de estourar
  //              a RAM — essencial p/ Live View no ESP32 sem PSRAM.
  OpResult transact(uint16_t opcode,
                    const std::vector<uint32_t>& params = {},
                    const std::vector<uint8_t>& sendData = {},
                    bool wantData = false,
                    uint32_t timeoutMs = 8000,
                    size_t maxDataLen = 0);

  uint32_t nextTransactionId() { return ++_transactionId; }
  uint32_t connectionNumber() const { return _connNumber; }

  // Lê UM evento assíncrono do canal de eventos, se houver (espera curta).
  // Preenche code + até 3 params. Retorna false se nada chegou no prazo.
  // OBS: eventos PTP-IP são pacotes pequenos (<=26B) que chegam inteiros na
  // prática; um stall no meio do pacote é tolerado até timeoutMs.
  bool pollEvent(uint16_t& codeOut, uint32_t params[3], uint32_t timeoutMs = 2);

private:
  // framing sobre um ITransport arbitrário
  bool sendPacket(core::ITransport& t, uint32_t type,
                  const std::vector<uint8_t>& payload);
  bool recvPacket(core::ITransport& t, uint32_t& typeOut,
                  std::vector<uint8_t>& payloadOut, uint32_t timeoutMs);
  bool readN(core::ITransport& t, uint8_t* dst, size_t n, uint32_t timeoutMs);

  core::ITransportFactory&        _factory;
  std::unique_ptr<core::ITransport> _cmd;  // canal de comando
  std::unique_ptr<core::ITransport> _evt;  // canal de evento
  uint32_t _connNumber    = 0;
  uint32_t _transactionId = 0;
  uint8_t  _cameraGuid[16] = {0};
  const char* _lastErr    = "";  // motivo da última falha de connect()
};

} // namespace ptpip
