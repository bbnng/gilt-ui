#include "screen_transition.h"

#include <algorithm>
#include <cmath>

namespace giltui {

namespace {

constexpr const char* kInkAtlasPath = "materials/giltui/frontend/transition_ink.png";
constexpr int kCols = 6;
constexpr int kRows = 6;
constexpr int kFrames = kCols * kRows;
constexpr float kAtlasW = 2880.0f;
constexpr float kAtlasH = 1620.0f;
constexpr int kZTransition = theme::kZTooltip + 80; // 980: above menus, dialogs, HUD, tooltips

float smooth_ease(float t) {
    t = clampf(t, 0.0f, 1.0f);
    // Gentle ease-in-out so the darkness gathers momentum and then settles cleanly.
    return t * t * (3.0f - 2.0f * t);
}

} // namespace

void ScreenTransition::start_in(std::function<void()> on_peak, float in_sec, float hold_sec, float out_sec) {
    phase_ = Phase::In;
    coverage_ = 0.0f;
    in_sec_ = std::max(0.08f, in_sec);
    hold_sec_ = std::clamp(hold_sec, 0.02f, 0.30f);
    out_sec_ = std::max(0.10f, out_sec);
    hold_timer_ = 0.0f;
    hold_until_released_ = false;
    mirror_out_ = false;
    on_peak_ = std::move(on_peak);
}

void ScreenTransition::start_in_hold(std::function<void()> on_peak, float in_sec, float max_hold_sec, float out_sec) {
    phase_ = Phase::In;
    coverage_ = 0.0f;
    in_sec_ = std::max(0.08f, in_sec);
    hold_sec_ = 0.06f;
    max_hold_sec_ = std::max(0.5f, max_hold_sec);
    out_sec_ = std::max(0.10f, out_sec);
    hold_timer_ = 0.0f;
    hold_until_released_ = true;
    mirror_out_ = false;
    on_peak_ = std::move(on_peak);
}

void ScreenTransition::start_out(float hold_sec, float out_sec) {
    // If a deferred peak action was still pending, don't lose it; run it now before revealing.
    if (on_peak_) {
        auto fn = std::move(on_peak_);
        on_peak_ = nullptr;
        fn();
    }
    phase_ = Phase::Hold;
    coverage_ = 1.0f;
    hold_sec_ = std::clamp(hold_sec, 0.02f, 0.25f);
    out_sec_ = std::max(0.10f, out_sec);
    hold_timer_ = 0.0f;
    hold_until_released_ = false;
    mirror_out_ = false;
}

void ScreenTransition::add_on_peak(std::function<void()> fn) {
    if (!fn) return;
    if (phase_ == Phase::In) {
        auto prev = std::move(on_peak_);
        on_peak_ = [prev = std::move(prev), next = std::move(fn)]() {
            if (prev) prev();
            next();
        };
    } else {
        fn();
    }
}

void ScreenTransition::flush_and_reset() {
    auto fn = std::move(on_peak_);
    reset();
    if (fn) fn();
}

void ScreenTransition::reset() {
    phase_ = Phase::Idle;
    coverage_ = 0.0f;
    hold_timer_ = 0.0f;
    hold_until_released_ = false;
    on_peak_ = nullptr;
}

bool ScreenTransition::update_and_draw(UiCanvas& canvas, float dt) {
    if (phase_ == Phase::Idle) return false;

    // Clamp single-frame dt so loading hitches never skip the entire animation in one jump.
    const float step = std::clamp(dt, 0.0f, 0.05f);

    if (phase_ == Phase::In) {
        coverage_ += step / in_sec_;
        if (coverage_ >= 1.0f) {
            coverage_ = 1.0f;
            phase_ = Phase::Hold;
            hold_timer_ = 0.0f;
            if (on_peak_) {
                auto fn = std::move(on_peak_);
                on_peak_ = nullptr;
                fn();
            }
        }
    } else if (phase_ == Phase::Hold) {
        coverage_ = 1.0f;
        hold_timer_ += step;
        const float limit = hold_until_released_ ? max_hold_sec_ : hold_sec_;
        if (hold_timer_ >= limit) {
            hold_until_released_ = false;
            phase_ = Phase::Out;
        }
    } else if (phase_ == Phase::Out) {
        coverage_ -= step / out_sec_;
        if (coverage_ <= 0.0f) {
            coverage_ = 0.0f;
            phase_ = Phase::Idle;
            return false;
        }
    }

    draw_at(canvas, smooth_ease(coverage_), phase_ == Phase::Out && mirror_out_);
    return true;
}

void ScreenTransition::draw_at(UiCanvas& canvas, float coverage, bool mirror_x) {
    coverage = clampf(coverage, 0.0f, 1.0f);
    if (coverage <= 0.002f) return;

    if (coverage >= 0.995f) {
        canvas.box("tr.blk", 0.0f, 0.0f, 1.0f, 1.0f, 0x030203FFu, 0, kZTransition,
                   0.0f, 0, BLSE_GRADIENT_NONE, true);
        return;
    }

    const int idx = std::clamp(static_cast<int>(std::lround(coverage * static_cast<float>(kFrames - 1))),
                               1, kFrames - 1);
    const int row = idx / kCols;
    const int col = idx % kCols;

    // Inset UVs by 1 texel on each side so bilinear filtering never bleeds from adjacent cells.
    const float du = 1.0f / kAtlasW;
    const float dv = 1.0f / kAtlasH;
    float u0 = static_cast<float>(col) / static_cast<float>(kCols) + du;
    float u1 = static_cast<float>(col + 1) / static_cast<float>(kCols) - du;
    const float v0 = static_cast<float>(row) / static_cast<float>(kRows) + dv;
    const float v1 = static_cast<float>(row + 1) / static_cast<float>(kRows) - dv;
    if (mirror_x) std::swap(u0, u1);

    canvas.sprite("tr.ink", kInkAtlasPath, 0.0f, 0.0f, 1.0f, 1.0f, 0xFFFFFFFFu, kZTransition,
                  0.0f, true, u0, v0, u1, v1);
}

} // namespace giltui
