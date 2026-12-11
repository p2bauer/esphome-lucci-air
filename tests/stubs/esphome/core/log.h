#pragma once

namespace esphome {
namespace remote_base {

template<typename... Args> inline void test_log(const char *, const char *, Args &&...) {}

}  // namespace remote_base
}  // namespace esphome

#define ESP_LOGD(tag, format, ...) ::esphome::remote_base::test_log(tag, format, __VA_ARGS__)
#define ESP_LOGE(tag, format, ...) ::esphome::remote_base::test_log(tag, format, __VA_ARGS__)
#define ESP_LOGV(tag, format, ...) ::esphome::remote_base::test_log(tag, format, __VA_ARGS__)
