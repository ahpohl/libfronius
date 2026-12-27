/**
 * @file test_inverter_inputs.cpp
 * @brief Per-input DC readings, and what 0xFFFF in one of them means.
 *
 * 0xFFFF is the SunSpec "not implemented" marker for uint16. Scaled like a
 * measurement it is 655.35 V, which is plausible enough to be stored and
 * averaged. A Primo shows it for a poll or two at a time while awake but not
 * feeding in, so a value read back by hand will usually look fine.
 */

#include "inverter.h"
#include "inverter_registers.h"
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>

using Catch::Matchers::WithinAbs;
using Input = FroniusTypes::Input;

namespace {

/** Inverter without a bus; the getters only read the register buffer. */
class StubInverter : public Inverter {
public:
  StubInverter() : Inverter(nullptr, ModbusDeviceConfig{}) {
    for (const auto &sf : {I160::DCA_SF, I160::DCV_SF, I160::DCW_SF})
      regs_[sf.ADDR] = static_cast<uint16_t>(-2); // 10^-2, as on a Primo
  }

  using FroniusDevice::regs_;
};

struct Reading {
  const char *name;
  Register reg;
  std::expected<double, ModbusError> (Inverter::*get)(Input) const;
  Input input;
};

const std::array<Reading, 6> readings{{
    {"current A", I160::DCA_1, &Inverter::getDcCurrent, Input::A},
    {"voltage A", I160::DCV_1, &Inverter::getDcVoltage, Input::A},
    {"power A", I160::DCW_1, &Inverter::getDcPower, Input::A},
    {"current B", I160::DCA_2, &Inverter::getDcCurrent, Input::B},
    {"voltage B", I160::DCV_2, &Inverter::getDcVoltage, Input::B},
    {"power B", I160::DCW_2, &Inverter::getDcPower, Input::B},
}};

} // namespace

TEST_CASE("only the DC register reading 0xFFFF becomes NaN", "[inverter]") {
  for (const auto &marked : readings) {
    StubInverter inv;
    for (const auto &r : readings)
      inv.regs_[r.reg.ADDR] = 28160;
    inv.regs_[marked.reg.ADDR] = 0xFFFF;

    for (const auto &r : readings) {
      INFO("marked: " << marked.name << ", read: " << r.name);
      auto res = (inv.*r.get)(r.input);

      // NaN, not an error: callers drop the whole sample on an error, and
      // the AC values read in the same poll are valid.
      REQUIRE(res.has_value());
      if (r.reg.ADDR == marked.reg.ADDR)
        CHECK(std::isnan(*res));
      else
        CHECK_THAT(*res, WithinAbs(281.6, 1e-9));
    }
  }
}

TEST_CASE("a zero next to a marked DC input is passed on", "[inverter]") {
  StubInverter inv;

  // The pattern a Primo shows: input A marked, input B all zero. What the
  // firmware means by those zeros is not documented, so they are not guessed
  // to be missing as well.
  for (const auto &r : readings)
    inv.regs_[r.reg.ADDR] = r.input == Input::A ? 0xFFFF : 0;

  for (const auto &r : readings) {
    INFO(r.name);
    auto res = (inv.*r.get)(r.input);

    REQUIRE(res.has_value());
    if (r.input == Input::A)
      CHECK(std::isnan(*res));
    else
      CHECK(*res == 0.0);
  }
}

TEST_CASE("0xFFFE in a DC register is still a measurement", "[inverter]") {
  StubInverter inv;

  for (const auto &r : readings) {
    INFO(r.name);
    inv.regs_[r.reg.ADDR] = 0xFFFE;
    auto res = (inv.*r.get)(r.input);

    REQUIRE(res.has_value());
    CHECK_THAT(*res, WithinAbs(655.34, 1e-9));
  }
}
