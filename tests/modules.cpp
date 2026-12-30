// Build with assertions enabled (see README).
#ifdef NDEBUG
#error Enable assertions for this test
#endif
#include "../examples/pressure.hpp"
#include "../examples/motor.hpp"
#include <cassert>
#include <cstdio>
#include <vector>

using namespace eos;
struct FakeAdc final : Adc {
    int raw = 0;
    bool fail = false;
    Err read_raw(int channel, int& out) override {
        assert(channel == 3);
        out = raw;
        return fail ? Err::io : Err::ok;
    }
};
struct FakePwm final : Pwm {
    unsigned duty = 0;
    bool fail = false, killed = false;
    Err write(int ch, int pin, unsigned value, unsigned limit) override {
        assert(ch == 0 && pin == 5 && (value == 0 || limit > 0));
        if (fail) return Err::io;
        assert(!killed || !value);
        if (!value) killed = false;
        duty = value;
        return Err::ok;
    }
    void kill(int ch) override { assert(ch == 0); duty = 0; killed = true; }
};
struct Log final : Events {
    bool full = false;
    std::vector<Event> entries;
    bool post(Event ev) override {
        if (full) return false;
        entries.push_back(ev);
        return true;
    }
};

// One owner, no network. Use fresh state for stopping even if the queue is full.
// The board's body binding resolves the two instance IDs before this loop.
struct LocalRule {
    IDevice& pad;
    IDevice& motor;
    bool held = false;
    Err step(Ms now) {
        const auto p = pad.tick(now);
        Sample sample{};
        const auto r = pad.read(sample);
        const auto m = motor.tick(now);
        if (p != Err::ok || r != Err::ok || m != Err::ok || !sample.active) {
            held = r != Err::ok || sample.active; // require release after a fault
            const auto stop = motor.handle({Op::stop}, now);
            if (stop != Err::ok) return stop;
            if (m != Err::ok) return m;
            return p != Err::ok ? p : r;
        }
        if (held) return Err::ok;
        held = true;
        return motor.handle({Op::play, 400, 500, now + 50}, now);
    }
};

int main() {
    FakeAdc adc;
    FakePwm pwm;
    Log log;
    Pressure pad, duplicate, invalid(10, 20);
    Motor motor;
    Registry registry;
    Services services{&adc, &pwm, &log};
    Sample sample{};
    assert(pad.read(sample) == Err::not_ready);
    assert(registry.add(invalid, services) == Err::invalid);
    assert(registry.add(pad, {nullptr, &pwm, &log}) == Err::missing);
    assert(registry.add(pad, services) == Err::ok);
    assert(registry.add(duplicate, services) == Err::conflict);
    assert(registry.add(motor, services) == Err::ok);
    assert(registry.find("pad1") == &pad && registry.find("motor1") == &motor);
    LocalRule rule{*registry.find("pad1"), *registry.find("motor1")};
    assert(rule.step(0) == Err::ok && !pwm.duty);
    adc.raw = 1800;
    assert(rule.step(5) == Err::ok && pwm.duty == 400);
    adc.raw = 1500;
    assert(rule.step(10) == Err::ok && log.entries.size() == 2);
    adc.raw = 1300;
    assert(rule.step(15) == Err::ok && !pwm.duty);
    assert(log.entries.size() == 4);
    assert(log.entries[0].edge == Edge::pressed && log.entries[1].edge == Edge::started);
    assert(log.entries[2].edge == Edge::released && log.entries[3].edge == Edge::stopped);
    assert(pad.read(sample) == Err::ok && sample.value == 1300 && !sample.active);
    assert(pad.handle({Op::play}, 20) == Err::unsupported);
    assert(motor.handle({Op::play, 400, 10, 20}, 20) == Err::expired);
    assert(motor.handle({Op::play, 601, 10, 30}, 20) == Err::invalid);
    assert(motor.handle({Op::play, 400, 10, 30}, 20) == Err::ok);
    assert(motor.handle({Op::play, 400, 10, 30}, 21) == Err::busy);
    assert(motor.tick(30) == Err::ok && !pwm.duty);
    log.full = true;
    assert(motor.handle({Op::play, 400, 10, 40}, 31) == Err::full && !pwm.duty);
    log.full = false;
    adc.raw = 2000;
    assert(rule.step(40) == Err::ok && pwm.duty);
    log.full = true;
    adc.raw = 0;
    assert(rule.step(45) == Err::full && !pwm.duty);
    log.full = false;
    adc.raw = 2000;
    assert(rule.step(50) == Err::ok && pwm.duty);
    adc.fail = true;
    assert(rule.step(55) == Err::io && !pwm.duty);
    assert(pad.read(sample) == Err::not_ready);
    adc.fail = false;
    adc.raw = 0;
    assert(rule.step(60) == Err::ok);
    adc.raw = 2000;
    assert(rule.step(65) == Err::ok && pwm.duty);
    pwm.fail = true;
    adc.raw = 0;
    assert(rule.step(70) == Err::io && pwm.killed && !pwm.duty);
    assert(registry.clear(75) == Err::io);
    assert(!registry.find("motor1"));
    assert(motor.read(sample) == Err::not_ready);
    pwm.fail = false;
    assert(registry.add(motor, services) == Err::ok && !pwm.duty);
    assert(registry.clear(80) == Err::ok);
    std::puts("EmpathyOS module tests passed");
}
