#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "layout_config.h"
#include "ui_kit.h"
#include "mcm.h"

#include <windows.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace giltui {

namespace {

const LayoutSlotMeta kSlotMetas[kLayoutSlotCount] = {
    {LayoutSlot::Vitals,        LayoutMode::Hud,       "vitals",         "Health & Blood",      0.55f, 1.75f, false},
    {LayoutSlot::Combat,        LayoutMode::Hud,       "combat",         "Weapon & Discipline", 0.55f, 1.75f, false},
    {LayoutSlot::WeaponList,    LayoutMode::Hud,       "weapon_list",    "Weapon Selector",     0.60f, 1.60f, false},
    {LayoutSlot::Toasts,        LayoutMode::Hud,       "toasts",         "Notifications",       0.60f, 1.65f, false},
    {LayoutSlot::HumanityLost,  LayoutMode::Hud,       "humanity_lost",  "Humanity Lost",       0.60f, 2.00f, false},
    {LayoutSlot::Feeding,       LayoutMode::Hud,       "feeding",        "Feeding Meter",       0.60f, 1.75f, false},
    {LayoutSlot::QuestBanner,   LayoutMode::Hud,       "quest_banner",   "Quest Banner",        0.60f, 1.60f, false},
    {LayoutSlot::Subtitles,     LayoutMode::Hud,       "subtitles",      "Subtitles",           0.60f, 1.60f, false},
    {LayoutSlot::StatusEffects, LayoutMode::Hud,       "status_effects", "Status Effects",      0.55f, 1.80f, false},
    {LayoutSlot::InvList,       LayoutMode::Inventory, "inv_list",       "Item List Panel",     0.65f, 1.35f, true},
    {LayoutSlot::InvStage,      LayoutMode::Inventory, "inv_stage",      "3D Item Preview",     0.55f, 1.50f, false},
    {LayoutSlot::InvDetail,     LayoutMode::Inventory, "inv_detail",     "Item Detail Card",    0.65f, 1.35f, false},
    {LayoutSlot::QuickLoot,     LayoutMode::QuickLoot, "quickloot",      "QuickLoot Card",      0.60f, 1.55f, false},
};

bool is_menu_frame_slot(LayoutSlot slot) {
    return slot == LayoutSlot::InvList || slot == LayoutSlot::InvStage ||
           slot == LayoutSlot::InvDetail || slot == LayoutSlot::QuickLoot;
}

std::wstring utf8_to_wide_l(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return {};
    std::wstring out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), &out[0], n);
    return out;
}

std::string wide_to_utf8_l(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return {};
    std::string out(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), &out[0], n, nullptr, nullptr);
    return out;
}

bool write_text_atomic_l(const std::wstring& path, const std::string& content) {
    if (path.empty()) return false;
    const size_t sl = path.find_last_of(L"\\/");
    if (sl != std::wstring::npos) {
        std::wstring dir = path.substr(0, sl);
        for (size_t i = 0; i < dir.size(); ++i) {
            if (dir[i] == L'\\' || dir[i] == L'/') {
                if (i > 2) CreateDirectoryW(dir.substr(0, i).c_str(), nullptr);
            }
        }
        CreateDirectoryW(dir.c_str(), nullptr);
    }
    const std::wstring tmp = path + L".tmp";
    HANDLE h = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    const BOOL ok = content.empty() || WriteFile(h, content.data(), static_cast<DWORD>(content.size()), &written, nullptr);
    CloseHandle(h);
    if (!ok || written != content.size()) {
        DeleteFileW(tmp.c_str());
        return false;
    }
    if (!MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tmp.c_str());
        return false;
    }
    return true;
}

bool ieq_l(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i]))) return false;
    }
    return true;
}

} // namespace

