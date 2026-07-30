/**
 * @file test_modbus_config.cpp
 * @brief Range checking in the configuration structures.
 *
 * validate() is the last point at which a bad value is cheap to diagnose.
 * Past it, an out-of-range slave ID or a reconnect delay that never grows
 * shows up as a device that mysteriously never answers.
 */

#include "modbus_config.h"
#include <catch2/catch_test_macros.hpp>
#include <stdexcept>

TEST_CASE("a default device config is valid", "[config]") {
  ModbusDeviceConfig cfg;
  CHECK_NOTHROW(cfg.validate());
}

TEST_CASE("slave IDs outside 1-247 are rejected", "[config]") {
  ModbusDeviceConfig cfg;

  cfg.slaveId = 0;
  CHECK_THROWS_AS(cfg.validate(), std::invalid_argument);

  cfg.slaveId = 248;
  CHECK_THROWS_AS(cfg.validate(), std::invalid_argument);

  cfg.slaveId = 247;
  CHECK_NOTHROW(cfg.validate());
}

TEST_CASE("a zero response timeout is rejected", "[config]") {
  ModbusDeviceConfig cfg;
  cfg.secTimeout = 0;
  cfg.usecTimeout = 0;

  // Both zero means libmodbus would wait forever, hanging the bus thread on
  // a device that never answers.
  CHECK_THROWS_AS(cfg.validate(), std::invalid_argument);
}

TEST_CASE("reconnect backoff must be able to grow", "[config]") {
  ModbusDeviceConfig cfg;

  cfg.reconnectDelay = 30;
  cfg.reconnectDelayMax = 30;
  CHECK_THROWS_AS(cfg.validate(), std::invalid_argument);

  cfg.reconnectDelayMax = 31;
  CHECK_NOTHROW(cfg.validate());
}

TEST_CASE("RTU line parameters are range checked", "[config]") {
  ModbusBusConfig cfg;
  ModbusRtuTransport rtu;
  rtu.device = "/dev/ttyUSB0";

  SECTION("parity must be N, E or O") {
    rtu.parity = 'X';
    cfg.transport = rtu;
    CHECK_THROWS_AS(cfg.validate(), std::invalid_argument);
  }

  SECTION("stop bits must be 1 or 2") {
    rtu.stopBits = 3;
    cfg.transport = rtu;
    CHECK_THROWS_AS(cfg.validate(), std::invalid_argument);
  }

  SECTION("data bits must be 5 to 8") {
    rtu.dataBits = 9;
    cfg.transport = rtu;
    CHECK_THROWS_AS(cfg.validate(), std::invalid_argument);
  }

  SECTION("a plausible line passes") {
    cfg.transport = rtu;
    CHECK_NOTHROW(cfg.validate());
    CHECK(cfg.isRtu());
    CHECK_FALSE(cfg.isTcp());
  }
}

TEST_CASE("TCP ports are range checked", "[config]") {
  ModbusBusConfig cfg;
  ModbusTcpTransport tcp;
  tcp.host = "192.0.2.10";

  tcp.port = 0;
  cfg.transport = tcp;
  CHECK_THROWS_AS(cfg.validate(), std::invalid_argument);

  tcp.port = 502;
  cfg.transport = tcp;
  CHECK_NOTHROW(cfg.validate());
  CHECK(cfg.isTcp());
  CHECK(cfg.tcp().host == "192.0.2.10");
}

TEST_CASE("accessing the wrong transport throws", "[config]") {
  ModbusBusConfig cfg;
  cfg.transport = ModbusTcpTransport{"192.0.2.10", 502};

  // The variant is what stops RTU and TCP parameters being mixed up; this
  // pins that it really does refuse rather than returning something empty.
  CHECK_THROWS_AS(cfg.rtu(), std::bad_variant_access);
}
