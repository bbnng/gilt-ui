#ifndef GILTUI_WEAPON_ICONS_H
#define GILTUI_WEAPON_ICONS_H

#include <cstdint>
#include <cstring>

namespace giltui {

struct WeaponIconMeta {
    const char* classname;
    const char* sprite_path;
    int32_t mag_size;
    int32_t is_melee;
    float visible_w_frac; // Exact visible silhouette width / 512 (right-aligned)
};

inline const WeaponIconMeta* find_weapon_meta(const char* classname) {
    if (!classname || !classname[0]) return nullptr;
    static const WeaponIconMeta kTable[] = {
        {"item_w_avamp_blade", "materials/giltui/weapons/item_w_avamp_blade.png", 0, 1, 0.6992f},
        {"item_w_baseball_bat", "materials/giltui/weapons/item_w_baseball_bat.png", 0, 1, 0.9180f},
        {"item_w_baton", "materials/giltui/weapons/item_w_baton.png", 0, 1, 0.7402f},
        {"item_w_bush_hook", "materials/giltui/weapons/item_w_bush_hook.png", 0, 1, 0.7500f},
        {"item_w_chang_blade", "materials/giltui/weapons/item_w_chang_blade.png", 0, 1, 0.9355f},
        {"item_w_chang_claw", "materials/giltui/weapons/item_w_chang_claw.png", 0, 1, 0.6484f},
        {"item_w_chang_energy_ball", "", 0, 1, 0.6500f},
        {"item_w_chang_ghost", "", 0, 1, 0.6500f},
        {"item_w_claws", "materials/giltui/weapons/item_w_claws.png", 0, 1, 0.4863f},
        {"item_w_claws_ghoul", "materials/giltui/weapons/item_w_claws_ghoul.png", 0, 1, 0.4863f},
        {"item_w_claws_protean4", "materials/giltui/weapons/item_w_claws_protean4.png", 0, 1, 0.4863f},
        {"item_w_claws_protean5", "materials/giltui/weapons/item_w_claws_protean5.png", 0, 1, 0.4863f},
        {"item_w_colt_anaconda", "materials/giltui/weapons/item_w_colt_anaconda.png", 6, 0, 0.6113f},
        {"item_w_crossbow", "materials/giltui/weapons/item_w_crossbow.png", 1, 0, 0.7773f},
        {"item_w_crossbow_flaming", "materials/giltui/weapons/item_w_crossbow_flaming.png", 2, 0, 0.5195f},
        {"item_w_deserteagle", "materials/giltui/weapons/item_w_deserteagle.png", 7, 0, 0.5117f},
        {"item_w_fireaxe", "materials/giltui/weapons/item_w_fireaxe.png", 0, 1, 0.7656f},
        {"item_w_fists", "materials/giltui/weapons/item_w_fists.png", 0, 1, 0.3672f},
        {"item_w_flamethrower", "materials/giltui/weapons/item_w_flamethrower.png", 250, 0, 0.5977f},
        {"item_w_gargoyle_fist", "", 0, 1, 0.6500f},
        {"item_w_glock_17c", "materials/giltui/weapons/item_w_glock_17c.png", 15, 0, 0.4512f},
        {"item_w_grenade_frag", "materials/giltui/weapons/item_w_grenade_frag.png", 1, 0, 0.3184f},
        {"item_w_hengeyokai_fist", "", 0, 1, 0.6500f},
        {"item_w_ithaca_m_37", "materials/giltui/weapons/item_w_ithaca_m_37.png", 5, 0, 0.6191f},
        {"item_w_katana", "materials/giltui/weapons/item_w_katana.png", 0, 1, 0.8613f},
        {"item_w_knife", "materials/giltui/weapons/item_w_knife.png", 0, 1, 0.9473f},
        {"item_w_mac_10", "materials/giltui/weapons/item_w_mac_10.png", 32, 0, 0.4805f},
        {"item_w_manbat_claw", "", 0, 1, 0.6500f},
        {"item_w_mingxiao_melee", "", 0, 1, 0.6500f},
        {"item_w_mingxiao_spit", "", 1, 0, 0.6500f},
        {"item_w_mingxiao_tentacle", "", 0, 1, 0.6500f},
        {"item_w_occultblade", "materials/giltui/weapons/item_w_occultblade.png", 0, 1, 0.8262f},
        {"item_w_rem_m_700_bach", "materials/giltui/weapons/item_w_rem_m_700_bach.png", 1, 0, 0.6074f},
        {"item_w_remington_m_700", "materials/giltui/weapons/item_w_remington_m_700.png", 1, 0, 0.5684f},
        {"item_w_sabbatleader_attack", "", 0, 1, 0.6500f},
        {"item_w_severed_arm", "materials/giltui/weapons/item_w_severed_arm.png", 0, 1, 0.7910f},
        {"item_w_sheriff_sword", "materials/giltui/weapons/item_w_sheriff_sword.png", 0, 1, 0.6895f},
        {"item_w_sledgehammer", "materials/giltui/weapons/item_w_sledgehammer.png", 0, 1, 0.6426f},
        {"item_w_steyr_aug", "materials/giltui/weapons/item_w_steyr_aug.png", 30, 0, 0.6074f},
        {"item_w_supershotgun", "materials/giltui/weapons/item_w_supershotgun.png", 6, 0, 0.6406f},
        {"item_w_thirtyeight", "materials/giltui/weapons/item_w_thirtyeight.png", 6, 0, 0.4941f},
        {"item_w_throwing_star", "materials/giltui/weapons/item_w_throwing_star.png", 10, 0, 0.6699f},
        {"item_w_tire_iron", "materials/giltui/weapons/item_w_tire_iron.png", 0, 1, 0.9473f},
        {"item_w_torch", "materials/giltui/weapons/item_w_torch.png", 0, 1, 0.6934f},
        {"item_w_tzimisce2_claw", "", 0, 1, 0.6500f},
        {"item_w_tzimisce2_head", "", 1, 0, 0.6500f},
        {"item_w_tzimisce3_claw", "", 0, 1, 0.6500f},
        {"item_w_tzimisce_melee", "", 0, 1, 0.6500f},
        {"item_w_unarmed", "materials/giltui/weapons/item_w_unarmed.png", 0, 1, 0.3672f},
        {"item_w_uzi", "materials/giltui/weapons/item_w_uzi.png", 32, 0, 0.5898f},
        {"item_w_werewolf_attacks", "", 0, 1, 0.6500f},
        {"item_w_wolf_head", "", 0, 1, 0.6500f},
        {"item_w_zombie_fists", "materials/giltui/weapons/item_w_zombie_fists.png", 0, 1, 0.3672f},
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

struct DisciplineIconMeta {
    const char* id;
    const char* sprite_path;
    uint32_t tint_rgba;
};

inline const DisciplineIconMeta* find_discipline_meta(const char* id) {
    if (!id || !id[0]) return nullptr;
    static const DisciplineIconMeta kTable[] = {
        {"animalism", "materials/giltui/disciplines/animalism.png", 0x8AB050FFu},
        {"auspex", "materials/giltui/disciplines/auspex.png", 0x7FB4E0FFu},
        {"blood_buff", "materials/giltui/disciplines/blood_buff.png", 0xE8D8B0FFu},
        {"blood_dexterity", "materials/giltui/disciplines/blood_dexterity.png", 0xE8D8B0FFu},
        {"blood_healing", "materials/giltui/disciplines/blood_healing.png", 0xE8D8B0FFu},
        {"blood_stamina", "materials/giltui/disciplines/blood_stamina.png", 0xE8D8B0FFu},
        {"blood_strength", "materials/giltui/disciplines/blood_strength.png", 0xE8D8B0FFu},
        {"celerity", "materials/giltui/disciplines/celerity.png", 0xE0B04AFFu},
        {"dementation", "materials/giltui/disciplines/dementation.png", 0x60D0B0FFu},
        {"divinelight", "materials/giltui/disciplines/divinelight.png", 0xF0DC98FFu},
        {"dominate", "materials/giltui/disciplines/dominate.png", 0x9B6AD8FFu},
        {"faith_heal", "materials/giltui/disciplines/faith_heal.png", 0xF0E4C0FFu},
        {"fortitude", "materials/giltui/disciplines/fortitude.png", 0xA8B4C0FFu},
        {"holysight", "materials/giltui/disciplines/holysight.png", 0xD8E4F4FFu},
        {"mindshield", "materials/giltui/disciplines/mindshield.png", 0x90C4E0FFu},
        {"obfuscate", "materials/giltui/disciplines/obfuscate.png", 0x6E8C9AFFu},
        {"potence", "materials/giltui/disciplines/potence.png", 0xC8502EFFu},
        {"presence", "materials/giltui/disciplines/presence.png", 0xE07AA8FFu},
        {"protean", "materials/giltui/disciplines/protean.png", 0xC08A40FFu},
        {"shieldoffaith", "materials/giltui/disciplines/shieldoffaith.png", 0xE0CA88FFu},
        {"thaumaturgy", "materials/giltui/disciplines/thaumaturgy.png", 0xD02030FFu},
    };
    size_t lo = 0, hi = sizeof(kTable) / sizeof(kTable[0]);
    while (lo < hi) {
        const size_t mid = lo + (hi - lo) / 2;
        const int cmp = std::strcmp(kTable[mid].id, id);
        if (cmp == 0) return &kTable[mid];
        if (cmp < 0) lo = mid + 1;
        else hi = mid;
    }
    return nullptr;
}

} // namespace giltui

#endif
