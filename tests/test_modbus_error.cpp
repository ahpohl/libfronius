/**
 * @file test_modbus_error.cpp
 * @brief Severity classification of Modbus and system error codes.
 *
 * The classification is not derivable from the errno values themselves — it
 * was settled by watching real hardware fail, including a USB-serial adapter
 * unplugged mid-poll. Nothing in the code records that provenance, so these
 * tests exist to stop a plausible-looking edit from quietly undoing it.
 *
 * Severity is exercised through the public factories rather than by reaching
 * for the private deduceSeverity(), because the factories are what callers
 * actually use.
 */

#include "modbus_error.h"
#include <catch2/catch_test_macros.hpp>
#include <cerrno>

namespace {

ModbusError::Severity severityOf(int code) {
  return ModbusError::custom(code, "test").severity;
}

} // namespace

TEST_CASE("a lost endpoint asks for a fresh connection", "[error]") {
  // EIO, ENODEV and EBADF sit here rather than in TRANSIENT because on an
  // established descriptor they mean the device is gone: an unplugged
  // USB-serial adapter fails every subsequent read instantly, so retrying
  // the same descriptor can only spin.
  CHECK(severityOf(EIO) == ModbusError::Severity::RECONNECT);
  CHECK(severityOf(ENODEV) == ModbusError::Severity::RECONNECT);
  CHECK(severityOf(EBADF) == ModbusError::Severity::RECONNECT);
  CHECK(severityOf(ECONNRESET) == ModbusError::Severity::RECONNECT);
  CHECK(severityOf(EPIPE) == ModbusError::Severity::RECONNECT);
  CHECK(severityOf(EHOSTUNREACH) == ModbusError::Severity::RECONNECT);
}

TEST_CASE("a misconfiguration is fatal, since no retry can fix it", "[error]") {
  CHECK(severityOf(EINVAL) == ModbusError::Severity::FATAL);
  CHECK(severityOf(EACCES) == ModbusError::Severity::FATAL);
  CHECK(severityOf(EMBXILADD) == ModbusError::Severity::FATAL);
  CHECK(severityOf(EMBXILFUN) == ModbusError::Severity::FATAL);
  CHECK(severityOf(EMBXGTAR) == ModbusError::Severity::FATAL);
}

TEST_CASE("a timeout is transient", "[error]") {
  // Correct for RTU and for an unanswered TCP connect(). A read timing out
  // on an established TCP socket is a lost endpoint instead, but only
  // FroniusBus::executeTransaction() can tell the two apart, so it escalates
  // there rather than here.
  CHECK(severityOf(ETIMEDOUT) == ModbusError::Severity::TRANSIENT);

  // ENOENT can only come from open(), so the connection was never
  // established rather than lost.
  CHECK(severityOf(ENOENT) == ModbusError::Severity::TRANSIENT);
}

TEST_CASE("EINTR means shutdown, not failure", "[error]") {
  // Used to unwind blocking calls when the process is stopping, so callers
  // must not treat it as a fault worth reporting or retrying.
  CHECK(severityOf(EINTR) == ModbusError::Severity::SHUTDOWN);
}

TEST_CASE("fromErrno captures the current errno", "[error]") {
  errno = ECONNRESET;
  auto err = ModbusError::fromErrno("reading slave {}", 3);

  CHECK(err.code == ECONNRESET);
  CHECK(err.message == "reading slave 3");
  CHECK(err.severity == ModbusError::Severity::RECONNECT);
}

TEST_CASE("describe() carries message, text and code", "[error]") {
  const auto text =
      ModbusError::custom(EINVAL, "bad register {}", 42).describe();

  CHECK(text.find("bad register 42") != std::string::npos);
  CHECK(text.find("22") != std::string::npos);
}

TEST_CASE("getOrThrow propagates the error as an exception", "[error]") {
  std::expected<int, ModbusError> ok{7};
  CHECK(ModbusError::getOrThrow(ok) == 7);

  std::expected<int, ModbusError> bad{
      std::unexpected(ModbusError::custom(EINVAL, "nope"))};
  CHECK_THROWS_AS(ModbusError::getOrThrow(bad), ModbusError);
}
