#ifndef GILTUI_UI_SOUND_H
#define GILTUI_UI_SOUND_H

// The sounds of GiltUI's screens: the game's own clicks.

#include "blse_api.h"

namespace giltui {

enum class UiSound {
    Move,    // another row, item or statistic is selected
    Open,    // a screen or a card opens
    Close,   // ... closes, or a planned point is taken back
    Page,    // another page, category or sorting
    Confirm, // a point is planned or bought
    Denied,  // not possible
    Coins,   // bought or sold
    Item,    // taken, stored or equipped
    Drop,    // dropped
    Blood,   // a blood pack is drunk
    Count
};

constexpr const char* kClickOn = "interface/bubble_click_on.wav";
constexpr const char* kClickOff = "interface/bubble_click_off.wav";
constexpr const char* kHighlight = "interface/highlight_sound.wav";

constexpr const char* kUiSounds[static_cast<int>(UiSound::Count)] = {
    kHighlight, kClickOn, kClickOff, kHighlight, kClickOn, "interface/error.wav", kClickOn, kClickOn, kClickOff, kClickOn,
};

inline void play_ui(const BLSE_HostAPI* host, UiSound sound) {
    if (!host || !BLSE_HOST_HAS(host, play_ui_sound) || !host->play_ui_sound) return;
    host->play_ui_sound(host->context, kUiSounds[static_cast<int>(sound)], 0.55f, 100);
}

} // namespace giltui

#endif
