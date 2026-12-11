#pragma once

#include <cstdint>
#include <optional>
#include <vector>

namespace esphome {
namespace remote_base {

using std::optional;
using RawTimings = std::vector<int32_t>;

class RemoteTransmitData {
 public:
  void mark(uint32_t duration) { this->data_.push_back(duration); }
  void space(uint32_t duration) { this->data_.push_back(-static_cast<int32_t>(duration)); }
  const RawTimings &get_data() const { return this->data_; }

 private:
  RawTimings data_;
};

class RemoteReceiveData {
 public:
  explicit RemoteReceiveData(const RawTimings &data, uint32_t tolerance = 25)
      : data_(data), tolerance_(tolerance) {}

  int32_t size() const { return this->data_.size(); }
  bool peek_mark(uint32_t duration, uint32_t offset = 0) const {
    return this->matches_(duration, offset, true);
  }
  bool peek_space(uint32_t duration, uint32_t offset = 0) const {
    return this->matches_(duration, offset, false);
  }

 private:
  bool matches_(uint32_t duration, uint32_t offset, bool mark) const {
    if (offset >= this->data_.size())
      return false;
    const int32_t actual = this->data_[offset];
    if ((actual > 0) != mark)
      return false;
    const uint32_t absolute = actual > 0 ? actual : -actual;
    const uint32_t difference = absolute > duration ? absolute - duration : duration - absolute;
    return difference * 100 <= duration * this->tolerance_;
  }

  const RawTimings &data_;
  uint32_t tolerance_;
};

template<typename T> class RemoteProtocol {
 public:
  using ProtocolData = T;
};

template<typename... Ts> class RemoteTransmitterActionBase {
 public:
  virtual ~RemoteTransmitterActionBase() = default;
};

template<typename T> class TestTemplatableValue {
 public:
  template<typename... Ts> T value(Ts...) const { return T{}; }
};

}  // namespace remote_base
}  // namespace esphome

#define TEMPLATABLE_VALUE(type, name) ::esphome::remote_base::TestTemplatableValue<type> name##_;
#define DECLARE_REMOTE_PROTOCOL(prefix)