void LayoutTransform::clamp() {
    if (!std::isfinite(dx)) dx = 0.0f;
    if (!std::isfinite(dy)) dy = 0.0f;
    if (!std::isfinite(scale)) scale = 1.0f;
    if (!std::isfinite(dw)) dw = 0.0f;
    if (!std::isfinite(dh)) dh = 0.0f;
    dx = clampf(dx, -3200.0f, 3200.0f);
    dy = clampf(dy, -1800.0f, 1800.0f);
    scale = clampf(scale, 0.50f, 2.00f);
    dw = clampf(dw, -284.0f, 460.0f);
    dh = clampf(dh, -436.0f, 100.0f);
}

void layout_inv_list_bounds(const LayoutConfig* cfg, float& out_x0, float& out_y0, float& out_x1, float& out_y1) {
    out_x0 = 64.0f;
    out_y0 = 64.0f;
    float dw = 0.0f, dh = 0.0f;
    if (cfg) {
        const auto& tr = cfg->get(LayoutSlot::InvList);
        dw = tr.dw;
        dh = tr.dh;
    }
    out_x1 = clampf(864.0f + dw, 580.0f, 1324.0f);
    out_y1 = clampf(976.0f + dh, 540.0f, 1056.0f);
}

const LayoutSlotMeta& layout_slot_meta(LayoutSlot slot) {
    const size_t idx = std::min(static_cast<size_t>(slot), kLayoutSlotCount - 1);
    return kSlotMetas[idx];
}

std::vector<LayoutSlot> layout_slots_for_mode(LayoutMode mode) {
    std::vector<LayoutSlot> out;
    for (size_t i = 0; i < kLayoutSlotCount; ++i) {
        if (kSlotMetas[i].mode == mode) out.push_back(kSlotMetas[i].slot);
    }
    return out;
}

void LayoutConfig::reset_all() {
    for (auto& s : slots) s.reset();
    active_preset = "Default";
}

void LayoutConfig::reset_mode(LayoutMode mode) {
    for (size_t i = 0; i < kLayoutSlotCount; ++i) {
        if (kSlotMetas[i].mode == mode) slots[i].reset();
    }
}

std::string LayoutConfig::serialize_ini() const {
    std::string out = "; GiltUI Layout Preset\r\n[Layout]\r\n";
    out += "preset = " + (active_preset.empty() ? std::string("Default") : active_preset) + "\r\n";
    char line[512];  // five "key = value" lines at once
    for (size_t i = 0; i < kLayoutSlotCount; ++i) {
        const auto& m = kSlotMetas[i];
        const auto& t = slots[i];
        std::snprintf(line, sizeof(line), "%s_x = %.1f\r\n%s_y = %.1f\r\n%s_scale = %.2f\r\n%s_flip_x = %d\r\n%s_flip_y = %d\r\n",
                      m.key, static_cast<double>(t.dx),
                      m.key, static_cast<double>(t.dy),
                      m.key, static_cast<double>(t.scale),
                      m.key, t.flip_x ? 1 : 0,
                      m.key, t.flip_y ? 1 : 0);
        out += line;
        if (m.resizable_wh) {
            std::snprintf(line, sizeof(line), "%s_w = %.1f\r\n%s_h = %.1f\r\n",
                          m.key, static_cast<double>(t.dw),
                          m.key, static_cast<double>(t.dh));
            out += line;
        }
    }
    return out;
}

