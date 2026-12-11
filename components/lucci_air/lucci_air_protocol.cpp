#include "lucci_air_protocol.h"
#include "esphome/core/log.h"

namespace esphome {
namespace remote_base {

static const char *const TAG = "remote.lucci_air";

/**
 * The Lucci Air ceiling fan remote sends out signals in pairs.
 * Each button press sends 5 repetitions of command start, then 5 repetitions of command end.
 * Each signal consists of 81 bits where:
 * - A narrow pulse (290us) represents a logical 0
 * - A wide pulse (875us) represents a logical 1
 * - The signal is given in reverse order, so the least significant bit is sent first
 * - Between each pulse is 5000us
 * - Between command pairs is 10000us
 *
 * Signal structure:
 * - First 50 bits: Device ID
 * - Remaining 31 bits: Command
 */

static const uint8_t SEQUENCE_LEN = 81;        // 50 device ID + 31 command bits
static const uint16_t BIT_ZERO_US = 290;       // A narrow pulse signaling logical 0
static const uint16_t BIT_ONE_US = 875;        // A wide pulse signaling logical 1
static const uint16_t GAP_US = 5000;           // Gap between signals
static const uint16_t COMMAND_GAP_US = 10000;  // Gap between command pairs

// Timings reconstructed from the user's remote capture. One frame contains a leading
// separator, a short space, 12 mark/space pairs, then the next separator.
static const uint16_t CAPTURED_SEPARATOR_US = 11600;
static const uint16_t CAPTURED_START_SPACE_US = 390;
static const uint16_t CAPTURED_ZERO_MARK_US = 290;
static const uint16_t CAPTURED_ZERO_SPACE_US = 700;
static const uint16_t CAPTURED_ONE_MARK_US = 630;
static const uint16_t CAPTURED_ONE_SPACE_US = 360;
static const uint8_t CAPTURED_BITS = 12;
static const uint8_t CAPTURED_FRAME_TIMINGS = 2 + CAPTURED_BITS * 2 + 1;

namespace {

struct LucciAirCommandEntry {
  LucciAirCommand command;
  const char *name;
  uint32_t value;
  uint16_t captured_value;
};

// Flat, flash-resident lookup table. Linear search is cheaper than std::map for ~14 entries
// and avoids the 2KB+ red-black tree overhead.
constexpr LucciAirCommandEntry COMMANDS[] = {
    {LucciAirCommand::DIRECTION, "direction", 0x1AAA9AAA, 0x67B},
    {LucciAirCommand::SPEED_1, "speed_1", 0x16AA96AA, 0x677},
    {LucciAirCommand::SPEED_2, "speed_2", 0x29AAA9AA, 0x675},
    {LucciAirCommand::SPEED_3, "speed_3", 0x2A6AAA6A, 0x66F},
    {LucciAirCommand::SPEED_4, "speed_4", 0x15AA95AA, 0x667},
    {LucciAirCommand::SPEED_5, "speed_5", 0x25AAA5AA, 0x65D},
    {LucciAirCommand::SPEED_6, "speed_6", 0x26AAA6AA, 0x65F},
    {LucciAirCommand::POWER_OFF, "power_off", 0x19AA99AA, 0x67D},
    {LucciAirCommand::TIMER_1H, "timer_1h", 0x166A966A, 0},
    {LucciAirCommand::TIMER_4H, "timer_4h", 0x266AA66A, 0},
    {LucciAirCommand::TIMER_8H, "timer_8h", 0x1A6A9A6A, 0},
    {LucciAirCommand::LIGHT_TOGGLE, "light_toggle", 0x196A996A, 0},
    {LucciAirCommand::SPEED_CYCLE, "speed_cycle", 0x1A9A9A9A, 0},
    {LucciAirCommand::AWAY, "away", 0x2A9AAA9A, 0},
};

}  // namespace

uint32_t LucciAirProtocol::command_to_start_value(LucciAirCommand command) {
  for (const auto &entry : COMMANDS) {
    if (entry.command == command)
      return entry.value;
  }
  return 0;
}

LucciAirCommand LucciAirProtocol::value_to_command(uint32_t command_value) {
  for (const auto &entry : COMMANDS) {
    if (entry.value == command_value || (entry.value ^ COMMAND_END_MASK) == command_value)
      return entry.command;
  }
  return LucciAirCommand::UNKNOWN;
}

uint16_t LucciAirProtocol::command_to_captured_value(LucciAirCommand command) {
  for (const auto &entry : COMMANDS) {
    if (entry.command == command)
      return entry.captured_value;
  }
  return 0;
}

LucciAirCommand LucciAirProtocol::captured_value_to_command(uint16_t command_value) {
  for (const auto &entry : COMMANDS) {
    if (entry.captured_value != 0 && entry.captured_value == command_value)
      return entry.command;
  }
  return LucciAirCommand::UNKNOWN;
}

const char *LucciAirProtocol::command_to_string(LucciAirCommand command) {
  for (const auto &entry : COMMANDS) {
    if (entry.command == command)
      return entry.name;
  }
  return "unknown";
}

const char *LucciAirProtocol::variant_to_string(LucciAirVariant variant) {
  switch (variant) {
    case LucciAirVariant::LEGACY_81_BIT:
      return "legacy_81_bit";
    case LucciAirVariant::CAPTURED_12_BIT:
      return "captured_12_bit";
  }
  return "unknown";
}

void LucciAirProtocol::encode_bit(RemoteTransmitData *dst, bool value, bool mark) const {
  uint16_t duration = value ? BIT_ONE_US : BIT_ZERO_US;
  if (mark) {
    dst->mark(duration);
  } else {
    dst->space(duration);
  }
}

void LucciAirProtocol::encode_signal_with_command(RemoteTransmitData *dst, uint32_t command, uint64_t device_id) {
  // Encode Device ID bits (0-49)
  for (uint8_t i = 0; i < 50; i++) {
    this->encode_bit(dst, device_id & (1ULL << i), i % 2 == 0);
  }

  // Encode Command bits (50-80)
  for (uint8_t i = 0; i < 31; i++) {
    this->encode_bit(dst, command & (1UL << i), (50 + i) % 2 == 0);
  }
}

void LucciAirProtocol::encode(RemoteTransmitData *dst, const LucciAirData &data) {
  if (data.variant == LucciAirVariant::CAPTURED_12_BIT) {
    this->encode_captured(dst, data);
    return;
  }
  if (data.variant != LucciAirVariant::LEGACY_81_BIT) {
    ESP_LOGE(TAG, "Unknown Lucci Air protocol variant (enum=%u)", static_cast<uint8_t>(data.variant));
    return;
  }

  uint32_t command_start = command_to_start_value(data.command);
  if (command_start == 0) {
    ESP_LOGE(TAG, "Unknown Lucci Air command (enum=%u)", static_cast<uint8_t>(data.command));
    return;
  }

  ESP_LOGD(TAG, "Encoding Lucci Air signal for command: %s", command_to_string(data.command));
  uint32_t command_end = command_start ^ COMMAND_END_MASK;

  // Send 5 repetitions of command start
  for (uint8_t rep = 0; rep < 5; rep++) {
    if (rep > 0) {
      dst->space(GAP_US);
    }
    this->encode_signal_with_command(dst, command_start, data.device_id);
  }

  // Gap between command pairs
  dst->space(COMMAND_GAP_US);

  // Send 5 repetitions of command end
  for (uint8_t rep = 0; rep < 5; rep++) {
    if (rep > 0) {
      dst->space(GAP_US);
    }
    this->encode_signal_with_command(dst, command_end, data.device_id);
  }
}

void LucciAirProtocol::encode_captured(RemoteTransmitData *dst, const LucciAirData &data) const {
  const uint16_t command = command_to_captured_value(data.command);
  if (command == 0) {
    ESP_LOGE(TAG, "Command %s is not supported by the captured 12-bit variant", command_to_string(data.command));
    return;
  }

  dst->mark(CAPTURED_SEPARATOR_US);
  dst->space(CAPTURED_START_SPACE_US);
  for (uint8_t i = 0; i < CAPTURED_BITS; i++) {
    const bool bit = command & (1U << (CAPTURED_BITS - i - 1));
    dst->mark(bit ? CAPTURED_ONE_MARK_US : CAPTURED_ZERO_MARK_US);
    dst->space(bit ? CAPTURED_ONE_SPACE_US : CAPTURED_ZERO_SPACE_US);
  }
  dst->mark(CAPTURED_SEPARATOR_US);
}

optional<bool> LucciAirProtocol::decode_bit(RemoteReceiveData &src, bool is_mark, uint8_t bit_position) const {
  if (is_mark) {
    if (src.peek_mark(BIT_ONE_US, bit_position))
      return true;
    if (src.peek_mark(BIT_ZERO_US, bit_position))
      return false;
    ESP_LOGV(TAG, "Failed to decode mark at bit %d", bit_position);
    return {};
  }
  if (src.peek_space(BIT_ONE_US, bit_position))
    return true;
  if (src.peek_space(BIT_ZERO_US, bit_position))
    return false;
  ESP_LOGV(TAG, "Failed to decode space at bit %d", bit_position);
  return {};
}

optional<LucciAirData> LucciAirProtocol::decode(RemoteReceiveData src) {
  if (src.size() >= 2 && src.peek_mark(CAPTURED_SEPARATOR_US, 0) &&
      src.peek_space(CAPTURED_START_SPACE_US, 1)) {
    return this->decode_captured(src);
  }

  LucciAirData data{};

  // Need at least SEQUENCE_LEN
  if (src.size() < SEQUENCE_LEN) {
    return {};
  }

  uint32_t raw_command = 0;
  data.device_id = 0;

  // Decode all bits in the sequence
  for (uint8_t i = 0; i < SEQUENCE_LEN; i++) {
    bool is_mark = (i % 2 == 0);
    auto bit_result = decode_bit(src, is_mark, i);
    if (!bit_result.has_value()) {
      return {};
    }
    if (!*bit_result) {
      continue;
    }

    if (i < 50) {
      // Device ID bits (0-49)
      data.device_id |= (1ULL << i);
    } else {
      // Command bits (50-80)
      raw_command |= (1UL << (i - 50));
    }
  }

  data.command = value_to_command(raw_command);
  return data;
}

optional<LucciAirData> LucciAirProtocol::decode_captured(RemoteReceiveData src) const {
  if (src.size() < CAPTURED_FRAME_TIMINGS)
    return {};
  if (!src.peek_mark(CAPTURED_SEPARATOR_US, CAPTURED_FRAME_TIMINGS - 1))
    return {};

  uint16_t command_value = 0;
  for (uint8_t i = 0; i < CAPTURED_BITS; i++) {
    const uint32_t mark_offset = 2 + i * 2;
    const uint32_t space_offset = mark_offset + 1;
    const bool one = src.peek_mark(CAPTURED_ONE_MARK_US, mark_offset) &&
                     src.peek_space(CAPTURED_ONE_SPACE_US, space_offset);
    const bool zero = src.peek_mark(CAPTURED_ZERO_MARK_US, mark_offset) &&
                      src.peek_space(CAPTURED_ZERO_SPACE_US, space_offset);
    if (one == zero)
      return {};
    command_value = (command_value << 1) | (one ? 1 : 0);
  }

  const LucciAirCommand command = captured_value_to_command(command_value);
  if (command == LucciAirCommand::UNKNOWN)
    return {};

  LucciAirData data{};
  data.command = command;
  data.device_id = 0;
  data.variant = LucciAirVariant::CAPTURED_12_BIT;
  return data;
}

void LucciAirProtocol::dump(const LucciAirData &data) {
  ESP_LOGD(TAG, "Received Lucci Air: variant=%s, command=%s, device_id=0x%llX",
           variant_to_string(data.variant), command_to_string(data.command), data.device_id);
}

}  // namespace remote_base
}  // namespace esphome
