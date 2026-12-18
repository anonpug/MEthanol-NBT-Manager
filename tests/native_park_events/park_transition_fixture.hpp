// SPDX-License-Identifier: MPL-2.0
// Bench-only model for an *unavailable* upstream contract. No transport,
// vehicle, NBT Manager, controller adapter or credentials are implemented here.
#ifndef METHANOL_TEST_ORDERED_PARK_TRANSITION_HPP
#define METHANOL_TEST_ORDERED_PARK_TRANSITION_HPP
#if !defined(ME_HOST_PARK_TRANSITION_TEST) || ME_HOST_PARK_TRANSITION_TEST != 1 || defined(__arm__) || defined(__aarch64__) || defined(_M_ARM) || defined(_M_ARM64) || defined(__QNX__) || defined(__QNXNTO__)
#error "ordered Park transition fixture is for an opted-in non-ARM, non-QNX host only"
#endif
#include <cstdint>
#include <limits>

namespace me_host_transition {
using Id = std::uint64_t;
inline Id max_id() { return (std::numeric_limits<Id>::max)(); }
enum class Proof { SyntheticQualified, Unverified, BridgeCache };
enum class Kind { BaselinePark, BaselineOther, EnterPark, LeavePark, Fence, Unknown };
enum class Loss { EndOfStream, QueueOverflow, Disconnect, ProducerFault };
struct Record { Id generation, sequence; Kind kind; Id nonce; Proof proof; };
enum class Input { Released, NewPress, Held, Unknown };
// Acquisition-side identity, not the current dispatch generation filled in later.
struct Key { Id epoch, serial, interaction; Input input; Proof origin; };
// Independent mutation-time view, not one-shot notifications. The interaction
// generation changes on *any* focus suspension or controller stream reset.
// The producer generation identifies the ordered subscription. If the platform
// cannot provide these witnesses, there is no qualified path through this model.
struct Witness { Id interaction, producer; bool foreground, continuous; Proof origin; };
enum class Phase { Closed, AwaitBaseline, Tracking };

// A source-verified baseline/fence must be computed AFTER the specified
// challenge, on the same ordered lane as actual engaged-Park transitions,
// downstream of reliable acquisition, and after draining prior transitions.
// Never use a republished gear, an idle timer, or an ordinary relay heartbeat.
// Steady-clock units are arbitrary; no physical timing value is proposed.
class Reducer {
public:
    explicit Reducer(Id max_age) : max_age_(max_age), dead_(max_age==0) {}
    Reducer(const Reducer&)=delete;
    Reducer& operator=(const Reducer&)=delete;

    bool tick(Id now) {
        if (dead_) return false;
        if (clock_set_ && now < last_now_) { stop(); dead_=true; return false; }
        clock_set_=true; last_now_=now;
        if (phase_!=Phase::Closed && now-fence_floor_>=max_age_) stop();
        return !dead_;
    }
    void foreground(bool yes, Id interaction, Id now) {
        if (!tick(now)) return;
        if (!yes || !interaction || interaction<interaction_ ||
            (interaction==interaction_ && !foreground_)) {
            stop(); foreground_=false;
            if (interaction>interaction_) interaction_=interaction;
            return;
        }
        if (interaction>interaction_) { stop(); interaction_=interaction; }
        foreground_=true;
    }
    // New generation IDs must be granted monotonically by the trusted source.
    // The first record is a challenge-bound baseline, never a replayed P.
    Id open(Id generation, Id now) {
        if (!tick(now)) return 0;
        stop();
        if (dead_ || !foreground_ || !generation || generation<=generation_) return 0;
        generation_=generation; phase_=Phase::AwaitBaseline; seq_=0;
        fence_floor_=now; nonce_count_=0;
        return issue_fence(now);
    }
    Id issue_fence(Id now) {
        if (!tick(now) || phase_==Phase::Closed) return 0;
        if (pending_nonce_) return pending_nonce_; // cannot extend its origin
        if (nonce_count_==max_id()) { stop(); return 0; }
        pending_floor_=now; pending_nonce_=++nonce_count_; return pending_nonce_;
    }
    bool record(const Record& r, Id now) {
        if (!tick(now) || phase_==Phase::Closed) return false;
        // Closing even for stale epochs/duplicates is deliberately conservative.
        if (r.proof!=Proof::SyntheticQualified || r.generation!=generation_
            || r.sequence==0 || r.sequence==max_id() || r.sequence!=seq_+1)
            return reject();
        const bool baseline=r.kind==Kind::BaselinePark || r.kind==Kind::BaselineOther;
        if ((phase_==Phase::AwaitBaseline)!=baseline) return reject();
        if (baseline || r.kind==Kind::Fence) {
            if (!pending_nonce_ || r.nonce!=pending_nonce_
                || now-pending_floor_>=max_age_) return reject();
            fence_floor_=pending_floor_; pending_nonce_=0;
        } else if (r.nonce) return reject();
        seq_=r.sequence;
        switch (r.kind) {
            case Kind::BaselinePark:
            case Kind::BaselineOther:
                phase_=Phase::Tracking; parked_=r.kind==Kind::BaselinePark;
                new_page(); break;
            case Kind::EnterPark:
                if (parked_) return reject(); // no periodic P interpreted as edge
                parked_=true; new_page(); break;
            case Kind::LeavePark:
                parked_=false; new_page(); break;
            case Kind::Fence: break; // evidence of stream health, NOT gear
            default: return reject();
        }
        return !dead_;
    }
    void fault(Loss, Id now) { tick(now); stop(); }
    // Merely displaying the unlocked state does not authorize a later edit.
    Id visible_epoch(Id now, const Witness& w) {
        if (!tick(now) || phase_==Phase::Closed || !foreground_) return 0;
        if (w.origin!=Proof::SyntheticQualified || !w.foreground || !w.continuous ||
            w.interaction!=interaction_ || w.producer!=generation_) {
            stop(); foreground_=false; return 0;
        }
        return phase_==Phase::Tracking && parked_ ? epoch_ : 0;
    }
    void page_changed(Id now) { if (tick(now)) new_page(); }
    // A captured input keeps its ORIGINAL edge serial and render epoch.
    // Never relabel a queued old input, auto-repeat, held button, or synthetic
    // first sample as a fresh physical press. Call at the moment of mutation.
    bool accept_action(const Key& key, Id now, const Witness& w) {
        const Id id=visible_epoch(now,w);
        if (!id) return false;
        if (key.epoch!=id || key.origin!=Proof::SyntheticQualified ||
            key.interaction!=interaction_) { released_=false; return false; }
        if (key.serial==0 || key.serial==max_id() || key.serial<=last_key_) {
            released_=false; return false;
        }
        last_key_=key.serial;
        if (key.input==Input::Released) { released_=true; return false; }
        const bool accept=released_ && key.input==Input::NewPress;
        released_=false; return accept;
    }
private:
    void new_page() {
        released_=false;
        if (epoch_==max_id()) { dead_=true; return; }
        ++epoch_;
    }
    void stop() {
        if (phase_!=Phase::Closed) new_page();
        phase_=Phase::Closed; parked_=false; released_=false; pending_nonce_=0;
    }
    bool reject() { stop(); return false; }
    const Id max_age_;
    Id interaction_=0, generation_=0, seq_=0, fence_floor_=0, pending_floor_=0, pending_nonce_=0,
       nonce_count_=0, epoch_=0, last_key_=0, last_now_=0;
    Phase phase_=Phase::Closed;
    bool parked_=false, foreground_=false, released_=false, clock_set_=false, dead_;
};
} // namespace me_host_transition
#endif