bool LayoutConfig::parse_ini(const std::string& text) {
    if (text.empty()) return false;
    bool any = false;
    std::string val;
    if (mcm_read_ini_value(text, "Layout", "preset", val) && !val.empty()) {
        active_preset = layout_sanitize_preset_name(val);
        any = true;
    }
    for (size_t i = 0; i < kLayoutSlotCount; ++i) {
        const auto& m = kSlotMetas[i];
        LayoutTransform& t = slots[i];
        if (mcm_read_ini_value(text, "Layout", std::string(m.key) + "_x", val)) {
            t.dx = static_cast<float>(std::atof(val.c_str()));
            any = true;
        }
        if (mcm_read_ini_value(text, "Layout", std::string(m.key) + "_y", val)) {
            t.dy = static_cast<float>(std::atof(val.c_str()));
            any = true;
        }
        if (mcm_read_ini_value(text, "Layout", std::string(m.key) + "_scale", val)) {
            t.scale = static_cast<float>(std::atof(val.c_str()));
            any = true;
        }
        if (mcm_read_ini_value(text, "Layout", std::string(m.key) + "_flip_x", val)) {
            t.flip_x = (std::atoi(val.c_str()) != 0);
            any = true;
        }
        if (mcm_read_ini_value(text, "Layout", std::string(m.key) + "_flip_y", val)) {
            t.flip_y = (std::atoi(val.c_str()) != 0);
            any = true;
        }
        if (m.resizable_wh) {
            if (mcm_read_ini_value(text, "Layout", std::string(m.key) + "_w", val)) {
                t.dw = static_cast<float>(std::atof(val.c_str()));
                any = true;
            }
            if (mcm_read_ini_value(text, "Layout", std::string(m.key) + "_h", val)) {
                t.dh = static_cast<float>(std::atof(val.c_str()));
                any = true;
            }
        }
        t.clamp();
        t.scale = clampf(t.scale, m.min_scale, m.max_scale);
    }
    return any;
}

void LayoutConfig::load_from_host_ini(const BLSE_HostAPI* host, const char* mod_name) {
    if (!host || !mod_name || !BLSE_HOST_HAS(host, ini_get) || !host->ini_get) return;
    char buf[64] = {};
    if (host->ini_get(host->context, mod_name, "Layout", "preset", buf, sizeof(buf), nullptr) && buf[0]) {
        active_preset = layout_sanitize_preset_name(buf);
    }
    for (size_t i = 0; i < kLayoutSlotCount; ++i) {
        const auto& m = kSlotMetas[i];
        LayoutTransform& t = slots[i];
        std::string kx = std::string(m.key) + "_x";
        std::string ky = std::string(m.key) + "_y";
        std::string ks = std::string(m.key) + "_scale";
        if (host->ini_get(host->context, mod_name, "Layout", kx.c_str(), buf, sizeof(buf), nullptr)) {
            t.dx = static_cast<float>(std::atof(buf));
        }
        if (host->ini_get(host->context, mod_name, "Layout", ky.c_str(), buf, sizeof(buf), nullptr)) {
            t.dy = static_cast<float>(std::atof(buf));
        }
        if (host->ini_get(host->context, mod_name, "Layout", ks.c_str(), buf, sizeof(buf), nullptr)) {
            t.scale = static_cast<float>(std::atof(buf));
        }
        std::string kfx = std::string(m.key) + "_flip_x";
        std::string kfy = std::string(m.key) + "_flip_y";
        if (host->ini_get(host->context, mod_name, "Layout", kfx.c_str(), buf, sizeof(buf), nullptr)) {
            t.flip_x = (std::atoi(buf) != 0);
        }
        if (host->ini_get(host->context, mod_name, "Layout", kfy.c_str(), buf, sizeof(buf), nullptr)) {
            t.flip_y = (std::atoi(buf) != 0);
        }
        if (m.resizable_wh) {
            std::string kw = std::string(m.key) + "_w";
            std::string kh = std::string(m.key) + "_h";
            if (host->ini_get(host->context, mod_name, "Layout", kw.c_str(), buf, sizeof(buf), nullptr)) {
                t.dw = static_cast<float>(std::atof(buf));
            }
            if (host->ini_get(host->context, mod_name, "Layout", kh.c_str(), buf, sizeof(buf), nullptr)) {
                t.dh = static_cast<float>(std::atof(buf));
            }
        }
        t.clamp();
        t.scale = clampf(t.scale, m.min_scale, m.max_scale);
    }
}

