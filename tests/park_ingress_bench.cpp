// SPDX-License-Identifier: MPL-2.0
// Bench-only Manager ingress model. No car I/O, transport, SDK or app linkage.
#if !defined(NBT_HOST_PARK_BENCH_ONLY) || defined(__QNXNTO__) || defined(__QNX__) || \
    defined(__arm__) || defined(__aarch64__) || defined(_M_ARM) || defined(_M_ARM64)
#error This fixture is for host simulation only; never build it for a head unit.
#endif

#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>

namespace {
using Tick = std::uint64_t;
// Fixture-only bounds, not validated vehicle limits.
constexpr Tick kMaxAge = 100;
constexpr Tick kMaxClockUncertainty = 5;

enum class Engagement { Park, NotPark, Unknown };
// Exists only after a simulated producer's authenticated, source-qualified ingress.
// 'epoch' is the local connection generation; it cannot vouch for sample freshness.
struct Sample {
    Tick epoch, sequence, captured_earliest, captured_latest;
    bool qualified;
    Engagement engagement;
};

bool same(const Sample& a, const Sample& b) {
    return a.epoch == b.epoch && a.sequence == b.sequence &&
           a.captured_earliest == b.captured_earliest &&
           a.captured_latest == b.captured_latest &&
           a.qualified == b.qualified && a.engagement == b.engagement;
}

class ParkIngress {
public:
    // All events, expiry and consumption use one serialized fake monotonic clock.
    void connect(Tick generation, Tick now) {
        if (!advance(now)) return;
        close(now);
        if (generation > greatest_generation_) {
            active_ = greatest_generation_ = generation;
        }
    }

    // For EOF, producer restart, foreground loss, or integrity uncertainty.
    void disconnected(Tick now) {
        if (advance(now)) close(now);
    }

    void receive(const Sample& s, Tick now) {
        if (!advance(now) || !active_) return;
        if (s.epoch != active_ || !s.sequence) {
            close(now);
            return;
        }
        if (s.sequence == last_.sequence && same(s, last_)) return;  // Never renew age.
        if (s.sequence <= last_.sequence) {
            // A conflicting replay may indicate a broken stream; demand reconnect.
            close(now);
            return;
        }

        const bool gap = last_.sequence && s.sequence - last_.sequence != 1;
        last_ = s;
        if (!s.qualified || s.captured_earliest > s.captured_latest ||
            s.captured_latest > now ||
            s.captured_latest - s.captured_earliest > kMaxClockUncertainty ||
            s.captured_earliest < greatest_capture_) {
            revoke(now);
            return;
        }
        greatest_capture_ = s.captured_earliest;
        if (gap || s.engagement != Engagement::Park || s.captured_earliest <= rearm_after_ ||
            now - s.captured_earliest >= kMaxAge) {
            revoke(now);
            return;
        }

        if (!grant_) {
            if (grant_counter_ == std::numeric_limits<Tick>::max()) {
                close(now);
                return;
            }
            grant_ = ++grant_counter_;
        }
        acquired_ = s.captured_earliest;
    }

