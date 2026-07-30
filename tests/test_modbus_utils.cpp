/**
 * @file test_modbus_utils.cpp
 * @brief Encoding and decoding of Modbus register values.
 *
 * These assert against the wire contract — the exact register words a value
 * must occupy — rather than against the library's own inverse function.
 * That distinction is not academic: the float encoding was wrong for a long
 * time while an encode-then-decode test would have passed, because both
 * sides shared the same mistaken byte order and cancelled it out.
 */

#include "common_registers.h"
#include "meter_registers.h"
#include "modbus_utils.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cstring>

using Catch::Matchers::WithinAbs;

namespace {

/** RAII wrapper so a failing assertion cannot leak the mapping. */
struct Mapping {
  modbus_mapping_t *m;
  Mapping() : m(modbus_mapping_new(0, 0, 65535, 0)) { REQUIRE(m != nullptr); }
  ~Mapping() { modbus_mapping_free(m); }
  Mapping(const Mapping &) = delete;
  Mapping &operator=(const Mapping &) = delete;
  uint16_t at(int addr) const { return m->tab_registers[addr]; }
};

} // namespace

TEST_CASE("float registers are packed as host-order words", "[utils][float]") {
  Mapping map;

  // Regression: packToModbus used modbus_set_float_abcd(), which writes raw
  // wire bytes, while modbus_reply() re-serialises each entry as a host-order
  // uint16. On a little-endian host that swapped the bytes inside every word,
  // so 6.25 was served as 0xC840 0x0000 instead of 0x40C8 0x0000.
  REQUIRE(ModbusUtils::packToModbus<float>(map.m, M21X::A, 6.25f).has_value());

  CHECK(map.at(M21X::A.ADDR) == 0x40C8);
  CHECK(map.at(M21X::A.ADDR + 1) == 0x0000);

  SECTION("a negative value keeps its sign bit in the high word") {
    REQUIRE(
        ModbusUtils::packToModbus<float>(map.m, M21X::W, -1.0f).has_value());
    CHECK(map.at(M21X::W.ADDR) == 0xBF80);
    CHECK(map.at(M21X::W.ADDR + 1) == 0x0000);
  }

  SECTION("zero is all zero words") {
    REQUIRE(
        ModbusUtils::packToModbus<float>(map.m, M21X::VA, 0.0f).has_value());
    CHECK(map.at(M21X::VA.ADDR) == 0x0000);
    CHECK(map.at(M21X::VA.ADDR + 1) == 0x0000);
  }
}

TEST_CASE("32-bit integers are packed most significant word first", "[utils]") {
  Mapping map;

  // "SunS" — the marker a client reads to recognise a SunSpec device, so its
  // word order is the one thing in the common block that must not drift.
  REQUIRE(ModbusUtils::packToModbus<uint32_t>(map.m, C001::SID, 0x53756e53)
              .has_value());

  CHECK(map.at(C001::SID.ADDR) == 0x5375);
  CHECK(map.at(C001::SID.ADDR + 1) == 0x6e53);
}

TEST_CASE("scaled integers store value and exponent separately", "[utils]") {
  Mapping map;

  SECTION("one decimal place") {
    REQUIRE(ModbusUtils::packToModbus(map.m, M20X::PHVPHA, M20X::V_SF, 230.5, 1)
                .has_value());
    CHECK(static_cast<int16_t>(map.at(M20X::PHVPHA.ADDR)) == 2305);
    CHECK(static_cast<int16_t>(map.at(M20X::V_SF.ADDR)) == -1);
  }

  SECTION("three decimal places") {
    REQUIRE(ModbusUtils::packToModbus(map.m, M20X::APHA, M20X::A_SF, 6.25, 3)
                .has_value());
    CHECK(static_cast<int16_t>(map.at(M20X::APHA.ADDR)) == 6250);
    CHECK(static_cast<int16_t>(map.at(M20X::A_SF.ADDR)) == -3);
  }

  SECTION("no decimal places leaves the value unscaled") {
    REQUIRE(ModbusUtils::packToModbus(map.m, M20X::W, M20X::W_SF, 4321.0, 0)
                .has_value());
    CHECK(static_cast<int16_t>(map.at(M20X::W.ADDR)) == 4321);
    CHECK(static_cast<int16_t>(map.at(M20X::W_SF.ADDR)) == 0);
  }

  SECTION("a negative value survives scaling") {
    REQUIRE(ModbusUtils::packToModbus(map.m, M20X::VAR, M20X::VAR_SF, -210.0, 0)
                .has_value());
    CHECK(static_cast<int16_t>(map.at(M20X::VAR.ADDR)) == -210);
  }
}

TEST_CASE("strings are packed two characters per register", "[utils]") {
  Mapping map;

  REQUIRE(ModbusUtils::packToModbus<std::string>(map.m, C001::MN, "Fronius")
              .has_value());

  // High byte first, so "Fr" is 0x4672.
  CHECK(map.at(C001::MN.ADDR) == 0x4672);
  CHECK(map.at(C001::MN.ADDR + 1) == 0x6f6e);
}

TEST_CASE("an over-long string is rejected rather than truncated", "[utils]") {
  Mapping map;

  // Serving a silently truncated serial number would be worse than failing:
  // the client would believe a wrong identity rather than none.
  const std::string tooLong(C001::MN.NB * 2 + 1, 'x');
  auto res = ModbusUtils::packToModbus<std::string>(map.m, C001::MN, tooLong);

  REQUIRE_FALSE(res.has_value());
  CHECK(res.error().code == EINVAL);
}

TEST_CASE("packing into a null mapping fails instead of crashing", "[utils]") {
  auto res = ModbusUtils::packToModbus<float>(nullptr, M21X::A, 1.0f);

  REQUIRE_FALSE(res.has_value());
  CHECK(res.error().code == EINVAL);
}

TEST_CASE("32-bit register decoding honours word order", "[utils]") {
  // Buffer as modbus_read_registers() would leave it: host-order words.
  const uint16_t regs[2] = {0x1234, 0x5678};

  CHECK(ModbusUtils::modbus_get_uint32(regs) == 0x12345678u);
  CHECK(ModbusUtils::modbus_get_uint32(regs, true) == 0x56781234u);
}

TEST_CASE("byte swapping is its own inverse", "[utils]") {
  CHECK(ModbusUtils::swapBytes16(0x1234) == 0x3412);
  CHECK(ModbusUtils::swapBytes16(ModbusUtils::swapBytes16(0xABCD)) == 0xABCD);
}