void LayoutConfig::save_to_host_ini(const BLSE_HostAPI* host, const char* mod_name) const {
    if (!host || !mod_name || !BLSE_HOST_HAS(host, ini_set) || !host->ini_set) return;
    host->ini_set(host->context, mod_name, "Layout", "preset",
                  active_preset.empty() ? "Default" : active_preset.c_str());
    char buf[32];
    for (size_t i = 0; i < kLayoutSlotCount; ++i) {
        const auto& m = kSlotMetas[i];
        const auto& t = slots[i];
        std::string kx = std::string(m.key) + "_x";
        std::string ky = std::string(m.key) + "_y";
        std::string ks = std::string(m.key) + "_scale";
        std::snprintf(buf, sizeof(buf), "%.1f", static_cast<double>(t.dx));
        host->ini_set(host->context, mod_name, "Layout", kx.c_str(), buf);
        std::snprintf(buf, sizeof(buf), "%.1f", static_cast<double>(t.dy));
        host->ini_set(host->context, mod_name, "Layout", ky.c_str(), buf);
        std::snprintf(buf, sizeof(buf), "%.2f", static_cast<double>(t.scale));
        host->ini_set(host->context, mod_name, "Layout", ks.c_str(), buf);
        std::string kfx = std::string(m.key) + "_flip_x";
        std::string kfy = std::string(m.key) + "_flip_y";
        host->ini_set(host->context, mod_name, "Layout", kfx.c_str(), t.flip_x ? "1" : "0");
        host->ini_set(host->context, mod_name, "Layout", kfy.c_str(), t.flip_y ? "1" : "0");
        if (m.resizable_wh) {
            std::string kw = std::string(m.key) + "_w";
            std::string kh = std::string(m.key) + "_h";
            std::snprintf(buf, sizeof(buf), "%.1f", static_cast<double>(t.dw));
            host->ini_set(host->context, mod_name, "Layout", kw.c_str(), buf);
            std::snprintf(buf, sizeof(buf), "%.1f", static_cast<double>(t.dh));
            host->ini_set(host->context, mod_name, "Layout", kh.c_str(), buf);
        }
    }
}

