#ifndef GILTUI_HEAD_BOB_H
#define GILTUI_HEAD_BOB_H

#include <algorithm>
#include <cmath>

namespace giltui {

// How the first-person view moves with the player's steps ("Gameplay" head_bob). The game's own bob is one slow
// wave up and down, at the same pace at any speed. Here every step has its dip, the head swings over the foot that carries the weight,
// and pace and size follow the speed: a slow walk, a run, and a sprint (a sprint mod only changes the speed).
class HeadBob {
public:
    struct Shift { float move[3], turn[3], hands_move[3], hands_turn[3]; }; // as BLSE's camera_shift takes them

    // dt: game seconds (0 while paused). speed: units per second along the ground. True while there is anything
    // to move; `out` is the shift for the next frame.
    bool update(float dt, float speed, bool on_ground, bool crouched, float strength, Shift& out) {
        dt = std::clamp(dt, 0.0f, 0.1f);
        if (!(speed >= 0.0f)) speed = 0.0f;
        const bool stepping = on_ground && speed > 12.0f;
        const float pace = std::min(speed, 700.0f);
        if (stepping) speed_ += (pace - speed_) * (1.0f - std::exp(-dt * 8.0f));
        // In the air the feet do nothing; the last steps fade out rather than stop.
        const float want = stepping ? size_at(pace) * (crouched ? 0.7f : 1.0f) : 0.0f;
        size_ += (want - size_) * (1.0f - std::exp(-dt * (want > size_ ? 6.0f : 7.5f)));
        if (size_ < 0.002f && want == 0.0f) {
            size_ = 0.0f;
            phase_ = 0.0f; // the next walk starts with a new step
            out = Shift{};
            return false;
        }
        phase_ = std::fmod(phase_ + dt * steps_at(speed_) * kPi, 2.0f * kPi); // two steps are one round
        const float a = size_ * strength;
        const float side = std::sin(phase_), side_late = std::sin(phase_ - 0.55f);
        const float step = std::cos(2.0f * phase_), step_late = std::cos(2.0f * phase_ - 0.7f);
        out = Shift{};
        out.move[0] = 0.12f * a * std::sin(2.0f * phase_);
        out.move[1] = 0.70f * a * side;
        out.move[2] = -a * (0.85f * step + 0.15f * std::cos(4.0f * phase_)); // lowest as the foot lands
        out.turn[0] = 0.16f * a * step_late;
        out.turn[1] = -0.10f * a * side;
        out.turn[2] = 0.42f * a * side;
        // The hands follow a moment later and swing a little on their own.
        out.hands_move[1] = -0.20f * a * side_late;
        out.hands_move[2] = 0.13f * a * step_late;
        out.hands_turn[1] = 0.30f * a * side_late;
        out.hands_turn[2] = -0.45f * a * side_late;
        return true;
    }
    void reset() { *this = HeadBob{}; }

    // Steps per second: a stroll about 2, the game's run about 3, a sprint 3.7.
    static float steps_at(float speed) { return 1.5f + 2.6f * speed / (speed + 180.0f); }
    // Units up and down from the middle.
    static float size_at(float speed) { return 2.0f * (1.0f - std::exp(-speed / 260.0f)); }

private:
    static constexpr float kPi = 3.14159265f;
    float phase_ = 0.0f; // 0..2 pi: left foot, right foot
    float size_ = 0.0f;
    float speed_ = 0.0f;
};

} // namespace giltui

#endif
