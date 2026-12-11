#include "lucci_air_protocol.h"

#include <cassert>
#include <cstdint>
#include <vector>

using namespace esphome::remote_base;

struct CapturedCommand {
  LucciAirCommand command;
  uint16_t code;
};

static const CapturedCommand CAPTURED_COMMANDS[] = {
    {LucciAirCommand::SPEED_1, 0x677},   {LucciAirCommand::SPEED_2, 0x675},
    {LucciAirCommand::SPEED_3, 0x66F},   {LucciAirCommand::SPEED_4, 0x667},
    {LucciAirCommand::SPEED_5, 0x65D},   {LucciAirCommand::SPEED_6, 0x65F},
    {LucciAirCommand::DIRECTION, 0x67B}, {LucciAirCommand::POWER_OFF, 0x67D},
};

static RawTimings make_captured_frame(uint16_t code) {
  RawTimings raw{11600, -390};
  for (uint8_t bit = 0; bit < 12; bit++) {
    const bool one = code & (1U << (11 - bit));
    raw.push_back(one ? 630 : 290);
    raw.push_back(one ? -360 : -700);
  }
  raw.push_back(11600);
  return raw;
}

static void test_captured_sample_and_commands() {
  LucciAirProtocol protocol;
  const RawTimings speed_1_capture{
      11608, -391, 283, -710, 618, -379, 617, -379, 282, -710, 291, -701, 629, -367,
      637,   -359, 630,  -365, 307, -684, 648, -346, 641, -353, 653, -339, 11646,
  };
  auto decoded = protocol.decode(RemoteReceiveData(speed_1_capture));
  assert(decoded.has_value());
  assert(decoded->command == LucciAirCommand::SPEED_1);
  assert(decoded->device_id == 0);
  assert(decoded->variant == LucciAirVariant::CAPTURED_12_BIT);

  for (const auto &entry : CAPTURED_COMMANDS) {
    const RawTimings raw = make_captured_frame(entry.code);
    decoded = protocol.decode(RemoteReceiveData(raw));
    assert(decoded.has_value());
    assert(decoded->command == entry.command);
    assert(decoded->variant == LucciAirVariant::CAPTURED_12_BIT);
  }
}

static void test_captured_transmit_and_rejections() {
  LucciAirProtocol protocol;
  LucciAirData data{};
  data.command = LucciAirCommand::SPEED_1;
  data.variant = LucciAirVariant::CAPTURED_12_BIT;

  RemoteTransmitData encoded;
  protocol.encode(&encoded, data);
  const RawTimings expected = make_captured_frame(0x677);
  assert(encoded.get_data() == expected);

  auto decoded = protocol.decode(RemoteReceiveData(encoded.get_data()));
  assert(decoded.has_value() && decoded->command == LucciAirCommand::SPEED_1);

  const RawTimings unknown_release = make_captured_frame(0x67F);
  assert(!protocol.decode(RemoteReceiveData(unknown_release)).has_value());

  RawTimings malformed = expected;
  malformed[3] = -360;  // A short mark paired with a short space is not a valid bit.
  assert(!protocol.decode(RemoteReceiveData(malformed)).has_value());

  malformed = expected;
  malformed.pop_back();  // A captured frame must end with the separator mark.
  assert(!protocol.decode(RemoteReceiveData(malformed)).has_value());

  data.command = LucciAirCommand::LIGHT_TOGGLE;
  RemoteTransmitData unsupported;
  protocol.encode(&unsupported, data);
  assert(unsupported.get_data().empty());
}

static void test_captured_repeated_frames() {
  LucciAirProtocol protocol;
  RawTimings raw = make_captured_frame(0x677);
  const RawTimings release = make_captured_frame(0x67F);
  raw.insert(raw.end(), release.begin() + 1, release.end());

  const auto decoded = protocol.decode(RemoteReceiveData(raw));
  assert(decoded.has_value());
  assert(decoded->command == LucciAirCommand::SPEED_1);
}

static void test_legacy_default_is_unchanged() {
  LucciAirProtocol protocol;
  LucciAirData data{};
  data.command = LucciAirCommand::SPEED_1;
  data.device_id = 0x2566A9A99A5A6ULL;
  assert(data.variant == LucciAirVariant::LEGACY_81_BIT);

  RemoteTransmitData encoded;
  protocol.encode(&encoded, data);
  assert(encoded.get_data().size() == 819);

  const auto decoded = protocol.decode(RemoteReceiveData(encoded.get_data()));
  assert(decoded.has_value());
  assert(decoded->command == data.command);
  assert(decoded->device_id == data.device_id);
  assert(decoded->variant == LucciAirVariant::LEGACY_81_BIT);
}

int main() {
  test_captured_sample_and_commands();
  test_captured_transmit_and_rejections();
  test_captured_repeated_frames();
  test_legacy_default_is_unchanged();
}