LayoutScreenRect layout_slot_rect(LayoutSlot slot, const UiViewport& vp, const LayoutConfig& cfg) {
    const LayoutTransform& tr = cfg.get(slot);
    const auto& meta = layout_slot_meta(slot);
    const float sc = clampf(tr.scale, meta.min_scale, meta.max_scale);

    // Base unscaled box (x0, y0, x1, y1) and pivot (ax, ay) in normalized screen coords (0..1)
    float x0 = 0.0f, y0 = 0.0f, x1 = 0.1f, y1 = 0.1f;
    float ax = 0.0f, ay = 0.0f;
    float dx_n = 0.0f, dy_n = 0.0f;

    if (is_menu_frame_slot(slot)) {
        const MenuFrame mf(vp);
        dx_n = mf.dw(tr.dx);
        dy_n = mf.dh(tr.dy);
        switch (slot) {
            case LayoutSlot::InvList: {
                float lx0 = 0.0f, ly0 = 0.0f, lx1 = 0.0f, ly1 = 0.0f;
                layout_inv_list_bounds(&cfg, lx0, ly0, lx1, ly1);
                x0 = mf.x(lx0); y0 = mf.y(ly0);
                x1 = mf.x(lx1); y1 = mf.y(ly1);
                // Top-left pivot so dragging Left/Right/Top/Bottom edges keeps the opposite edge rock-solid.
                ax = x0; ay = y0;
                break;
            }
            case LayoutSlot::InvStage:
                x0 = mf.x(920.0f);  y0 = mf.y(124.0f);
                x1 = mf.x(1840.0f); y1 = mf.y(620.0f);
                ax = mf.x(1380.0f); ay = mf.y(372.0f);
                break;
            case LayoutSlot::InvDetail:
                x0 = mf.x(1030.0f); y0 = mf.y(660.0f);
                x1 = mf.x(1730.0f); y1 = mf.y(976.0f);
                ax = mf.x(1380.0f); ay = mf.y(976.0f);
                break;
            case LayoutSlot::QuickLoot:
            default:
                x0 = mf.x(1038.0f); y0 = mf.y(396.0f);
                x1 = mf.x(1522.0f); y1 = mf.y(690.0f);
                ax = mf.x(1280.0f); ay = mf.y(540.0f);
                break;
        }
    } else {
        dx_n = vp.rx(tr.dx);
        dy_n = vp.ry(tr.dy);
        switch (slot) {
            case LayoutSlot::Vitals:
                x0 = vp.rx(38.0f);  x1 = vp.rx(428.0f);
                y0 = vp.from_bottom(114.0f); y1 = vp.from_bottom(40.0f);
                ax = vp.rx(46.0f);  ay = vp.from_bottom(76.0f);
                break;
            case LayoutSlot::Combat:
                x0 = vp.from_right(414.0f); x1 = vp.from_right(44.0f);
                y0 = vp.from_bottom(146.0f); y1 = vp.from_bottom(22.0f);
                ax = vp.from_right(56.0f);  ay = vp.from_bottom(84.0f);
                break;
            case LayoutSlot::WeaponList:
                x0 = vp.from_right(376.0f); x1 = vp.from_right(46.0f);
                y0 = vp.from_bottom(380.0f); y1 = vp.from_bottom(162.0f);
                ax = vp.from_right(56.0f);  ay = vp.from_bottom(168.0f);
                break;
            case LayoutSlot::Toasts:
                x0 = vp.from_right(420.0f); x1 = vp.from_right(34.0f);
                y0 = vp.ry(38.0f);  y1 = vp.ry(194.0f);
                ax = vp.from_right(46.0f);  ay = vp.ry(48.0f);
                break;
            case LayoutSlot::HumanityLost:
                x0 = vp.from_right(86.0f); x1 = vp.from_right(22.0f);
                y0 = vp.ry(453.0f); y1 = vp.ry(517.0f);
                ax = vp.from_right(54.0f); ay = vp.ry(485.0f);
                break;
            case LayoutSlot::Feeding:
                x0 = 0.5f - vp.rx(144.0f); x1 = 0.5f + vp.rx(144.0f);
                y0 = vp.ry(52.0f);  y1 = vp.ry(92.0f);
                ax = 0.5f;          ay = vp.ry(72.0f);
                break;
            case LayoutSlot::QuestBanner:
                x0 = 0.5f - vp.rx(280.0f); x1 = 0.5f + vp.rx(280.0f);
                y0 = vp.ry(104.0f); y1 = vp.ry(214.0f);
                ax = 0.5f;          ay = vp.ry(148.0f);
                break;
            case LayoutSlot::Subtitles:
                x0 = 0.5f - vp.rx(380.0f); x1 = 0.5f + vp.rx(380.0f);
                y0 = vp.from_bottom(192.0f); y1 = vp.from_bottom(108.0f);
                ax = 0.5f;          ay = vp.from_bottom(118.0f);
                break;
            case LayoutSlot::StatusEffects:
            default:
                x0 = vp.from_right(86.0f); x1 = vp.from_right(22.0f);
                y0 = vp.ry(162.0f); y1 = vp.ry(390.0f);
                ax = vp.from_right(54.0f); ay = vp.ry(190.0f);
                break;
        }
    }

    const float tx0 = ax + (x0 - ax) * sc + dx_n;
    const float ty0 = ay + (y0 - ay) * sc + dy_n;
    const float tx1 = ax + (x1 - ax) * sc + dx_n;
    const float ty1 = ay + (y1 - ay) * sc + dy_n;
    return {tx0, ty0, tx1 - tx0, ty1 - ty0, ax, ay, dx_n, dy_n, sc};
}

void layout_norm_delta_to_ref(LayoutSlot slot, const UiViewport& vp, float dnx, float dny, float& out_ddx, float& out_ddy) {
    if (is_menu_frame_slot(slot)) {
        const MenuFrame mf(vp);
        const float fw = std::max(1.0f, mf.fit);
        out_ddx = dnx * mf.w / fw;
        out_ddy = dny * mf.h / fw;
    } else {
        const float sc = std::max(0.01f, vp.scale());
        out_ddx = dnx * static_cast<float>(vp.width) / sc;
        out_ddy = dny * static_cast<float>(vp.height) / sc;
    }
}

