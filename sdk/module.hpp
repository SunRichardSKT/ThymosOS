#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace eos {
using Ms = std::uint64_t; // monotonic, milliseconds since boot
enum class Err { ok, invalid, unsupported, not_ready, conflict, power,
                 missing, io, expired, busy, full };
enum class Bus { adc1, pwm };
enum Cap : unsigned { pressure_read=1u, touch_edges=2u, haptic_play=4u, cancel=8u };
enum Dep : unsigned { adc_service=1u, pwm_service=2u, event_service=4u };
struct Power { unsigned idle_ma, typical_ma, peak_ma; };
struct Manifest {
    std::string_view id; // static storage, unique instance
    unsigned caps;
    Bus bus;
    int gpio;
    int channel;
    Power power; // 3.3 V profile, provisional
    unsigned requires_services;
};
enum class Op { play, stop };
struct Command {
    Op op;
    unsigned permille = 0;
    unsigned duration_ms = 0;
    Ms expires_at = 0; // local start deadline, assigned by dispatcher
};
struct Sample { int value; bool active; Ms at; }; // raw ADC or PWM permille
enum class Edge { pressed, released, started, stopped };
struct Event { std::string_view source; Edge edge; Sample sample; };

struct Adc {
    virtual ~Adc() = default;
    virtual Err read_raw(int channel, int& raw) = 0;
};
struct Pwm {
    virtual ~Pwm() = default;
    // Adapter binds channel to approved GPIO, starts low and re-arms only
    // after a successful zero write. Nonzero writes require a hardware cutoff.
    virtual Err write(int channel, int gpio, unsigned permille, unsigned limit_ms) = 0;
    virtual void kill(int channel) = 0; // independent, latching disable
};
struct Events {
    virtual ~Events() = default;
    virtual bool post(Event event) = 0; // copy, never block or re-enter a driver
};
struct Services { Adc* adc; Pwm* pwm; Events* events; };
struct IDevice {
    virtual ~IDevice() = default;
    virtual Manifest manifest() const = 0;
    virtual Err init(Services services) = 0; // inactive safe state
    virtual Err tick(Ms now) = 0;
    virtual Err read(Sample& out) const = 0; // last valid sample
    virtual Err handle(Command command, Ms now) = 0;
    virtual Err shutdown(Ms now) = 0;
};

// Minimal two-port profile. The board layer must validate power and ID first.
// Instances and injected services outlive the registry. One owning task only.
class Registry {
    std::array<IDevice*, 2> devices_{};
    unsigned allocated_ma_ = 0;
public:
    Registry() = default;
    Registry(const Registry&) = delete;
    Registry& operator=(const Registry&) = delete;

    IDevice* find(std::string_view id) const {
        for (auto* d : devices_) if (d && d->manifest().id == id) return d;
        return nullptr;
    }
    Err add(IDevice& d, Services s) {
        const auto m = d.manifest();
        const unsigned available = (s.adc ? adc_service : 0u) |
            (s.pwm ? pwm_service : 0u) | (s.events ? event_service : 0u);
        if (m.id.empty() || !m.caps || m.power.idle_ma > m.power.typical_ma ||
            m.power.typical_ma > m.power.peak_ma || !m.power.peak_ma) return Err::invalid;
        if (m.requires_services & ~available) return Err::missing;
        const bool input = m.bus == Bus::adc1 && m.gpio == 4 && m.channel == 3;
        const bool output = m.bus == Bus::pwm && m.gpio == 5 && m.channel == 0;
        if (!input && !output) return Err::conflict;
        if (m.power.peak_ma > (input ? 20u : 150u) ||
            m.power.peak_ma > 160u - allocated_ma_) return Err::power;
        for (auto* other : devices_) {
            if (!other) continue;
            const auto n = other->manifest();
            if (n.id == m.id || n.gpio == m.gpio ||
                (n.bus == m.bus && n.channel == m.channel)) return Err::conflict;
        }
        for (auto& slot : devices_) {
            if (slot) continue;
            const Err e = d.init(s);
            if (e != Err::ok) return e; // init rolls back its own side effects
            slot = &d;
            allocated_ma_ += m.power.peak_ma;
            return Err::ok;
        }
        return Err::full;
    }
    Err clear(Ms now) {
        Err first = Err::ok;
        for (auto i = devices_.size(); i > 0; --i) {
            auto& d = devices_[i-1];
            if (!d) continue;
            const auto e = d->shutdown(now);
            if (first == Err::ok && e != Err::ok) first = e;
            d = nullptr;
        }
        allocated_ma_ = 0;
        return first;
    }
};
} // namespace eos
