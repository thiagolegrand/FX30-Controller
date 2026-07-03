// =============================================================================
//  Power.h — HAL de energia (bateria 1750 mAh via M5).
//  Fornece o nível de bateria do PRÓPRIO Cardputer (não da câmera). O nível da
//  câmera, se exposto por PTP, entra depois (M4) via SonyCamera/props.
// =============================================================================
#pragma once
#include <M5Cardputer.h>

namespace hal {

class Power {
public:
  // % de bateria do Cardputer (0..100), ou -1 se indisponível.
  int batteryPercent() {
    int lvl = M5.Power.getBatteryLevel();   // -1 se sem suporte
    return lvl;
  }
};

} // namespace hal