std::string layout_sanitize_preset_name(const std::string& raw) {
    std::string out;
    out.reserve(raw.size());
    for (char c : raw) {
        const unsigned char uc = static_cast<unsigned char>(c);
        if (std::isalnum(uc) || c == ' ' || c == '_' || c == '-') out.push_back(c);
    }
    while (!out.empty() && out.front() == ' ') out.erase(out.begin());
    while (!out.empty() && out.back() == ' ') out.pop_back();
    if (out.size() > 32) out.resize(32);
    if (out.empty()) out = "Default";
    return out;
}

std::wstring layout_presets_dir(const std::wstring& loader_dir) {
    if (loader_dir.empty()) return {};
    std::wstring root = loader_dir;
    if (root.back() != L'\\' && root.back() != L'/') root.push_back(L'\\');
    return root + L"blse\\mods\\giltui\\presets\\";
}

std::vector<std::string> layout_list_presets(const std::wstring& loader_dir) {
    std::vector<std::string> out = {"Default", "Preset 1", "Preset 2", "Preset 3"};
    const std::wstring dir = layout_presets_dir(loader_dir);
    if (dir.empty()) return out;
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW((dir + L"*.ini").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            std::wstring fn = fd.cFileName;
            if (fn.size() <= 4 || _wcsicmp(fn.c_str() + fn.size() - 4, L".ini") != 0) continue;
            std::string name = layout_sanitize_preset_name(wide_to_utf8_l(fn.substr(0, fn.size() - 4)));
            bool exists = false;
            for (const auto& e : out) if (ieq_l(e, name)) { exists = true; break; }
            if (!exists) out.push_back(std::move(name));
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    return out;
}

bool layout_save_preset(const std::wstring& loader_dir, const std::string& preset_name, const LayoutConfig& cfg) {
    const std::string clean = layout_sanitize_preset_name(preset_name);
    if (ieq_l(clean, "Default")) return false; // Default stays pristine
    const std::wstring dir = layout_presets_dir(loader_dir);
    if (dir.empty()) return false;
    LayoutConfig copy = cfg;
    copy.active_preset = clean;
    const std::wstring path = dir + utf8_to_wide_l(clean) + L".ini";
    return write_text_atomic_l(path, copy.serialize_ini());
}

bool layout_load_preset(const std::wstring& loader_dir, const std::string& preset_name, LayoutConfig& cfg) {
    const std::string clean = layout_sanitize_preset_name(preset_name);
    if (ieq_l(clean, "Default")) {
        cfg.reset_all();
        cfg.active_preset = "Default";
        return true;
    }
    const std::wstring dir = layout_presets_dir(loader_dir);
    if (dir.empty()) return false;
    const std::wstring path = dir + utf8_to_wide_l(clean) + L".ini";
    std::string text;
    if (!mcm_read_text_file(path, text)) return false;
    cfg.reset_all();
    cfg.parse_ini(text);
    cfg.active_preset = clean;
    return true;
}

LayoutTransformScope::LayoutTransformScope(UiCanvas& canvas, LayoutSlot slot, const LayoutConfig* cfg)
    : canvas_(canvas) {
    canvas_.get_transform(prev_active_, prev_ax_, prev_ay_, prev_dx_, prev_dy_, prev_scale_);
    if (!cfg) return;
    const LayoutTransform& tr = cfg->get(slot);
    if (tr.is_default()) return;
    const LayoutScreenRect r = layout_slot_rect(slot, canvas_.viewport(), *cfg);
    canvas_.set_transform(true, r.anchor_x, r.anchor_y, r.dx_norm, r.dy_norm, r.scale);
}

LayoutTransformScope::~LayoutTransformScope() {
    canvas_.set_transform(prev_active_, prev_ax_, prev_ay_, prev_dx_, prev_dy_, prev_scale_);
}

} // namespace giltui
