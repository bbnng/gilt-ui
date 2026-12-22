#ifndef GILTUI_SCREEN_TRANSITION_H
#define GILTUI_SCREEN_TRANSITION_H

#include "ui_primitives.h"

#include <functional>

namespace giltui {

// Full-screen creeping-darkness dissolve (36-frame domain-warped ink/smoke sprite sheet).
// Plays forward (0 -> 1) to creep darkness over the screen, optionally executes a deferred
// action at peak blackness, holds briefly, and plays reversed + mirrored (1 -> 0) to creep back out.
class ScreenTransition {
public:
    enum class Phase { Idle, In, Hold, Out };

    void start_in(std::function<void()> on_peak = nullptr,
                  float in_sec = 0.42f, float hold_sec = 0.14f, float out_sec = 0.56f);

    // Creeps darkness in, executes on_peak at full pitch black, and holds full black indefinitely
    // until start_out() is called (with a safety max_hold_sec timeout so it can never wedge).
    void start_in_hold(std::function<void()> on_peak = nullptr,
                       float in_sec = 0.36f, float max_hold_sec = 10.0f, float out_sec = 0.56f);

    // Covers the screen in full darkness immediately (or continues from Hold) and creeps back out.
    void start_out(float hold_sec = 0.08f, float out_sec = 0.58f);

    // Chains another callback to run at peak darkness if closing; runs immediately otherwise.
    void add_on_peak(std::function<void()> fn);

    // Runs any pending peak callback and clears transition state (e.g. when GiltUI is disabled).
    void flush_and_reset();

    void reset();

    bool active() const { return phase_ != Phase::Idle; }
    bool is_closing() const { return phase_ == Phase::In; }
    bool is_holding() const { return phase_ == Phase::Hold; }
    Phase phase() const { return phase_; }
    float coverage() const { return coverage_; } // 0 = clear, 1 = full pitch black

    // Advances timing and draws the darkness overlay on top of everything (with in_menus = true).
    // Returns true if anything was drawn.
    bool update_and_draw(UiCanvas& canvas, float dt);

    // Draws a single frame at the given coverage (0..1) for offline preview dumps / tests.
    static void draw_at(UiCanvas& canvas, float coverage, bool mirror_x = false);

private:
    Phase phase_ = Phase::Idle;
    float coverage_ = 0.0f;
    float in_sec_ = 0.42f;
    float hold_sec_ = 0.14f;
    float out_sec_ = 0.56f;
    float hold_timer_ = 0.0f;
    bool hold_until_released_ = false;
    float max_hold_sec_ = 10.0f;
    bool mirror_out_ = true;
    std::function<void()> on_peak_;
};

} // namespace giltui

#endif
