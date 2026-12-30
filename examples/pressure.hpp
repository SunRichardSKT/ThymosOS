#pragma once
#include "../sdk/module.hpp"

namespace eos {
class Pressure final : public IDevice {
    const int on_, off_; // provisional raw thresholds, rising pressure
    Adc* adc_ = nullptr;
    Events* events_ = nullptr;
    Sample last_{};
    bool valid_ = false;
public:
    explicit Pressure(int on = 1800, int off = 1300) : on_(on), off_(off) {}
    Manifest manifest() const override {
        return {"pad1", pressure_read | touch_edges, Bus::adc1, 4, 3,
                {1, 2, 5}, adc_service | event_service};
    }
    Err init(Services s) override {
        if (adc_) return Err::busy;
        if (!s.adc || !s.events) return Err::missing;
        if (off_ < 0 || on_ <= off_ || on_ > 4095) return Err::invalid;
        adc_ = s.adc;
        events_ = s.events;
        last_ = {};
        valid_ = false;
        return Err::ok;
    }
    Err tick(Ms now) override {
        if (!adc_) return Err::not_ready;
        int raw = 0;
        const auto e = adc_->read_raw(manifest().channel, raw);
        if (e != Err::ok || raw < 0 || raw > 4095) {
            valid_ = false;
            last_ = {};
            return e == Err::ok ? Err::io : e; // owner stops the motor on error
        }
        const bool was = last_.active;
        const bool active = was ? raw > off_ : raw >= on_;
        last_ = {raw, active, now};
        valid_ = true;
        if (active == was) return Err::ok;
        const auto edge = active ? Edge::pressed : Edge::released;
        return events_->post({manifest().id, edge, last_}) ? Err::ok : Err::full;
    }
    Err read(Sample& out) const override {
        if (!valid_) return Err::not_ready;
        out = last_;
        return Err::ok;
    }
    Err handle(Command, Ms) override { return Err::unsupported; }
    Err shutdown(Ms) override {
        adc_ = nullptr;
        events_ = nullptr;
        valid_ = false;
        last_ = {};
        return Err::ok;
    }
};
} // namespace eos
