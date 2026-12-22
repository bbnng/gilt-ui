#ifndef GILTUI_WEAPON_ICON_BOUNDS_H
#define GILTUI_WEAPON_ICON_BOUNDS_H
// Generated file: do not edit by hand.

#include <cstring>

namespace giltui {

// The visible part of a weapon icon, as fractions of its 512x256 image.
struct WeaponIconBounds {
    const char* classname;
    float x0, y0, x1, y1;
};

inline const WeaponIconBounds* find_weapon_bounds(const char* classname) {
    if (!classname || !classname[0]) return nullptr;
    static const WeaponIconBounds kTable[] = {
        {"item_w_avamp_blade", 0.1465f, 0.0391f, 0.8535f, 0.9609f},
        {"item_w_baseball_bat", 0.0410f, 0.0391f, 0.9570f, 0.9609f},
        {"item_w_baton", 0.1270f, 0.0391f, 0.8711f, 0.9609f},
        {"item_w_bush_hook", 0.1191f, 0.0391f, 0.8789f, 0.9609f},
        {"item_w_chang_blade", 0.0195f, 0.0469f, 0.9805f, 0.9531f},
        {"item_w_chang_claw", 0.1758f, 0.0391f, 0.8242f, 0.9609f},
        {"item_w_claws", 0.2441f, 0.0391f, 0.7578f, 0.9453f},
        {"item_w_claws_ghoul", 0.2441f, 0.0391f, 0.7598f, 0.9492f},
        {"item_w_claws_protean4", 0.2422f, 0.0391f, 0.7598f, 0.9531f},
        {"item_w_claws_protean5", 0.2422f, 0.0391f, 0.7598f, 0.9531f},
        {"item_w_colt_anaconda", 0.1621f, 0.0391f, 0.8379f, 0.9609f},
        {"item_w_crossbow", 0.0996f, 0.0391f, 0.9004f, 0.9609f},
        {"item_w_crossbow_flaming", 0.2363f, 0.0391f, 0.7617f, 0.9609f},
        {"item_w_deserteagle", 0.2227f, 0.0391f, 0.7754f, 0.9609f},
        {"item_w_fireaxe", 0.1309f, 0.0391f, 0.8691f, 0.9609f},
        {"item_w_fists", 0.3027f, 0.0391f, 0.6992f, 0.9492f},
        {"item_w_flamethrower", 0.2012f, 0.0391f, 0.7969f, 0.9609f},
        {"item_w_glock_17c", 0.2598f, 0.0391f, 0.7402f, 0.9609f},
        {"item_w_grenade_frag", 0.3594f, 0.0391f, 0.6387f, 0.9609f},
        {"item_w_ithaca_m_37", 0.0859f, 0.0391f, 0.9141f, 0.9609f},
        {"item_w_katana", 0.0527f, 0.0391f, 0.9453f, 0.9609f},
        {"item_w_knife", 0.1074f, 0.0391f, 0.8906f, 0.9609f},
        {"item_w_mac_10", 0.2500f, 0.0391f, 0.7500f, 0.9609f},
        {"item_w_occultblade", 0.0918f, 0.0391f, 0.9082f, 0.9609f},
        {"item_w_rem_m_700_bach", 0.0195f, 0.0586f, 0.9805f, 0.9414f},
        {"item_w_remington_m_700", 0.0195f, 0.1016f, 0.9805f, 0.8984f},
        {"item_w_severed_arm", 0.1367f, 0.0391f, 0.8633f, 0.9609f},
        {"item_w_sheriff_sword", 0.1543f, 0.0391f, 0.8438f, 0.9609f},
        {"item_w_sledgehammer", 0.1758f, 0.0391f, 0.8242f, 0.9609f},
        {"item_w_steyr_aug", 0.0977f, 0.0391f, 0.9023f, 0.9609f},
        {"item_w_supershotgun", 0.0762f, 0.0391f, 0.9219f, 0.9609f},
        {"item_w_thirtyeight", 0.1914f, 0.0391f, 0.8066f, 0.9609f},
        {"item_w_throwing_star", 0.3301f, 0.0508f, 0.9805f, 0.9453f},
        {"item_w_tire_iron", 0.0195f, 0.1211f, 0.9805f, 0.8789f},
        {"item_w_torch", 0.1445f, 0.0391f, 0.8555f, 0.9609f},
        {"item_w_unarmed", 0.3027f, 0.0391f, 0.6992f, 0.9492f},
        {"item_w_uzi", 0.2148f, 0.0391f, 0.7832f, 0.9609f},
        {"item_w_zombie_fists", 0.3027f, 0.0391f, 0.6992f, 0.9492f},
    };
    size_t lo = 0, hi = sizeof(kTable) / sizeof(kTable[0]);
    while (lo < hi) {
        const size_t mid = lo + (hi - lo) / 2;
        const int cmp = std::strcmp(kTable[mid].classname, classname);
        if (cmp == 0) return &kTable[mid];
        if (cmp < 0) lo = mid + 1;
        else hi = mid;
    }
    return nullptr;
}

} // namespace giltui

#endif
