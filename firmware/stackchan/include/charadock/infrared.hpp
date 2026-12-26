// SPDX-License-Identifier: Apache-2.0
#pragma once
#include <Arduino.h>
#include <IRsend.h>
#include <driver/rmt.h>
#include <freertos/ringbuf.h>
#include <vector>
#include <array>
#include <esp_system.h>

namespace charadock {
class Infrared {
  // K151 RX is active-low. Two microsecond ticks accommodate Hitachi's
  // roughly 49 ms leader space without splitting it into two messages.
  static constexpr auto rx = RMT_CHANNEL_4;
  IRsend sender_{5};
  void sendPulses(const uint16_t *pulses, size_t count) {
    // Same transmitter and carrier as M5Stack's official K151 IR/Send example.
    sender_.begin();
    sender_.sendRaw(pulses, count, 38);
  }
  RingbufHandle_t ring_ = nullptr;
  uint32_t bootId_ = 0;
  std::array<uint64_t, 16> sentIds_{};
  size_t nextSent_ = 0;
  uint16_t token_ = 0;
  bool network_ = false;
  uint32_t started_ = 0;
  bool listening_ = false;
  std::vector<uint8_t> result_;

  void finish(uint8_t status) {
    if (listening_) { rmt_rx_stop(rx); rmt_driver_uninstall(rx); ring_ = nullptr; }
    listening_ = false;
    result_.assign(1, status);
  }
 public:
  uint32_t bootId() {
    while (!bootId_) bootId_ = esp_random();
    return bootId_;
  }
  bool owns(uint16_t token, bool net) const { return token && token == token_ && net == network_; }
  bool begin(uint16_t token, bool net) {
    if (owns(token, net) && millis() - started_ < 19500) return true;
    if (!token || listening_) return false;
    token_ = token; network_ = net; started_ = millis();
    rmt_config_t config = RMT_DEFAULT_CONFIG_RX(GPIO_NUM_10, rx);
    config.clk_div = 160;
    config.mem_block_num = 2;
    config.rx_config.idle_threshold = 31000;
    config.rx_config.filter_ticks_thresh = 120;
    if (rmt_config(&config) != ESP_OK || rmt_driver_install(rx, 8192, 0) != ESP_OK) { token_ = 0; return false; }
    if (rmt_get_ringbuf_handle(rx, &ring_) != ESP_OK || !ring_ || rmt_rx_start(rx, true) != ESP_OK) {
      rmt_driver_uninstall(rx); ring_ = nullptr; token_ = 0; return false;
    }
    result_.assign(1, 0); listening_ = true;
    return true;
  }
  void update() {
    if (!listening_) return;
    if (millis() - started_ >= 15000) { finish(2); return; }
    size_t count = 0;
    auto *items = static_cast<rmt_item32_t*>(xRingbufferReceive(ring_, &count, 0));
    if (!items) return;
    std::vector<uint8_t> data{1};
    uint32_t total = 0;
    bool mark = true, valid = true;
    auto append = [&](unsigned level, unsigned ticks) {
      if (!ticks || (data.size() == 1 && level)) return;
      const uint32_t us = ticks * 2;
      if ((level == 0) != mark || us < 40 || us > 65000 ||
          (total += us) > 1200000 || data.size() >= 2047) { valid = false; return; }
      data.push_back(us & 255); data.push_back(us >> 8);
      mark = !mark;
    };
    for (size_t i = 0; valid && i < count / sizeof(*items); ++i) {
      append(items[i].level0, items[i].duration0);
      append(items[i].level1, items[i].duration1);
    }
    vRingbufferReturnItem(ring_, items);
    if (data.size() <= 13) return;
    if (!valid) { finish(3); return; }
    if (mark) data.resize(data.size() - 2); // The last idle space is not transmitted.
    finish(1); result_.swap(data);
  }
  const std::vector<uint8_t>& result() const { return result_; }
  void cancel() { finish(2); token_ = 0; }
  // Optical test: drive the normal TX path and look for the same distinctive
  // envelope on the separate RX pin. A USB ACK alone cannot prove this.
  uint8_t opticalCheck() {
    if (listening_ || !begin(0xfffe, false)) return 2;
    // Non-appliance pattern, alternating short/long spaces, no protocol address.
    constexpr uint16_t probe[] = {2500,1700,600,600,600,1200,600,1800,600,800,600,1500,600};
    delay(8);
    sendPulses(probe, sizeof(probe)/sizeof(*probe));
    const auto start = millis();
    while (listening_ && millis() - start < 180) { update(); delay(2); }
    bool match = result_.size() == 1 + sizeof(probe) && result_[0] == 1;
    for (size_t i = 0; match && i + 1 < sizeof(probe)/sizeof(*probe); i += 2) {
      const size_t offset = 1 + i*2;
      const int actual = (result_[offset] | result_[offset+1]<<8) + (result_[offset+2] | result_[offset+3]<<8);
      const int expected = probe[i] + probe[i+1];
      match = abs(actual - expected) <= expected/5;
    }
    cancel();
    return match ? 1 : 0;
  }
  bool transmitOnce(const std::vector<uint8_t>& packet) {
    if (packet.size() < 26 || packet.size() > 2058) return false;
    uint32_t boot; uint64_t id;
    memcpy(&boot, packet.data(), sizeof(boot));
    memcpy(&id, packet.data() + 4, sizeof(id));
    if (boot != bootId() || id == 0) return false;
    for (const auto sent : sentIds_) if (sent == id) return true;
    if (!transmit({packet.begin() + 12, packet.end()})) return false;
    sentIds_[nextSent_] = id;
    nextSent_ = (nextSent_ + 1) % sentIds_.size();
    return true;
  }
  bool transmit(const std::vector<uint8_t>& bytes) {
    if (listening_ || bytes.size() < 14 || bytes.size() > 2046 || bytes.size() % 2) return false;
    std::vector<uint16_t> pulses;
    pulses.reserve(bytes.size()/2);
    uint32_t total = 0;
    for (size_t i = 0; i < bytes.size(); i += 2) {
      const uint16_t us = bytes[i] | (static_cast<uint16_t>(bytes[i+1]) << 8);
      if (us < 40 || us > 65000 || (total += us) > 1200000) return false;
      pulses.push_back(us);
    }
    sendPulses(pulses.data(), pulses.size());
    return true;
  }
};
}
