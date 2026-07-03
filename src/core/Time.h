// =============================================================================
//  Time.h — relógio portável para a camada de protocolo.
//
//  A camada `protocol/` precisa de tempo (timeouts, pequenas esperas) sem se
//  amarrar ao Arduino. Aqui expomos platform_millis()/platform_delay() com
//  duas implementações selecionadas em tempo de compilação:
//    - ARDUINO definido  -> millis()/delay() do core ESP32.
//    - caso contrário     -> std::chrono/std::thread (env `native` de testes).
// =============================================================================
#pragma once
#include <cstdint>

#if defined(ARDUINO)
  #include <Arduino.h>
namespace core {
inline uint32_t platform_millis() { return ::millis(); }
inline void     platform_delay(uint32_t ms) { ::delay(ms); }
} // namespace core
#else
  #include <chrono>
  #include <thread>
namespace core {
inline uint32_t platform_millis() {
  using namespace std::chrono;
  static const steady_clock::time_point t0 = steady_clock::now();
  return uint32_t(duration_cast<milliseconds>(steady_clock::now() - t0).count());
}
inline void platform_delay(uint32_t ms) {
  std::this_thread::sleep_for(std::chrono::milliseconds(ms));
}
} // namespace core
#endif
