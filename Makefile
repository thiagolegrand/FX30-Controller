# =============================================================================
#  Makefile — build/execução dos testes NATIVE sem PlatformIO.
#
#  `pio test -e native` é o portão oficial (ver platformio.ini). Este Makefile
#  espelha esse build usando só clang++/g++, para rodar os mesmos testes em
#  ambientes sem PlatformIO instalado.
#
#  Alvos:
#    make test    -> compila e roda os testes native (default)
#    make clean   -> remove artefatos de build
# =============================================================================
CXX      ?= c++
CXXFLAGS ?= -std=c++17 -O0 -g -Wall -Wextra -pthread
INCLUDES := -Isrc -I.

BUILD := .build

# Fontes de produção compiláveis no host (framework-agnósticas).
SRC := \
  src/protocol/ptpip/PtpIp.cpp \
  src/protocol/ptp/Ptp.cpp \
  src/protocol/sony/SonyCamera.cpp

# Infra + casos de teste.
TEST := \
  test/native/mock/MockCamera.cpp \
  test/native/test_framing.cpp \
  test/native/test_ptp_parsers.cpp \
  test/native/test_integration.cpp \
  test/native/test_props.cpp \
  test/native/test_main.cpp

BIN := $(BUILD)/native_tests

.PHONY: test clean
test: $(BIN)
	@echo "---- running native tests ----"
	@$(BIN)

$(BIN): $(SRC) $(TEST)
	@mkdir -p $(BUILD)
	$(CXX) $(CXXFLAGS) $(INCLUDES) $(SRC) $(TEST) -o $(BIN)

clean:
	rm -rf $(BUILD)