    Tick grant(Tick now) {
        return advance(now) ? grant_ : 0;
    }
    bool can_commit(Tick original_grant, Tick now) {
        return original_grant && original_grant == grant(now);
    }

private:
    void revoke(Tick now) {
        grant_ = 0;
        rearm_after_ = now;
    }
    void close(Tick now) {
        revoke(now);
        active_ = 0;
        last_ = {};
        greatest_capture_ = 0;
    }
    bool advance(Tick now) {
        if (now < last_now_) {
            close(last_now_);
            return false;
        }
        last_now_ = now;
        if (grant_ && now - acquired_ >= kMaxAge) revoke(now);
        return true;
    }
    Tick last_now_ = 0, active_ = 0, greatest_generation_ = 0, greatest_capture_ = 0;
    Tick rearm_after_ = 0, acquired_ = 0, grant_ = 0, grant_counter_ = 0;
    Sample last_{};
};

unsigned checks;
void check(bool good, const char* what) {
    ++checks;
    if (good) return;
    std::cerr << "FAIL: " << what << '\n';
    std::exit(EXIT_FAILURE);
}

Sample sample(Tick e, Tick seq, Tick captured, Engagement state = Engagement::Park) {
    return {e, seq, captured, captured, true, state};
}

void expiry_and_replay() {
    ParkIngress gate;
    gate.connect(1, 10);
    check(!gate.grant(10), "connection is not an observation");
    auto parked = sample(1, 1, 20);
    gate.receive(parked, 28);
    const auto token = gate.grant(28);
    check(token != 0, "new qualified observation opens");
    for (Tick now = 30; now < 120; ++now) {
        gate.receive(parked, now);
        check(gate.can_commit(token, now), "duplicate not mistaken for loss before original expiry");
    }
    gate.receive(parked, 120);
    check(!gate.can_commit(token, 120), "duplicates never renew; exact boundary locked");
    gate.receive(sample(1, 2, 110), 121);
    check(!gate.grant(121), "packet captured before expiry barrier cannot re-open");
    gate.receive(sample(1, 3, 123), 124);
    check(gate.grant(124) && !gate.can_commit(token, 124), "fresh grant rejects old gesture");
}

void revoke_and_reconnect() {
    ParkIngress gate;
    gate.connect(1, 0);
    gate.receive(sample(1, 1, 1), 2);
    const auto token = gate.grant(2);
    gate.receive(sample(1, 2, 3, Engagement::NotPark), 4);
    check(token && !gate.can_commit(token, 4), "non-Park immediately revokes");
    gate.receive(sample(1, 3, 4), 5);
    check(!gate.grant(5), "queued pre-barrier observation cannot reopen");
    gate.receive(sample(1, 4, 6), 7);
    check(gate.grant(7), "post-barrier acquisition can reopen");
    gate.receive(sample(1, 5, 8, Engagement::Unknown), 9);
    check(!gate.grant(9), "explicit Unknown revokes");
    gate.receive(sample(1, 6, 10), 11);
    check(gate.grant(11), "a subsequent independent good acquisition can reopen");
    gate.disconnected(12);
    check(!gate.grant(12), "EOF/foreground loss immediately revokes");
    gate.connect(1, 13);
    gate.receive(sample(1, 7, 14), 15);
    check(!gate.grant(15), "an old connection generation cannot be re-armed");
    gate.connect(2, 16);
    gate.receive(sample(1, 7, 17), 18);
    gate.receive(sample(2, 1, 19), 20);
    check(!gate.grant(20), "a wrong-epoch packet faults the connection");
    gate.connect(3, 21);
    gate.receive(sample(3, 1, 22), 23);
    check(gate.grant(23) && !gate.can_commit(token, 23), "fresh epoch and observation; no old token");
}

void faults_and_clock() {
    ParkIngress gate;
    gate.connect(1, 10);
    gate.receive(sample(1, 1, 11), 12);
    gate.receive(sample(1, 3, 13), 14);
    check(!gate.grant(14), "sequence gap revokes even if next packet is Park");
    gate.receive(sample(1, 4, 15), 16);
    check(gate.grant(16), "new acquisition after a gap barrier");
    auto unqualified = sample(1, 5, 17);
    unqualified.qualified = false;
    gate.receive(unqualified, 18);
    check(!gate.grant(18), "quality loss revokes");
    gate.receive(sample(1, 6, 21), 20);
    check(!gate.grant(20), "future time cannot grant");
    auto wide = sample(1, 7, 22);
    wide.captured_latest += kMaxClockUncertainty + 1;
    gate.receive(wide, 29);
    check(!gate.grant(29), "unbounded measurement age cannot grant");
    auto bounded = sample(1, 8, 31);
    bounded.captured_latest += kMaxClockUncertainty;
    gate.receive(bounded, 37);
    const auto token = gate.grant(37);
    check(token && gate.can_commit(token, 130), "bounded clock accepted up to oldest possible age");
    check(!gate.can_commit(token, 131), "expiry uses early clock bound, not latest/receipt");
    gate.receive(sample(1, 9, 132), 133);
    check(gate.grant(133), "clock model still processes newer samples");
    auto conflicting = sample(1, 9, 134);
    gate.receive(conflicting, 135);
    check(!gate.grant(135), "same sequence with changed time is never a renewal");
    gate.connect(2, 136);
    gate.receive(sample(2, 1, 137), 138);
    check(gate.grant(138) && !gate.grant(137) && !gate.grant(139), "clock regression closes");
}

void integer_edges() {
    ParkIngress gate;
    const Tick end = std::numeric_limits<Tick>::max();
    gate.connect(1, end - 100);
    gate.receive(sample(1, end, end - 99), end - 98);
    check(gate.grant(end - 1), "uint64 endpoint does not wrap expiry subtraction");
    gate.receive(sample(1, 0, end), end);
    check(!gate.grant(end), "wrapped sequence closes");
}

}  // namespace

int main() {
    expiry_and_replay();
    revoke_and_reconnect();
    faults_and_clock();
    integer_edges();
    std::cout << "Host-only Park ingress: " << checks << " checks passed\n";
}
