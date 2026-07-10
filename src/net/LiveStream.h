// =============================================================================
//  LiveStream.h — cliente do stream de Live View da Sony (HTTP + framing Sony).
//
//  Descoberto por RE (2026-07-10): a FX30 anuncia na prop 0xD278 (SDIO v300) a
//  URL http://<gw>:60152/liveviewstream?... — um stream MJPEG com o framing
//  proprietário da Sony Camera Remote API (NÃO multipart HTTP padrão):
//
//    Common header (8B):  FF 01 <seq:2 BE> <timestamp:4 BE>
//    Payload header(128B): 24 35 68 79 | jpegSize:3 BE | padSize:1 | ...reserv...
//    Depois: jpegSize bytes de JPEG + padSize bytes de padding.
//
//  Muito mais rápido que puxar frame-a-frame por PTP GetObject (~3 fps): aqui a
//  câmera EMPURRA os frames por um socket dedicado. Device-only (WiFiClient).
// =============================================================================
#pragma once
#include <Arduino.h>
#include <WiFi.h>

namespace net {

class LiveStream {
public:
  // Abre o socket e manda o GET. host = gateway (câmera). Retorna false se não
  // conectar ou o HTTP não responder 200. `path` inclui a query (da prop 0xD278).
  bool open(const IPAddress& host, uint16_t port, const char* path,
            uint32_t timeoutMs = 4000) {
    close();
    if (_c.connect(host, port, timeoutMs) != 1) return false;
    _c.setNoDelay(true);
    _c.printf("GET %s HTTP/1.1\r\nHost: %s:%u\r\nConnection: keep-alive\r\n\r\n",
              path, host.toString().c_str(), port);
    // Pula os cabeçalhos HTTP (até \r\n\r\n). Confere o "200" na 1ª linha.
    _headers = readLine(timeoutMs);
    if (_headers.indexOf(" 200") < 0) { close(); return false; }
    for (;;) {
      String h = readLine(timeoutMs);
      if (h.length() == 0) break;     // linha vazia = fim dos headers
      _headers += " | " + h;          // guarda p/ diagnóstico (Content-Type etc.)
    }
    _open = true;
    return true;
  }

  bool connected() { return _open && _c.connected(); }

  // Lê UM frame para `buf`. Preenche jpegLen com o tamanho do JPEG. Faz resync
  // no common header (FF 01) se o stream desalinhar. Retorna false em timeout/erro.
  bool nextFrame(uint8_t* buf, size_t cap, size_t& jpegLen, uint32_t timeoutMs = 1500) {
    jpegLen = 0;
    // 1) Common header: procura o start FF 01 (resync).
    uint8_t ch[8];
    if (!syncCommon(ch, timeoutMs)) return false;
    // 2) Payload header (128B): start code 24 35 68 79 + jpegSize(3) + pad(1).
    uint8_t ph[128];
    if (!readN(ph, 128, timeoutMs)) return false;
    if (!(ph[0] == 0x24 && ph[1] == 0x35 && ph[2] == 0x68 && ph[3] == 0x79)) return false;
    uint32_t jSize = (uint32_t(ph[4]) << 16) | (uint32_t(ph[5]) << 8) | ph[6];
    uint32_t pSize = ph[7];
    if (jSize == 0 || jSize > cap) {           // frame absurdo: drena e desiste
      drain(jSize + pSize, timeoutMs);
      return false;
    }
    // 3) JPEG + padding.
    if (!readN(buf, jSize, timeoutMs)) return false;
    if (pSize) drain(pSize, timeoutMs);
    jpegLen = jSize;
    return true;
  }

  void close() {
    if (_open || _c.connected()) _c.stop();
    _open = false;
  }

  // Diagnóstico (RE): lê até `n` bytes crus do corpo (consome do stream).
  int readRaw(uint8_t* dst, size_t n, uint32_t timeoutMs = 1500) {
    return readN(dst, n, timeoutMs) ? int(n) : -1;
  }

private:
  bool readN(uint8_t* dst, size_t n, uint32_t timeoutMs) {
    size_t got = 0;
    uint32_t t0 = millis();
    while (got < n) {
      int a = _c.available();
      if (a > 0) {
        int r = _c.read(dst + got, n - got);
        if (r > 0) { got += r; t0 = millis(); continue; }
      }
      if (!_c.connected()) return false;
      if (millis() - t0 > timeoutMs) return false;
      delay(1);
    }
    return true;
  }

  void drain(size_t n, uint32_t timeoutMs) {
    uint8_t tmp[256];
    while (n) {
      size_t k = n < sizeof(tmp) ? n : sizeof(tmp);
      if (!readN(tmp, k, timeoutMs)) return;
      n -= k;
    }
  }

  // Alinha no common header: lê 1 byte até achar FF, confirma 01, lê o resto.
  bool syncCommon(uint8_t* ch, uint32_t timeoutMs) {
    uint32_t t0 = millis();
    for (;;) {
      uint8_t b;
      if (!readN(&b, 1, timeoutMs)) return false;
      if (b == 0xFF) {
        if (!readN(&ch[1], 1, timeoutMs)) return false;
        if (ch[1] == 0x01) { ch[0] = 0xFF; return readN(&ch[2], 6, timeoutMs); }
      }
      if (millis() - t0 > timeoutMs) return false;
    }
  }

  String readLine(uint32_t timeoutMs) {
    String s; uint32_t t0 = millis();
    for (;;) {
      int a = _c.available();
      if (a > 0) {
        char ch = _c.read();
        if (ch == '\n') { if (s.endsWith("\r")) s.remove(s.length() - 1); return s; }
        s += ch; t0 = millis();
      } else {
        if (!_c.connected() || millis() - t0 > timeoutMs) return s;
        delay(1);
      }
    }
  }

  WiFiClient _c;
  bool _open = false;

public:
  const String& headers() const { return _headers; }
private:
  String _headers;
};

} // namespace net
