/**
 * @file test_register_decode.cpp
 * @brief Decoding of register buffers into strings and scaled values.
 *
 * The decoders are protected members of FroniusDevice and take a register
 * buffer rather than reading a bus, so a minimal subclass is enough to reach
 * them — no socket, no hardware, no libmodbus context. That subclass is a
 * test double in the plainest sense: it satisfies the abstract interface and
 * does nothing else.
 */

#include "common_registers.h"
#include "fronius_device.h"
#include "meter_registers.h"
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

using Catch::Matchers::WithinAbs;

namespace {

/**
 * Stub device exposing the decoders.
 *
 * onBusConnected/onBusDisconnected are the only pure virtuals; a device that
 * is never attached to a bus will never see them called.
 */
class StubDevice : public FroniusDevice {
public:
  StubDevice() : FroniusDevice(ModbusDeviceConfig{}) {}

  void onBusConnected() override {}
  void onBusDisconnected() override {}

  using FroniusDevice::getModbusDouble;
  using FroniusDevice::getModbusString;
  using FroniusDevice::regs_;
};

/** Register buffer covering the whole address space, as a device holds. */
std::vector<uint16_t> emptyBuffer() { return std::vector<uint16_t>(65536, 0); }

} // namespace

TEST_CASE("ASCII strings decode from register pairs", "[decode]") {
  StubDevice dev;
  auto regs = emptyBuffer();

  // "Fronius", high byte first, null-terminated inside the block.
  regs[C001::MN.ADDR] = 0x4672;
  regs[C001::MN.ADDR + 1] = 0x6f6e;
  regs[C001::MN.ADDR + 2] = 0x6975;
  regs[C001::MN.ADDR + 3] = 0x7300;

  auto res = dev.getModbusString(regs, C001::MN);

  REQUIRE(res.has_value());
  CHECK(*res == "Fronius");
}

TEST_CASE("an unterminated string stops at the block end", "[decode]") {
  StubDevice dev;
  auto regs = emptyBuffer();

  for (int i = 0; i < C001::MN.NB; ++i)
    regs[C001::MN.ADDR + i] = 0x4141; // "AA"

  auto res = dev.getModbusString(regs, C001::MN);

  REQUIRE(res.has_value());
  CHECK(res->size() == static_cast<size_t>(C001::MN.NB) * 2);
}

TEST_CASE("non-printable bytes are rejected", "[decode]") {
  StubDevice dev;
  auto regs = emptyBuffer();

  // A register block full of binary is far more likely to be a misaddressed
  // read than a device with an exotic serial number, so refusing it surfaces
  // the real fault instead of publishing mojibake.
  regs[C001::MN.ADDR] = 0x0102;

  CHECK_FALSE(dev.getModbusString(regs, C001::MN).has_value());
}

TEST_CASE("scaled values apply the scale factor register", "[decode]") {
  StubDevice dev;
  auto regs = emptyBuffer();

  regs[M20X::PHVPHA.ADDR] = 2305;
  regs[M20X::V_SF.ADDR] = static_cast<uint16_t>(-1); // 10^-1

  auto res = dev.getModbusDouble(regs, M20X::PHVPHA, M20X::V_SF);

  REQUIRE(res.has_value());
  CHECK_THAT(*res, WithinAbs(230.5, 1e-9));
}

TEST_CASE("a negative scaled value keeps its sign", "[decode]") {
  StubDevice dev;
  auto regs = emptyBuffer();

  regs[M20X::VAR.ADDR] = static_cast<uint16_t>(-210);
  regs[M20X::VAR_SF.ADDR] = 0;

  auto res = dev.getModbusDouble(regs, M20X::VAR, M20X::VAR_SF);

  REQUIRE(res.has_value());
  CHECK_THAT(*res, WithinAbs(-210.0, 1e-9));
}

TEST_CASE("omitting the scale factor leaves the value unscaled", "[decode]") {
  StubDevice dev;
  auto regs = emptyBuffer();

  regs[M20X::W.ADDR] = 4321;

  auto res = dev.getModbusDouble(regs, M20X::W);

  REQUIRE(res.has_value());
  CHECK_THAT(*res, WithinAbs(4321.0, 1e-9));
}

TEST_CASE("float registers decode in ABCD order", "[decode]") {
  StubDevice dev;
  auto regs = emptyBuffer();

  // As modbus_read_registers() would leave 6.25f: host-order words, most
  // significant first.
  regs[M21X::A.ADDR] = 0x40C8;
  regs[M21X::A.ADDR + 1] = 0x0000;

  auto res = dev.getModbusDouble(regs, M21X::A);

  REQUIRE(res.has_value());
  CHECK_THAT(*res, WithinAbs(6.25, 1e-9));
}

TEST_CASE("a device starts unavailable", "[decode]") {
  StubDevice dev;

  CHECK_FALSE(dev.isReady());
  CHECK(dev.getRegisterMap() == FroniusTypes::RegisterMap::UNAVAILABLE);
}
