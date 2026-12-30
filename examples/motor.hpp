#pragma once
#include "../sdk/module.hpp"

namespace eos {
class Motor final : public IDevice {
    Pwm* pwm_ = nullptr;
    Events* events_ = nullptr;
    Sample last_{};
    Ms started_ = 0;
    unsigned duration_ = 0;
    bool fault_ = false;

    Err drive(unsigned duty, unsigned duration, Ms now) {
        const auto m = manifest();
        const auto e = pwm_->write(m.channel, m.gpio, duty, duration);
        if (e != Err::ok) {
            pwm_->kill(m.channel);
            fault_ = true;
            last_ = {};
            return e;
        }
        const bool changed = last_.active != (duty != 0);
        last_ = {static_cast<int>(duty), duty != 0, now};
        started_ = now;
        duration_ = duration;
        if (changed && !events_->post({m.id, duty ? Edge::started : Edge::stopped, last_})) {
            if (duty) {
                const auto stop = drive(0, 0, now); // never recurse on a zero write
                if (stop != Err::ok && stop != Err::full) return stop;
            }
            return Err::full;
        }
        return Err::ok;
    }
public:
    Manifest manifest() const override {
        return {"motor1", haptic_play | cancel, Bus::pwm, 5, 0,
                {1, 70, 120}, pwm_service | event_service};
    }
    Err init(Services s) override {
        if (pwm_) return Err::busy;
        if (!s.pwm || !s.events) return Err::missing;
        pwm_ = s.pwm;
        events_ = s.events;
        last_ = {};
        fault_ = false;
        const auto e = drive(0, 0, 0);
        if (e != Err::ok) { pwm_ = nullptr; events_ = nullptr; }
        return e;
    }
    Err tick(Ms now) override {
        if (!pwm_) return Err::not_ready;
        if (fault_) return Err::io;
        if (last_.active && now - started_ >= duration_) return drive(0, 0, now);
        return Err::ok;
    }
    Err read(Sample& out) const override {
        if (!pwm_) return Err::not_ready;
        if (fault_) return Err::io;
        out = last_;
        return Err::ok;
    }
    Err handle(Command c, Ms now) override {
        if (!pwm_) return Err::not_ready;
        if (fault_) return Err::io; // kill already latched
        if (c.op == Op::stop) return drive(0, 0, now);
        if (c.op != Op::play) return Err::unsupported;
        if (now >= c.expires_at) return Err::expired;
        // Provisional bench limits, not validated for a particular motor.
        if (!c.permille || c.permille > 600 || !c.duration_ms ||
            c.duration_ms > 1000) return Err::invalid;
        if (last_.active) return Err::busy;
        return drive(c.permille, c.duration_ms, now);
    }
    Err shutdown(Ms now) override {
        if (!pwm_) return Err::ok;
        const auto e = fault_ ? Err::io : drive(0, 0, now);
        pwm_ = nullptr;
        events_ = nullptr;
        return e;
    }
};
} // namespace eos
