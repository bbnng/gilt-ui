#include "head_bob.h"
#include "lang.h"
#include "rose_art.h"
#include "dialog_box.h"
#include "console_screen.h"
#include "creation.h"
#include "front_end.h"
#include "layout_config.h"
#include "layout_editor.h"
#include "mcm.h"
#include "screen_transition.h"
#include "hud_screen.h"
#include "menu_data.h"
#include "menu_suite.h"
#include "barter_screen.h"
#include "ui_kit.h"
#include "ui_primitives.h"
#include "ui_theme.h"
#include "weapon_icon_bounds.h"
#include "weapon_icons.h"
#include "world_state.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#pragma comment(lib, "gdi32.lib")

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <unordered_set>
#include <vector>

namespace {

int g_failures = 0;
// "giltui_test.exe --lang german": previews of every screen in that language, measured with the real fonts.
std::string g_preview_lang;

#define CHECK(expr) do { \
    if (!(expr)) { \
        std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr); \
        ++g_failures; \
    } \
} while (0)

struct RecordedEl {
    std::string kind; // box, line, polygon, circle, ring, sprite, text
    float x = 0, y = 0, w = 0, h = 0;
    float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    float cx = 0, cy = 0, r = 0, r_in = 0, a0 = 0, a1 = 0;
    uint32_t color = 0, border = 0, grad2 = 0;
    int grad_dir = 0, z = 0, width = 1, size = 16, weight = 400, flags = 0, align = 0, valign = 0;
    float corner_r = 0, rot = 0;
    float wrap_w = 0, line_spacing = 1.0f;
    float u0 = 0, v0 = 0, u1 = 1, v1 = 1;
    bool clip_on = false;
    float clip_x = 0, clip_y = 0, clip_w = 0, clip_h = 0;
    bool strip = false;
    std::vector<float> pts;
    std::string text;
    std::string hint;
    std::string face;
    std::string path;
    uint32_t text_color = 0;
    int order = 0;
    bool in_menus = false;
    bool clickable = false;
    float arc_r = 0.0f, arc_a = 0.0f, arc_s = 0.0f;
    int arc_in = 0;
};

struct MockHostState {
    int box_calls = 0;
    int set_calls = 0;
    int line_calls = 0;
    int poly_calls = 0;
    int circle_calls = 0;
    int ring_calls = 0;
    int sprite_calls = 0, refused_sprites = 0;
    int remove_calls = 0;
    int measure_calls = 0;
    bool refuse_boxes = false; // like BLSE when its element table is full
    int z_calls = 0;
    int font_calls = 0;
    int clip_calls = 0;
    int uv_calls = 0;
    int split_send_calls = 0;
    int linked = 1;
    int next_order = 1;
    std::map<std::string, RecordedEl> elements;
    std::set<std::string> touched; // ids created or changed since last cleared
    std::vector<std::pair<std::string, std::vector<uint8_t>>> sent_packets;
    std::map<std::string, std::string> save_records;
    std::string mock_player_name;
    std::vector<std::string> sounds;
};

MockHostState* ms(void* ctx) { return static_cast<MockHostState*>(ctx); }

RecordedEl& get_el(MockHostState* m, const char* id) {
    m->touched.insert(id);
    auto it = m->elements.find(id);
    if (it == m->elements.end()) {
        RecordedEl el;
        el.order = m->next_order++;
        auto res = m->elements.emplace(id, std::move(el));
        return res.first->second;
    }
    return it->second;
}

int BLSE_CALL mock_hud_set(void* ctx, const char* id, const char* txt, float x, float y, uint32_t col, int sz) {
    auto* m = ms(ctx); ++m->set_calls;
    auto& e = get_el(m, id);
    e.kind = "text"; e.text = txt ? txt : ""; e.x = x; e.y = y; e.color = col; e.size = sz;
    return 1;
}
int BLSE_CALL mock_hud_remove(void* ctx, const char* id) {
    auto* m = ms(ctx); ++m->remove_calls; return m->elements.erase(id) ? 1 : 0;
}
int BLSE_CALL mock_hud_box(void* ctx, const char* id, float x, float y, float w, float h, uint32_t col, uint32_t bdr) {
    auto* m = ms(ctx); ++m->box_calls;
    if (m->refuse_boxes) return 0;
    auto& e = get_el(m, id);
    e.kind = "box"; e.x = x; e.y = y; e.w = w; e.h = h; e.color = col; e.border = bdr;
    return 1;
}
int BLSE_CALL mock_hud_line(void* ctx, const char* id, float x0, float y0, float x1, float y1, uint32_t col, int w) {
    auto* m = ms(ctx); ++m->line_calls;
    auto& e = get_el(m, id);
    e.kind = "line"; e.x0 = x0; e.y0 = y0; e.x1 = x1; e.y1 = y1; e.color = col; e.width = w;
    return 1;
}
int BLSE_CALL mock_hud_polygon(void* ctx, const char* id, const float* xy, size_t cnt, uint32_t col, uint32_t bdr, int strip) {
    auto* m = ms(ctx); ++m->poly_calls;
    auto& e = get_el(m, id);
    e.kind = "polygon"; e.pts.assign(xy, xy + cnt * 2); e.color = col; e.border = bdr; e.strip = (strip != 0);
    return 1;
}
int BLSE_CALL mock_hud_circle(void* ctx, const char* id, float cx, float cy, float r, uint32_t col, uint32_t bdr) {
    auto* m = ms(ctx); ++m->circle_calls;
    auto& e = get_el(m, id);
    e.kind = "circle"; e.cx = cx; e.cy = cy; e.r = r; e.color = col; e.border = bdr;
    return 1;
}
int BLSE_CALL mock_hud_ring(void* ctx, const char* id, float cx, float cy, float r, float rin, uint32_t col, uint32_t bdr, float a0, float a1) {
    auto* m = ms(ctx); ++m->ring_calls;
    auto& e = get_el(m, id);
    e.kind = "ring"; e.cx = cx; e.cy = cy; e.r = r; e.r_in = rin; e.color = col; e.border = bdr; e.a0 = a0; e.a1 = a1;
    return 1;
}
int BLSE_CALL mock_hud_sprite(void* ctx, const char* id, const char* path, float x, float y, float w, float h, uint32_t col) {
    auto* m = ms(ctx); ++m->sprite_calls;
    if (!(x >= 0.0f && x <= 1.0f && y >= 0.0f && y <= 1.0f && w > 0.0f && w <= 1.0f && h > 0.0f && h <= 1.0f)) { // BLSE refuses these
        std::printf("sprite %s refused: %.3f %.3f %.3f %.3f\n", id, x, y, w, h);
        ++m->refused_sprites;
        return 0;
    }
    auto& e = get_el(m, id);
    if (e.kind != "sprite" || e.path != (path ? path : "")) { e.u0 = e.v0 = 0.0f; e.u1 = e.v1 = 1.0f; } // as BLSE does
    e.kind = "sprite"; e.path = path ? path : ""; e.x = x; e.y = y; e.w = w; e.h = h; e.color = col;
    return 1;
}
int BLSE_CALL mock_hud_image_size(void*, const char* path, int* w, int* h) {
    if (!path) return 0;
    if (std::strstr(path, "weapons/")) { if (w) *w = 512; if (h) *h = 256; return 1; }
    if (std::strstr(path, "disciplines/")) { if (w) *w = 256; if (h) *h = 256; return 1; }
    return 0;
}
// What the game would measure: GDI, with the mod's fonts, and lines broken the way BLSE breaks them.
void real_measure(const char* txt, int sz, const char* face, int weight, int flags, float max_w, float ls, float* w, float* h) {
    static HDC dc = nullptr;
    if (!dc) {
        dc = CreateCompatibleDC(nullptr);
        for (const char* dir : {"mod/giltui/fonts", "mod/giltui/fonts/chinese"})
            for (const auto& e : std::filesystem::directory_iterator(dir))
                if (e.path().extension() == ".ttf") AddFontResourceExW(e.path().wstring().c_str(), FR_PRIVATE, nullptr);
    }
    static std::map<std::string, HFONT> fonts;
    HFONT& font = fonts[std::string(face ? face : "Cinzel") + "|" + std::to_string(sz) + "|" + std::to_string(weight) + "|" + std::to_string(flags)];
    if (!font) font = CreateFontW(sz * 4, 0, 0, 0, weight, flags & 1, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS,
                                  ANTIALIASED_QUALITY, DEFAULT_PITCH, std::filesystem::u8path(face ? face : "Cinzel").wstring().c_str());
    SelectObject(dc, font);
    const std::wstring t = std::filesystem::u8path(txt).wstring();
    const auto wide = [](wchar_t c) { return c >= 0x3000; };
    float widest = 0.0f, line = 0.0f, word = 0.0f;
    int lines = 1;
    for (size_t i = 0; i <= t.size(); ++i) {
        const wchar_t c = i < t.size() ? t[i] : L'\n';
        SIZE z{};
        if (c != L'\n') GetTextExtentPoint32W(dc, &c, 1, &z);
        const float cw = static_cast<float>(z.cx) / 4.0f / 1920.0f;
        if (c == L'\n' || c == L' ' || wide(c)) {
            if (wide(c)) word += cw;
            if (max_w > 0.001f && line > 0.0f && line + word > max_w) { widest = std::max(widest, line); line = 0.0f; ++lines; }
            line += word + (c == L' ' ? cw : 0.0f);
            word = 0.0f;
            widest = std::max(widest, c == L' ' ? line - cw : line);
            if (c == L'\n' && i < t.size()) { line = 0.0f; ++lines; }
        } else {
            word += cw;
        }
    }
    if (w) *w = max_w > 0.001f ? std::min(widest, max_w) : widest;
    if (h) *h = static_cast<float>(lines) * static_cast<float>(sz) * (ls > 0.1f ? ls : 1.0f) / 1080.0f;
}
int BLSE_CALL mock_hud_measure_text(void* ctx, const char* txt, int sz, const char* face, int weight, int flags, float max_w, float ls, float* w, float* h) {
    if (ctx) ++ms(ctx)->measure_calls;
    if (!txt) return 0;
    if (!g_preview_lang.empty()) { real_measure(txt, sz, face, weight, flags, max_w, ls, w, h); return 1; }
    const bool is_display = (face && std::strstr(face, "Cinzel") != nullptr);
    // Average advance per pixel of line box (GDI sizes are line boxes, ~1.36 em): Cinzel ~0.55,
    // GiltUI Caps (tracked Cinzel) ~0.60, Cormorant / GiltUI Text ~0.31.
    const bool is_caps = (face && std::strstr(face, "Caps") != nullptr);
    const float char_w = (static_cast<float>(sz) * (is_caps ? 0.60f : (is_display ? 0.55f : 0.31f))) / 1920.0f;
    const float raw_w = static_cast<float>(std::strlen(txt)) * char_w;
    int lines = 1;
    if (max_w > 0.001f && raw_w > max_w) {
        lines = static_cast<int>(std::ceil(raw_w / max_w));
    }
    const float eff_ls = (ls > 0.1f) ? ls : 1.0f;
    if (w) *w = (max_w > 0.001f) ? std::min(raw_w, max_w) : raw_w;
    if (h) *h = (static_cast<float>(lines) * static_cast<float>(sz) * eff_ls * 1.15f) / 1080.0f;
    return 1;
}
int BLSE_CALL mock_hud_font(void* ctx, const char* id, const char* face, int wt, int fl) {
    auto* m = ms(ctx); ++m->font_calls; auto it = m->elements.find(id);
    if (it != m->elements.end()) { it->second.face = face ? face : ""; it->second.weight = wt; it->second.flags = fl; }
    return 1;
}
int BLSE_CALL mock_hud_align(void* ctx, const char* id, int a) {
    auto* m = ms(ctx); auto it = m->elements.find(id); if (it != m->elements.end()) it->second.align = a; return 1;
}
int BLSE_CALL mock_hud_valign(void* ctx, const char* id, int v) {
    auto* m = ms(ctx); auto it = m->elements.find(id); if (it != m->elements.end()) it->second.valign = v; return 1;
}
int BLSE_CALL mock_hud_z(void* ctx, const char* id, int z) {
    auto* m = ms(ctx); ++m->z_calls; auto it = m->elements.find(id); if (it != m->elements.end()) it->second.z = z; return 1;
}
int BLSE_CALL mock_hud_clip(void* ctx, const char* id, float x, float y, float w, float h) {
    auto* m = ms(ctx); ++m->clip_calls; auto it = m->elements.find(id);
    if (it != m->elements.end()) {
        it->second.clip_on = (w > 0.0f && h > 0.0f);
        it->second.clip_x = x; it->second.clip_y = y; it->second.clip_w = w; it->second.clip_h = h;
    }
    return 1;
}
int BLSE_CALL mock_hud_sprite_uv(void* ctx, const char* id, float u0, float v0, float u1, float v1) {
    auto* m = ms(ctx); ++m->uv_calls; auto it = m->elements.find(id);
    if (it != m->elements.end()) { it->second.u0 = u0; it->second.v0 = v0; it->second.u1 = u1; it->second.v1 = v1; }
    return 1;
}
int BLSE_CALL mock_hud_corner_radius(void* ctx, const char* id, float r) {
    auto* m = ms(ctx); auto it = m->elements.find(id); if (it != m->elements.end()) it->second.corner_r = r; return 1;
}
int BLSE_CALL mock_hud_gradient(void* ctx, const char* id, uint32_t c2, int dir) {
    auto* m = ms(ctx); auto it = m->elements.find(id); if (it != m->elements.end()) { it->second.grad2 = c2; it->second.grad_dir = dir; } return 1;
}
int BLSE_CALL mock_hud_wrap(void* ctx, const char* id, float max_w, float sp) {
    auto* m = ms(ctx); auto it = m->elements.find(id);
    if (it != m->elements.end()) { it->second.wrap_w = max_w; it->second.line_spacing = sp; }
    return 1;
}
int BLSE_CALL mock_hud_clickable(void* ctx, const char* id, int on) {
    auto* m = ms(ctx); auto it = m->elements.find(id); if (it != m->elements.end()) it->second.clickable = on != 0; return 1;
}
int BLSE_CALL mock_hud_input(void* ctx, const char* id, float x, float y, float w, float h, const char* txt, int sz, int, uint32_t bg, uint32_t bdr, uint32_t tc) {
    auto* m = ms(ctx);
    auto& e = get_el(m, id);
    e.kind = "input"; e.x = x; e.y = y; e.w = w; e.h = h; e.size = sz;
    e.color = bg; e.border = bdr; e.text_color = tc;
    if (txt) e.text = txt;
    return 1;
}
int BLSE_CALL mock_hud_hint(void* ctx, const char* id, const char* hint) {
    auto* m = ms(ctx); auto it = m->elements.find(id);
    if (it != m->elements.end()) it->second.hint = hint ? hint : "";
    return 1;
}
int BLSE_CALL mock_hud_rotate(void* ctx, const char* id, float deg) {
    auto* m = ms(ctx); auto it = m->elements.find(id); if (it != m->elements.end()) it->second.rot = deg; return 1;
}
int BLSE_CALL mock_hud_focus(void*, const char*) { return 1; }
int BLSE_CALL mock_save_set_versioned(void* ctx, const char* key, uint32_t, const void* data, size_t size) {
    auto* m = ms(ctx);
    if (!key) return 0;
    if (!data || size == 0) { m->save_records.erase(key); return 1; }
    m->save_records[key] = std::string(static_cast<const char*>(data), size);
    return 1;
}
int BLSE_CALL mock_save_get_versioned(void* ctx, const char* key, void* buf, size_t cap, size_t* size, uint32_t* ver) {
    auto* m = ms(ctx);
    auto it = m->save_records.find(key ? key : "");
    if (it == m->save_records.end()) return 0;
    if (size) *size = it->second.size();
    if (ver) *ver = 1u;
    if (buf && cap > 0) std::memcpy(buf, it->second.data(), std::min(cap, it->second.size()));
    return 1;
}
int BLSE_CALL mock_hud_in_menus(void* ctx, const char* id, int on) {
    auto* m = ms(ctx); auto it = m->elements.find(id); if (it != m->elements.end()) it->second.in_menus = on != 0; return 1;
}
int BLSE_CALL mock_hud_cursor_pos(void*, float* x, float* y) { if (x) *x = 0.5f; if (y) *y = 0.5f; return 1; }
int BLSE_CALL mock_split_linked(void* ctx) { return ms(ctx)->linked; }
int BLSE_CALL mock_split_send(void* ctx, const char* topic, const void* payload, size_t size) {
    auto* m = ms(ctx); ++m->split_send_calls;
    const auto* b = static_cast<const uint8_t*>(payload);
    m->sent_packets.emplace_back(topic, std::vector<uint8_t>(b, b + size));
    return 1;
}

int BLSE_CALL mock_hud_text_arc(void* ctx, const char* id, float radius, float angle, float spacing, int flags) {
    auto* m = ms(ctx); auto it = m->elements.find(id);
    if (it == m->elements.end() || it->second.kind != "text") return 0;
    it->second.arc_r = radius; it->second.arc_a = angle; it->second.arc_s = spacing; it->second.arc_in = flags; return 1;
}
int BLSE_CALL mock_play_ui_sound(void* ctx, const char* file, float, int) { ms(ctx)->sounds.emplace_back(file); return 1; }

int BLSE_CALL mock_player_name_fn(void* ctx, char* buf, size_t cap, size_t* size) {
    auto* m = ms(ctx);
    if (!m || m->mock_player_name.empty()) {
        if (size) *size = 0;
        if (buf && cap > 0) buf[0] = '\0';
        return 0;
    }
    if (size) *size = m->mock_player_name.size();
    if (buf && cap > 0) {
        const size_t n = std::min(cap - 1, m->mock_player_name.size());
        std::memcpy(buf, m->mock_player_name.data(), n);
        buf[n] = '\0';
    }
    return 1;
}

BLSE_HostAPI make_mock_host(MockHostState& state) {
    BLSE_HostAPI h{};
    h.api_version = BLSE_API_VERSION;
    h.struct_size = sizeof(BLSE_HostAPI);
    h.context = &state;
    h.hud_set = mock_hud_set;
    h.hud_remove = mock_hud_remove;
    h.hud_box = mock_hud_box;
    h.hud_line = mock_hud_line;
    h.hud_polygon = mock_hud_polygon;
    h.hud_circle = mock_hud_circle;
    h.hud_ring = mock_hud_ring;
    h.hud_sprite = mock_hud_sprite;
    h.hud_sprite_uv = mock_hud_sprite_uv;
    h.hud_image_size = mock_hud_image_size;
    h.hud_measure_text = mock_hud_measure_text;
    h.hud_font = mock_hud_font;
    h.hud_align = mock_hud_align;
    h.hud_valign = mock_hud_valign;
    h.hud_z = mock_hud_z;
    h.hud_clip = mock_hud_clip;
    h.hud_corner_radius = mock_hud_corner_radius;
    h.hud_gradient = mock_hud_gradient;
    h.hud_wrap = mock_hud_wrap;
    h.hud_clickable = mock_hud_clickable;
    h.hud_input = mock_hud_input;
    h.hud_focus = mock_hud_focus;
    h.hud_hint = mock_hud_hint;
    h.hud_rotate = mock_hud_rotate;
    h.hud_in_menus = mock_hud_in_menus;
    h.player_name = mock_player_name_fn;
    h.hud_cursor_pos = mock_hud_cursor_pos;
    h.save_set_versioned = mock_save_set_versioned;
    h.save_get_versioned = mock_save_get_versioned;
    h.split_linked = mock_split_linked;
    h.split_send = mock_split_send;
    h.play_ui_sound = mock_play_ui_sound;
    h.hud_text_arc = mock_hud_text_arc;
    return h;
}

std::string json_esc(const std::string& s) {
    std::string out;
    for (char c : s) {
        if (c == '"' || c == '\\') out.push_back('\\');
        out.push_back(c);
    }
    return out;
}

void dump_elements_json(const MockHostState& m, const char* filename) {
    std::string file = filename;
    if (!g_preview_lang.empty()) file.replace(0, std::strlen("build/preview_"), "build/lang/" + g_preview_lang + "/");
    std::ofstream f(file, std::ios::out | std::ios::trunc);
    if (!f) return;
    f << "[\n";
    bool first = true;
    for (const auto& kv : m.elements) {
        const auto& e = kv.second;
        if (!first) f << ",\n";
        first = false;
        f << "  {\"id\":\"" << json_esc(kv.first) << "\",\"kind\":\"" << e.kind << "\",\"z\":" << e.z << ",\"order\":" << e.order
          << ",\"color\":" << e.color << ",\"border\":" << e.border;
        if (e.clip_on) {
            f << ",\"clip\":[" << e.clip_x << "," << e.clip_y << "," << e.clip_w << "," << e.clip_h << "]";
        }
        if (e.kind == "box") {
            f << ",\"x\":" << e.x << ",\"y\":" << e.y << ",\"w\":" << e.w << ",\"h\":" << e.h
              << ",\"cr\":" << e.corner_r << ",\"grad2\":" << e.grad2 << ",\"gdir\":" << e.grad_dir;
        } else if (e.kind == "line") {
            f << ",\"x0\":" << e.x0 << ",\"y0\":" << e.y0 << ",\"x1\":" << e.x1 << ",\"y1\":" << e.y1 << ",\"lw\":" << e.width;
        } else if (e.kind == "polygon") {
            f << ",\"strip\":" << (e.strip ? "true" : "false") << ",\"pts\":[";
            for (size_t i = 0; i < e.pts.size(); ++i) {
                if (i) f << ",";
                f << e.pts[i];
            }
            f << "]";
        } else if (e.kind == "circle") {
            f << ",\"cx\":" << e.cx << ",\"cy\":" << e.cy << ",\"r\":" << e.r;
        } else if (e.kind == "ring") {
            f << ",\"cx\":" << e.cx << ",\"cy\":" << e.cy << ",\"r\":" << e.r << ",\"rin\":" << e.r_in
              << ",\"a0\":" << e.a0 << ",\"a1\":" << e.a1;
        } else if (e.kind == "sprite") {
            f << ",\"path\":\"" << json_esc(e.path) << "\",\"x\":" << e.x << ",\"y\":" << e.y << ",\"w\":" << e.w << ",\"h\":" << e.h
              << ",\"uv\":[" << e.u0 << "," << e.v0 << "," << e.u1 << "," << e.v1 << "],\"rot\":" << e.rot;
        } else if (e.kind == "text") {
            f << ",\"text\":\"" << json_esc(e.text) << "\",\"x\":" << e.x << ",\"y\":" << e.y << ",\"size\":" << e.size
              << ",\"face\":\"" << json_esc(e.face) << "\",\"weight\":" << e.weight << ",\"flags\":" << e.flags
              << ",\"align\":" << e.align << ",\"valign\":" << e.valign
              << ",\"wrap_w\":" << e.wrap_w << ",\"ls\":" << e.line_spacing;
            if (e.arc_r > 0.0f) f << ",\"arc\":[" << e.arc_r << "," << e.arc_a << "," << e.arc_s << "," << e.arc_in << "]";
        } else if (e.kind == "input") {
            f << ",\"x\":" << e.x << ",\"y\":" << e.y << ",\"w\":" << e.w << ",\"h\":" << e.h
              << ",\"size\":" << e.size << ",\"tc\":" << e.text_color
              << ",\"text\":\"" << json_esc(e.text) << "\",\"hint\":\"" << json_esc(e.hint) << "\""
              << ",\"face\":\"" << json_esc(e.face) << "\",\"weight\":" << e.weight << ",\"flags\":" << e.flags;
        }
        f << "}";
    }
    f << "\n]\n";
}

// A screen that is only looked at in another language.
void dump_in_language(const MockHostState& m, const std::string& name) {
    if (!g_preview_lang.empty()) dump_elements_json(m, ("build/preview_" + name + ".json").c_str());
}

std::string language_file(const std::string& name) {
    std::ifstream f("mod/giltui/vdata/giltui/languages/" + name + ".txt", std::ios::binary);
    std::ostringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

// Head bob: still when standing, held while paused, in step with the speed, and never far.
void test_head_bob() {
    giltui::HeadBob bob;
    giltui::HeadBob::Shift s{};
    auto run = [&](float seconds, float speed, bool ground = true) {
        float low = 0.0f, high = 0.0f, side = 0.0f, jump = 0.0f, last = s.move[2];
        int dips = 0;
        bool falling = false;
        const int n = static_cast<int>(seconds * 144.0f);
        for (int i = 0; i < n; ++i) {
            bob.update(1.0f / 144.0f, speed, ground, false, 1.0f, s);
            low = std::min(low, s.move[2]); high = std::max(high, s.move[2]);
            side = std::max(side, std::fabs(s.move[1]));
            jump = std::max(jump, std::fabs(s.move[2] - last));
            if (s.move[2] < last) falling = true;
            else if (falling && s.move[2] < -0.05f) { ++dips; falling = false; }
            last = s.move[2];
        }
        struct R { float low, high, side, jump; int dips; };
        return R{low, high, side, jump, dips};
    };
    CHECK(!bob.update(0.01f, 0.0f, true, false, 1.0f, s) && s.move[2] == 0.0f);
    run(1.0f, 100.0f);
    const auto walk = run(4.0f, 100.0f);
    run(1.0f, 225.0f);
    const auto jog = run(4.0f, 225.0f);
    run(1.0f, 360.0f);
    const auto sprint = run(4.0f, 360.0f);
    CHECK(walk.high > 0.3f && walk.high < jog.high && jog.high < sprint.high && sprint.high < 2.05f && sprint.low > -2.05f);
    CHECK(walk.dips >= 8 && walk.dips <= 11 && jog.dips > walk.dips && sprint.dips > jog.dips && sprint.dips <= 17); // in 4 seconds
    CHECK(sprint.jump < 0.4f && walk.side > 0.2f && sprint.side < 1.5f);  // no jumps from one frame to the next
    const giltui::HeadBob::Shift held = s;
    for (int i = 0; i < 100; ++i) CHECK(bob.update(0.0f, 360.0f, true, false, 1.0f, s)); // paused: the view stays where it is
    CHECK(std::fabs(held.move[2] - s.move[2]) < 1e-5f && std::fabs(held.turn[2] - s.turn[2]) < 1e-5f);
    run(0.15f, 360.0f, false);
    CHECK(std::fabs(s.move[2]) < std::fabs(sprint.high));                 // in the air it fades
    run(1.5f, 0.0f);
    CHECK(!bob.update(0.01f, 0.0f, true, false, 1.0f, s) && s.move[1] == 0.0f && s.turn[2] == 0.0f);
    CHECK(!bob.update(0.01f, std::nanf(""), true, false, 1.0f, s));
}

void test_theme_and_icons() {
    CHECK(giltui::rgba(0x12, 0x34, 0x56, 0x78) == 0x12345678u);
    CHECK(giltui::with_alpha(0x12345678u, 0xFF) == 0x123456FFu);
    CHECK(giltui::mul_alpha(0xFFFFFF80u, 0.5f) == 0xFFFFFF40u);
    CHECK(giltui::find_weapon_meta("item_w_ithaca_m_37") != nullptr);
    CHECK(giltui::find_weapon_meta("item_w_colt_anaconda") != nullptr);
    CHECK(giltui::find_discipline_meta("celerity") != nullptr);
    CHECK(giltui::find_discipline_meta("blood_healing") != nullptr);
}

void test_parsers_and_split() {
    giltui::HudSnapshot snap{};
    CHECK(giltui::parse_poll_line("85\t100\t7\t10\t8\t1\t12\t250\t6\t30\titem_w_colt_anaconda\tcelerity\t3", snap));
    CHECK(snap.health == 85 && snap.masquerade_violations == 1);
    CHECK(std::strcmp(snap.active_disc, "celerity") == 0 && snap.active_disc_level == 3);

    // An empty weapon field keeps the weapon class (the window process reads it from BLSE)
    std::snprintf(snap.weapon_class, sizeof(snap.weapon_class), "%s", "item_w_knife");
    CHECK(giltui::parse_poll_line("85\t100\t7\t10\t8\t1\t12\t250\t6\t30\t\tcelerity\t3", snap));
    { // The short poll: the vitals, and nothing else changes.
        giltui::HudSnapshot before = snap;
        CHECK(giltui::parse_poll_line("60\t110\t5\t15\t7\t2\t20\t300", snap));
        CHECK(snap.health == 60 && snap.max_health == 110 && snap.blood == 5 && snap.max_blood == 15 && snap.humanity == 7 &&
              snap.masquerade_violations == 2 && snap.xp == 20 && snap.money == 300);
        CHECK(snap.ammo_clip == before.ammo_clip && snap.ammo_reserve == before.ammo_reserve &&
              std::strcmp(snap.weapon_class, before.weapon_class) == 0 && std::strcmp(snap.active_disc, before.active_disc) == 0 &&
              snap.active_disc_level == before.active_disc_level);
        CHECK(!giltui::parse_poll_line("60\t110\t5\t15\t7\t2\t20", snap) && !giltui::parse_poll_line("60\t110\t5\t15\t7\t2\t20\t300\t6", snap));
        snap = before;
    }
    CHECK(std::strcmp(snap.weapon_class, "item_w_knife") == 0);

    // Discipline durations from stats.txt
    giltui::DisciplineDurations dur;
    giltui::parse_discipline_durations(
        "\"Active_Celerity\" // speed\n{\n  \"internalname\" \"Active_Celerity\"\n"
        "  \"Durations\"\n  {\n    \"Initial_1\" \"15\"\n    \"Add_1\" \"1\"\n    \"Initial_3\" \"25.5\"\n  }\n}\n"
        "\"Active_Corpus_Vampirus\"\n{\n  \"internalname\" \"Active_Corpus_Vampirus\"\n"
        "  \"Durations\"\n  {\n    \"Initial_2\" \"60\"\n  }\n}\n", dur);
    CHECK(dur.count("celerity") == 1 && dur.count("corpus_vampirus") == 1);
    CHECK(dur["celerity"][1] == 15.0f && dur["celerity"][3] == 25.5f && dur["celerity"][2] == 0.0f);
    CHECK(dur["corpus_vampirus"][2] == 60.0f);

    MockHostState w_mock, s_mock;
    BLSE_HostAPI w_host = make_mock_host(w_mock), s_host = make_mock_host(s_mock);
    giltui::WorldStateBridge wb, sb;
    int s_toasts = 0;
    wb.init(&w_host, BLSE_SPLIT_WORLD, nullptr);
    sb.init(&s_host, BLSE_SPLIT_SCREEN, [&](const giltui::HudToastMsg&) { ++s_toasts; });

    const char lvl[] = "sm_hub_1\0\0\0" "0";
    wb.handle_level_init(lvl, sizeof(lvl) - 1);
    const char mq[] = "1\0" "9\0" "0\0" "1\0" "IncBase\0" "vio\0" "player\0" "masquerade";
    wb.handle_stat_change(mq, sizeof(mq) - 1);

    for (const auto& pkt : w_mock.sent_packets) {
        if (pkt.first == giltui::kTopicHudState) sb.handle_remote_hud_state(pkt.second.data(), pkt.second.size());
        else if (pkt.first == giltui::kTopicToast) sb.handle_remote_toast(pkt.second.data(), pkt.second.size());
    }
    CHECK(sb.snapshot().masquerade_violations == 1);
    CHECK(s_toasts == 1);
    CHECK(w_mock.box_calls == 0 && w_mock.set_calls == 0);
}

void test_discipline_aliases() {
    CHECK(std::strcmp(giltui::canonical_discipline("corpus_vampirus"), "blood_buff") == 0);
    CHECK(std::strcmp(giltui::canonical_discipline("celerity"), "celerity") == 0);
    CHECK(giltui::canonical_discipline(nullptr) == nullptr);
    CHECK(giltui::find_discipline_meta(giltui::canonical_discipline("corpus_vampirus")) != nullptr);
}

void test_hud_states_and_dump_previews() {
    giltui::UiViewport vp;
    vp.update(1920, 1080);

    // 1. IDLE CALM EXPLORATION: zero words on screen except ammo numerals; calm dimming active
    {
        MockHostState mock;
        BLSE_HostAPI host = make_mock_host(mock);
        giltui::UiCanvas canvas; canvas.attach(&host);
        giltui::HudScreen hud;

        giltui::HudSnapshot snap{};
        snap.in_level = 1;
        snap.health = 100; snap.max_health = 100;
        snap.blood = 8; snap.max_blood = 10;
        snap.humanity = 7; snap.masquerade_violations = 0;
        snap.is_melee = 0; snap.ammo_clip = 6; snap.ammo_mag_size = 6; snap.ammo_reserve = 24;
        std::strncpy(snap.weapon_class, "item_w_colt_anaconda", sizeof(snap.weapon_class) - 1);
        std::strncpy(snap.weapon_name, "Colt Anaconda", sizeof(snap.weapon_name) - 1);
        std::strncpy(snap.selected_disc, "blood_healing", sizeof(snap.selected_disc) - 1);
        snap.selected_disc_level = 1;

        // Advance 12 seconds in calm state so calm dimming fully settles to exact target
        for (int i = 0; i < 120; ++i) {
            canvas.begin_frame(vp);
            hud.update_and_draw(canvas, snap, 0.1f);
            canvas.end_frame();
        }
        CHECK(hud.vitals_calm_alpha() < 0.75f);
        // Once calm, only the animated fluid inside the two tubes may change (surface, meniscus,
        // caustics, bubbles); everything else must cost zero updates. The fluid must keep moving.
        mock.touched.clear();
        for (int i = 0; i < 10; ++i) {
            canvas.begin_frame(vp);
            hud.update_and_draw(canvas, snap, 0.016f);
            canvas.end_frame();
        }
        bool fluid_moved = false;
        for (const auto& id : mock.touched) {
            const bool vial = id.rfind("hud.hp.", 0) == 0 || id.rfind("hud.bp.", 0) == 0;
            const std::string part = vial ? id.substr(7) : std::string();
            const bool animated = part == "fl" || part == "mn" || part == "ca" || part == "cb" || part == "rm" || part == "rc" ||
                                  part.rfind("bb", 0) == 0;
            if (!animated) std::fprintf(stderr, "unexpected calm update: %s\n", id.c_str());
            CHECK(animated);
            if (part == "fl" || part == "ca") fluid_moved = true;
        }
        CHECK(fluid_moved);
        CHECK(canvas.last_frame_updates() <= 24);

        // Verify zero text labels other than ammo & medallion caption (and zero Segoe UI)
        for (const auto& kv : mock.elements) {
            if (kv.second.kind == "text") {
                CHECK(kv.second.face != "Segoe UI");
                CHECK(kv.second.text != "HEALTH" && kv.second.text != "BLOOD" && kv.second.text != "MASQUERADE");
            }
        }
        dump_elements_json(mock, "build/preview_idle.json");
    }

    // 2. ACTIVE COMBAT / DISCIPLINE / STEALTH / TOASTS PREVIEW
    {
        MockHostState mock;
        BLSE_HostAPI host = make_mock_host(mock);
        giltui::UiCanvas canvas; canvas.attach(&host);
        giltui::HudScreen hud;

        giltui::HudSnapshot snap{};
        snap.in_level = 1;
        snap.health = 100; snap.max_health = 100;
        snap.blood = 9; snap.max_blood = 10;
        snap.humanity = 7; snap.masquerade_violations = 0;
        snap.is_melee = 0; snap.ammo_clip = 5; snap.ammo_mag_size = 5; snap.ammo_reserve = 22;
        std::strncpy(snap.weapon_class, "item_w_ithaca_m_37", sizeof(snap.weapon_class) - 1);
        std::strncpy(snap.weapon_name, "Ithaca M37", sizeof(snap.weapon_name) - 1);

        canvas.begin_frame(vp);
        hud.update_and_draw(canvas, snap, 0.016f);
        canvas.end_frame();

        // Trigger damage + blood spend + masquerade violation + active discipline + caution stealth + look target + toasts
        snap.health = 72;
        snap.blood = 6;
        snap.masquerade_violations = 1;
        snap.stealth_level = 1;
        snap.stealth_meter = 58;
        snap.crouched = 1;
        snap.combat_state = static_cast<int32_t>(giltui::CombatState::Alert);
        std::strncpy(snap.active_disc, "celerity", sizeof(snap.active_disc) - 1);
        snap.active_disc_level = 3;
        snap.disc_duration = 12.0f;
        snap.disc_remaining = 8.4f;
        std::strncpy(snap.look_target, "Jeanette Voerman", sizeof(snap.look_target) - 1);

        giltui::HudToastMsg t1{};
        t1.kind = static_cast<int32_t>(giltui::ToastKind::Quest);
        std::strncpy(t1.title, "Quest Updated", sizeof(t1.title) - 1);
        std::strncpy(t1.detail, "Surf's Up \xE2\x80\x93 Santa Monica", sizeof(t1.detail) - 1);
        hud.push_toast(t1);

        giltui::HudToastMsg t2{};
        t2.kind = static_cast<int32_t>(giltui::ToastKind::Experience);
        std::strncpy(t2.title, "+2 Experience", sizeof(t2.title) - 1);
        std::strncpy(t2.detail, "14 Total", sizeof(t2.detail) - 1);
        hud.push_toast(t2);

        // The game's weapon list is open on melee (F1), second weapon highlighted
        giltui::WeaponListView wl;
        wl.open = 1; wl.category = 1; wl.count = 3; wl.highlighted = 1;
        const char* const wl_cls[3] = {"item_w_knife", "item_w_katana", "item_w_fireaxe"};
        const char* const wl_names[3] = {"Knife", "Katana", "Fire Axe"};
        for (int i = 0; i < 3; ++i) {
            std::strncpy(wl.classes[i], wl_cls[i], sizeof(wl.classes[i]) - 1);
            std::strncpy(wl.names[i], wl_names[i], sizeof(wl.names[i]) - 1);
        }
        hud.set_weapon_list(wl);
        std::strncpy(snap.selected_disc, "celerity", sizeof(snap.selected_disc) - 1);
        snap.selected_disc_level = 3;

        // Step 0.35s so trails, fades, and toast slides are mid-motion and crisp
        for (int i = 0; i < 20; ++i) {
            canvas.begin_frame(vp);
            hud.update_and_draw(canvas, snap, 0.018f);
            canvas.end_frame();
        }
        dump_elements_json(mock, "build/preview_active.json");

        // Animation frames of the vials (0.12s apart)
        for (int fr = 0; fr < 16; ++fr) {
            for (int i = 0; i < 4; ++i) {
                canvas.begin_frame(vp);
                hud.update_and_draw(canvas, snap, 0.03f);
                canvas.end_frame();
            }
            char name[64];
            std::snprintf(name, sizeof(name), "build/preview_anim_%02d.json", fr);
            dump_elements_json(mock, name);
        }

        // Sneak eye around the crosshair: none standing; closed, half open and wide open while
        // crouched (build/preview_eye_0..3.json).
        {
            struct EyeState { int crouched, level, meter; };
            const EyeState states[4] = {{0, 0, 0}, {1, 0, 0}, {1, 1, 58}, {1, 2, 100}};
            for (int st = 0; st < 4; ++st) {
                snap.crouched = states[st].crouched;
                snap.stealth_level = states[st].level;
                snap.stealth_meter = states[st].meter;
                for (int i = 0; i < 60; ++i) {
                    canvas.begin_frame(vp);
                    hud.update_and_draw(canvas, snap, 0.03f);
                    canvas.end_frame();
                }
                const bool has_eye = (mock.elements.count("hud.eye.ul") != 0) ||
                                     (mock.elements.count("hud.eye.bd") != 0);
                CHECK(has_eye == (states[st].crouched != 0));
                CHECK(mock.elements.count("hud.xh") != 0);
                const bool has_iris = mock.elements.count("hud.eye.ir") != 0;
                CHECK(has_iris == (st >= 2));
                char name[64];
                std::snprintf(name, sizeof(name), "build/preview_eye_%d.json", st);
                dump_elements_json(mock, name);
            }
            snap.crouched = 1;
            snap.stealth_level = 1;
            snap.stealth_meter = 58;
        }

        // Leave level -> verify 100% element cleanup
        snap.in_level = 0;
        canvas.begin_frame(vp);
        hud.update_and_draw(canvas, snap, 0.016f);
        canvas.end_frame();
        CHECK(canvas.active_element_count() == 0);
        CHECK(mock.elements.empty());
    }

    // Verify BLSE_HUD_PART_* mask matches the 6 GiltUI-replaced widgets (0x202F)
    // and never touches lockpick bar, use icon, dialogue, money bar, feed/frenzy, or boss bar.
    constexpr int kPartsMask =
        BLSE_HUD_PART_HEALTH | BLSE_HUD_PART_WEAPON | BLSE_HUD_PART_BLOOD |
        BLSE_HUD_PART_STEALTH | BLSE_HUD_PART_DISCIPLINE | BLSE_HUD_PART_AMMO;
    CHECK(kPartsMask == 0x202F);
    CHECK((kPartsMask & BLSE_HUD_PART_PROGRESS) == 0);
    CHECK((kPartsMask & BLSE_HUD_PART_USE_ICON) == 0);
    CHECK((kPartsMask & BLSE_HUD_PART_DIALOG) == 0);
    CHECK((kPartsMask & BLSE_HUD_PART_MONEY) == 0);
    CHECK((kPartsMask & BLSE_HUD_PART_FEED) == 0);
    CHECK((kPartsMask & BLSE_HUD_PART_FRENZY) == 0);
    CHECK((kPartsMask & BLSE_HUD_PART_BOSS_HEALTH) == 0);
}

bool read_test_disk_file(const std::string& path, std::string& out) {
    std::ifstream f(path, std::ios::in | std::ios::binary);
    if (!f) return false;
    std::ostringstream ss;
    ss << f.rdbuf();
    out = ss.str();
    return !out.empty();
}

void copy_cstr(char* dst, size_t cap, const char* src) {
    if (!dst || cap == 0) return;
    if (!src) { dst[0] = '\0'; return; }
    std::strncpy(dst, src, cap - 1);
    dst[cap - 1] = '\0';
}

// Test-only showcase fixture (reads GILTUI_VTMB_UP_DIR; never compiled into giltui.dll).
void populate_test_menu_data(giltui::MenuCatalog& catalog, giltui::MenuSnapshot& snap,
                             std::unordered_map<std::string, std::vector<int>>& quest_history) {
    snap = giltui::MenuSnapshot{};
    copy_cstr(snap.char_name, sizeof(snap.char_name), "Elena Vance");
    snap.clan_id = 7;
    copy_cstr(snap.clan_name, sizeof(snap.clan_name), "Tremere");
    copy_cstr(snap.map_name, sizeof(snap.map_name), "sm_hub_1");
    copy_cstr(snap.active_weapon, sizeof(snap.active_weapon), "item_w_colt_anaconda");
    copy_cstr(snap.worn_armor, sizeof(snap.worn_armor), "item_a_hvy_leather");
    snap.health = 82;
    snap.max_health = 100;
    snap.blood = 7;
    snap.max_blood = 10;
    snap.humanity = 7;
    snap.masquerade = 2;
    snap.xp = 14;
    snap.money = 1240;
    snap.armor_rating = 3;

    const uint8_t attrs[giltui::kNumAttributes] = {2, 3, 2,  3, 3, 2,  4, 4, 3};
    const uint8_t abls[giltui::kNumAbilities]   = {1, 2, 1, 3,  3, 2, 3, 3,  4, 2, 3, 4};
    const uint8_t discs[giltui::kNumDisciplines]= {0, 3, 0, 0, 2, 0, 0, 0, 0, 0, 4};
    std::memcpy(snap.attributes, attrs, sizeof(attrs));
    std::memcpy(snap.abilities, abls, sizeof(abls));
    std::memcpy(snap.disciplines, discs, sizeof(discs));

    const char* env_dir = std::getenv("GILTUI_VTMB_UP_DIR");
    std::string up_root = (env_dir && env_dir[0])
        ? std::string(env_dir)
        : std::string();
    if (!up_root.empty() && up_root.back() != '/' && up_root.back() != '\\') up_root.push_back('/');

    std::string txt;
    bool loaded_real_traits = false;
    bool loaded_real_xp = false;
    bool loaded_real_quests = false;

    if (read_test_disk_file(up_root + "vdata/system/traiteffects000.txt", txt)) {
        catalog.parse_traiteffects(txt.c_str());
        loaded_real_traits = true;
    }
    if (read_test_disk_file(up_root + "vdata/system/experience_table.txt", txt)) {
        catalog.parse_experience_table(txt.c_str());
        loaded_real_xp = true;
    }
    if (read_test_disk_file(up_root + "vdata/system/quests_santamonica.txt", txt)) {
        catalog.parse_quest_file(txt.c_str(), "Santa Monica");
        loaded_real_quests = true;
    }
    if (read_test_disk_file(up_root + "vdata/system/quests_downtown.txt", txt)) {
        catalog.parse_quest_file(txt.c_str(), "Downtown");
    }
    if (read_test_disk_file(up_root + "vdata/system/mapnames_localized.txt", txt)) {
        catalog.parse_map_names(txt.c_str());
    }
    if (read_test_disk_file(up_root + "vdata/system/stats.txt", txt)) {
        catalog.parse_stat_help(txt.c_str());
    }

    if (!loaded_real_traits) {
        catalog.parse_traiteffects(
            "TraitEffectsData {\n"
            "  TraitEffectGroup {\n"
            "    \"InternalName\" \"Item (Heavy Leather)\"\n"
            "    TraitEffect { \"Trait\" \"Armor_Rating\" \"Modifier\" \"+3\" }\n"
            "    TraitEffect { \"Trait\" \"Dexterity\" \"Modifier\" \"-1\" }\n"
            "  }\n"
            "  TraitEffectGroup {\n"
            "    \"InternalName\" \"Item (Light Leather)\"\n"
            "    TraitEffect { \"Trait\" \"Armor_Rating\" \"Modifier\" \"+2\" }\n"
            "  }\n"
            "}\n");
    }
    if (!loaded_real_xp) {
        catalog.parse_experience_table(
            "Carson01 | Found Carson clue | 101\n"
            "Bail02   | Reported Durbin   | 201\n");
    }

    struct DemoItem {
        const char* cls; const char* name; const char* type; const char* model;
        int worth; int sell; int count; uint32_t flags; bool drop;
        int dmg; const char* dmg_t; int range; float rate; const char* ammo;
        int armor; int dex; int blood; const char* desc;
    };
    const DemoItem demo_items[] = {
        {"item_w_colt_anaconda", "Colt Anaconda", "weapon_firearm", "models/weapons/anaconda/info/i_anaconda.mdl",
         250, 50, 1, giltui::kItemFlagEquipped, true, 3, "Lethal", 35, 0.70f, ".44 Magnum Rounds", 0, 0, 0,
         "A .44 magnum revolver. Feelin' lucky, punk? A large caliber monster with the power to stop almost anyone dead in his tracks. Alternate Fire Mode: Fan."},
        {"item_w_ithaca_m_37", "Ithaca M37", "weapon_firearm", "models/weapons/ithaca/info/i_ithaca.mdl",
         90, 18, 1, 0, true, 2, "Lethal", 25, 1.00f, "12-Gauge Buckshot", 0, 0, 0,
         "An Ithaca M37 pump-action 12-gauge shotgun favored by law enforcement and street hunters alike."},
        {"item_w_glock_17c", "GLOCK 19", "weapon_firearm", "models/weapons/glock/info/i_glock.mdl",
         180, 36, 1, 0, true, 2, "Lethal", 30, 0.35f, "9mm Rounds", 0, 0, 0,
         "Compensated 9mm semi-automatic pistol with light trigger pull and high capacity."},
        {"item_w_katana", "Katana", "weapon_melee", "models/weapons/katana/info/i_katana.mdl",
         215, 20, 1, 0, true, 3, "Lethal", 0, 1.00f, "", 0, 0, 0,
         "Folded steel curved blade balanced for swift, lethal arcs."},
        {"item_w_fireaxe", "Fire Axe", "weapon_melee", "models/weapons/fireaxe/info/i_fireaxe.mdl",
         180, 36, 1, 0, true, 2, "Lethal", 0, 1.00f, "", 0, 0, 0,
         "Heavy red-headed axe pried from an emergency cabinet."},
        {"item_w_knife", "Knife", "weapon_melee", "models/weapons/knife/info/i_knife.mdl",
         50, 10, 1, 0, true, 2, "Lethal", 0, 1.00f, "", 0, 0, 0,
         "Blackened carbon-steel combat knife. Easily concealed beneath a coat."},
        {"item_a_hvy_leather", "Heavy Leather", "armor", "models/scenery/misc/armor/LeatherHeavy/LeatherHeavy.mdl",
         285, 57, 1, giltui::kItemFlagWorn | giltui::kItemFlagEquipped, false, 0, "", 0, 0.0f, "", 3, -1, 0,
         "This is a set of heavy leather clothing. Heavy leather clothing has an armor rating of 3, but hinders movement, resulting in a -1 penalty to Dexterity."},
        {"item_a_lt_leather", "Light Leather", "armor", "models/scenery/misc/armor/LeatherLight/LeatherLight.mdl",
         125, 25, 1, 0, false, 0, "", 0, 0.0f, "", 2, 0, 0,
         "Supple dark leather jacket offering modest protection without hindering movement."},
        {"item_g_bloodpack", "Blood Pack", "bloodpack", "models/items/bloodpack/info/info_bloodpack.mdl",
         55, 11, 4, 0, true, 0, "", 0, 0.0f, "", 0, 0, 3,
         "A bag of blood routinely used in hospitals for transfusions. Using it restores 3 blood points."},
        {"item_g_bluebloodpack", "Blue Blood Pack", "bloodpack", "models/items/bloodpack/info/info_bloodpack.mdl",
         110, 22, 2, 0, true, 0, "", 0, 0.0f, "", 0, 0, 5,
         "Rare Ventrue-grade vitae harvested under clinical conditions. Restores 5 blood points."},
        {"item_g_eldervitaepack", "Elder Vitae", "bloodpack", "models/items/bloodpack/info/info_bloodpack.mdl",
         185, 37, 1, 0, true, 0, "", 0, 0.0f, "", 0, 0, 8,
         "Concentrated blood of an ancient Kindred. Restores 8 blood points."},
        {"item_p_occult_thaum_damage", "Daimonori", "powerup", "models/items/occult/info/i_occult.mdl",
         50, 10, 1, 0, true, 0, "", 0, 0.0f, "", 0, 0, 0,
         "An ancient occult relic vibrating with thaumaturgic resonance. Increases Thaumaturgy damage while carried."},
        {"item_p_occult_lockpicking", "Antique Locket", "powerup", "models/items/occult/info/i_occult.mdl",
         50, 10, 1, 0, true, 0, "", 0, 0.0f, "", 0, 0, 0,
         "Worn silver charm etched with occult sigils. Grants +1 to Lockpicking while carried."},
        {"item_g_lockpick", "Lockpick", "generic", "models/items/lockpick/info/i_lockpick.mdl",
         35, 7, 1, 0, false, 0, "", 0, 0.0f, "", 0, 0, 0,
         "Tension wrench and rake picks rolled in oiled leather. Required to force mechanical tumbler locks."},
        {"item_g_astrolite", "Astrolite", "generic", "models/items/astrolite/info/i_astrolite.mdl",
         0, 0, 1, 0, false, 0, "", 0, 0.0f, "", 0, 0, 0,
         "Binary liquid explosive in a sealed canister intended for the Sabbat warehouse."},
        {"item_g_mercurio_journal", "Mercurio's Journal", "generic", "",
         0, 0, 1, 0, false, 0, "", 0, 0.0f, "", 0, 0, 0,
         "Water-stained pages filled with shipping manifests from the Santa Monica pier."},
        {"item_g_oceanhouse_diary", "Ocean House Diary", "generic", "",
         0, 0, 1, 0, false, 0, "", 0, 0.0f, "", 0, 0, 0,
         "The brittle leather diary of the hotelier's wife."},
        {"item_k_carson_apt_key", "Carson's Apartment Key", "key", "",
         0, 0, 1, 0, false, 0, "", 0, 0.0f, "", 0, 0, 0,
         "Brass key tagged 'Santa Monica Suites - Apt 1'."},
    };

    for (const auto& di : demo_items) {
        giltui::ItemCatalogMeta m;
        m.classname = di.cls;
        std::string item_txt;
        if (read_test_disk_file(up_root + "vdata/items/" + std::string(di.cls) + ".txt", item_txt)) {
            catalog.parse_item_vdata(item_txt.c_str(), m);
        }
        if (m.display_name.empty()) m.display_name = di.name;
        if (m.type_raw.empty())     m.type_raw = di.type;
        if (m.infomodel.empty())    m.infomodel = di.model;
        if (m.worth == 0 && di.worth > 0) m.worth = di.worth;
        if (m.sell_price == 0 && di.sell > 0) m.sell_price = di.sell;
        if (m.dmg_num == 0 && di.dmg > 0) { m.dmg_num = di.dmg; m.dmg_type = di.dmg_t; }
        if (m.range_ft == 0 && di.range > 0) m.range_ft = di.range;
        if (m.attack_rate <= 0.0f && di.rate > 0.0f) m.attack_rate = di.rate;
        if (m.ammo_name.empty() && di.ammo[0]) m.ammo_name = di.ammo;
        if (m.armor_rating == 0 && di.armor > 0) { m.armor_rating = di.armor; m.dex_penalty = di.dex; }
        if (m.blood_restored == 0 && di.blood > 0) m.blood_restored = di.blood;
        if (m.description.empty()) m.description = di.desc;
        if (!di.drop) m.is_droppable = false;
        catalog.register_item_meta(m);

        giltui::MenuItemEntry& ent = snap.items[snap.item_count++];
        copy_cstr(ent.classname, sizeof(ent.classname), di.cls);
        ent.count = di.count;
        ent.flags = di.flags;
    }

    if (!loaded_real_quests) {
        const char* q_sm =
            "QuestTable {\n"
            "  Quest {\n"
            "    \"Title\" \"Arthur Knox\"\n"
            "    \"DisplayName\" \"A Bounty For The Hunter\"\n"
            "    CompletionState { \"ID\" \"1\" \"Type\" \"incomplete\" \"Description\" \"The bondsman Arthur Kilpatrick wants you to locate his bounty hunter, Carson, and ask him to return to work. Carson lives at the Santa Monica Suites, in Apartment 1.\" }\n"
            "    CompletionState { \"ID\" \"2\" \"Type\" \"incomplete\" \"Description\" \"After entering Carson's apartment, you found some information about the last case he was working on. He mentioned something about the tattoo parlor. Perhaps you need to go there next.\" \"AwardXP\" \"Carson01\" }\n"
            "    CompletionState { \"ID\" \"5\" \"Type\" \"success\" \"Description\" \"You located Carson and told Arthur he is not coming back, and you got paid.\" }\n"
            "  }\n"
            "  Quest {\n"
            "    \"Title\" \"Bail Jumper\"\n"
            "    \"DisplayName\" \"Jumpin' The Bail\"\n"
            "    CompletionState { \"ID\" \"1\" \"Type\" \"incomplete\" \"Description\" \"Arthur Kilpatrick, the bondsman, has asked you to find some clue as to where Muddy Mike Durbin has gone.\" }\n"
            "    CompletionState { \"ID\" \"3\" \"Type\" \"success\" \"Description\" \"You told Arthur that Mr. Durbin left Santa Monica.\" \"AwardXP\" \"Bail02\" }\n"
            "  }\n"
            "  Quest {\n"
            "    \"Title\" \"Mercurio\"\n"
            "    \"DisplayName\" \"Wherefore Art Thou, Mercurio?\"\n"
            "    CompletionState { \"ID\" \"1\" \"Type\" \"incomplete\" \"Description\" \"Prince LaCroix instructed you to meet your contact Mercurio in Santa Monica to acquire the Astrolite for the Sabbat warehouse.\" }\n"
            "  }\n"
            "  Quest {\n"
            "    \"Title\" \"Knox Asian\"\n"
            "    \"DisplayName\" \"The Hunted Hunter\"\n"
            "    CompletionState { \"ID\" \"1\" \"Type\" \"incomplete\" \"Description\" \"Knox asked you to deal with the hunter stalking him.\" }\n"
            "    CompletionState { \"ID\" \"8\" \"Type\" \"failure\" \"Description\" \"You have killed Knox, making your quest to kill the Asian vampire irrelevant.\" }\n"
            "  }\n"
            "}\n";
        const char* q_dt =
            "QuestTable {\n"
            "  Quest {\n"
            "    \"Title\" \"Regent\"\n"
            "    \"DisplayName\" \"A Plague For The Angels\"\n"
            "    CompletionState { \"ID\" \"1\" \"Type\" \"incomplete\" \"Description\" \"Regent Strauss has tasked you with investigating a mysterious plague spreading through Downtown Los Angeles.\" }\n"
            "  }\n"
            "}\n";
        catalog.parse_quest_file(q_sm, "Santa Monica");
        catalog.parse_quest_file(q_dt, "Downtown");
        catalog.parse_map_names("MapNames { \"sm_hub_1\" \"Santa Monica\" }");
        catalog.parse_stat_help(
            "StatData {\n"
            "  \"InternalName\" \"Strength\"\n"
            "  \"HelpText\" \"Strength is a measure of your character's physical prowess. It is crucial for both the Unarmed and Melee Combat feats.\"\n"
            "}\n");
    }

    struct DemoQ { const char* title; int state; std::initializer_list<int> hist; };
    const DemoQ dqs[] = {
        {"Arthur Knox", 2, {1, 2}},
        {"Mercurio",    1, {1}},
        {"Regent",      1, {1}},
        {"Bail Jumper", 3, {1, 3}},
        {"Knox Asian",  8, {1, 8}},
    };
    for (const auto& dq : dqs) {
        giltui::MenuQuestState& qs = snap.quests[snap.quest_count++];
        copy_cstr(qs.title, sizeof(qs.title), dq.title);
        qs.state = dq.state;
        int n = 0;
        for (int h : dq.hist) {
            if (n < giltui::kMaxQuestHistory) qs.history[n++] = h;
        }
        qs.history_count = static_cast<uint8_t>(n);
        std::string key = dq.title;
        for (char& c : key) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        quest_history[key] = std::vector<int>(dq.hist.begin(), dq.hist.end());
    }
}

// The stained-glass character sheet: what is lit, what can be selected and how, and that it stays off.
int g_alt_held = 0;
int BLSE_CALL mock_alt_state(void*, const char* key) { return key && std::strcmp(key, "ALT") == 0 ? g_alt_held : 0; }

// The screens play the game's own clicks.
void test_ui_sounds(const giltui::UiViewport& vp) {
    MockHostState mock;
    BLSE_HostAPI host = make_mock_host(mock);
    giltui::UiCanvas canvas;
    canvas.attach(&host);
    giltui::MenuSuite menu;
    menu.init(&host, nullptr, nullptr);
    menu.set_rose_sheet(true);
    giltui::MenuSnapshot s{};
    std::strncpy(s.char_name, "Unnamed", sizeof(s.char_name) - 1);
    std::fill(std::begin(s.attributes), std::end(s.attributes), static_cast<uint8_t>(1));
    auto run = [&](float seconds) {
        for (int i = 0; i < static_cast<int>(seconds * 60.0f); ++i) {
            canvas.begin_frame(vp);
            menu.update_and_draw(canvas, 1.0f / 60.0f);
            canvas.end_frame();
        }
    };
    using Sounds = std::vector<std::string>;
    menu.open(giltui::MenuTab::Character);
    menu.apply_snapshot(s);
    run(4.0f);
    CHECK((mock.sounds == Sounds{giltui::kClickOn}));
    menu.on_key_down("w", "game");
    menu.on_key_down("l", "game");
    run(0.5f);
    menu.close();
    CHECK((mock.sounds == Sounds{giltui::kClickOn, giltui::kHighlight, giltui::kHighlight, giltui::kClickOff}));
}

void test_rose_sheet(const giltui::UiViewport& vp) {
    using Kind = giltui::RoseSheet::Kind;
    MockHostState mock;
    BLSE_HostAPI host = make_mock_host(mock);
    host.key_state = mock_alt_state;
    host.context = &mock;
    giltui::UiCanvas canvas;
    canvas.attach(&host);
    giltui::MenuSuite menu;
    menu.init(&host, nullptr, nullptr);
    giltui::MenuSnapshot s{};
    std::unordered_map<std::string, std::vector<int>> no_history;
    populate_test_menu_data(menu.catalog(), s, no_history); // the texts
    s = giltui::MenuSnapshot{};
    const char* env_dir = std::getenv("GILTUI_VTMB_UP_DIR");
    std::string docs, root = (env_dir && env_dir[0])
        ? std::string(env_dir)
        : std::string();
    if (!root.empty() && root.back() != '/' && root.back() != '\\') root.push_back('/');
    if (read_test_disk_file(root + "vdata/system/clandoc000.txt", docs)) {
        menu.catalog().parse_clan_docs(docs.c_str());
        CHECK(menu.catalog().clan_text("Toreador").find("Toreador") == 0 && menu.catalog().clan_text("brujah").size() > 100);
    }
    menu.catalog().parse_clan_docs("\"Name\" \"Salubri \"\n\"Description\" \"Healers.\"\n");
    CHECK(menu.catalog().clan_text("Salubri") == "Healers." && menu.catalog().clan_text("nobody").empty());
    std::strncpy(s.char_name, "Unnamed", sizeof(s.char_name) - 1);
    s.clan_id = 6;
    std::strncpy(s.clan_name, "Toreador", sizeof(s.clan_name) - 1);
    std::strncpy(s.map_name, "sm_hub_1", sizeof(s.map_name) - 1);
    const uint8_t attr[9] = {1, 1, 1, 1, 2, 2, 1, 1, 2};
    const uint8_t abil[12] = {1, 1, 0, 1, 1, 0, 0, 0, 0, 0, 1, 1};
    std::copy(attr, attr + 9, s.attributes);
    std::copy(abil, abil + 12, s.abilities);
    s.disciplines[1] = 1; s.disciplines[2] = 2; s.disciplines[8] = 1;
    s.humanity = 7;
    menu.apply_snapshot(s);
    auto draw = [&](float dt = 0.016f) {
        canvas.begin_frame(vp);
        menu.update_and_draw(canvas, dt);
        canvas.end_frame();
    };
    auto lit = [&] {
        int n = 0;
        for (const auto& kv : mock.elements) {
            const size_t us = kv.first.rfind('_');
            if (kv.first.rfind("ms.rs.p", 0) == 0 && us != std::string::npos && std::atoi(kv.first.c_str() + us + 1) < 5) ++n;
        }
        return n;
    };
    menu.set_open_for_preview(giltui::MenuTab::Character);
    draw();
    CHECK(mock.elements.count("ms.rs.win") == 0 && mock.elements.count("ms.win") == 1); // off unless turned on
    menu.set_rose_sheet(true);
    draw();
    CHECK(mock.elements.count("ms.rs.win") == 1 && mock.elements.count("ms.win") == 0);
    CHECK(lit() == 12 + 6);                                            // one pane per point
    CHECK(mock.elements["ms.rs.fv0"].text == "2" && mock.elements["ms.rs.fv13"].text == "2"); // Strength + Brawl, Manipulation + Finance
    CHECK(mock.elements.count("ms.rs.dk1") == 0);                      // Humanity 7: the full light
    CHECK(menu.rose_sheet().selected().kind == Kind::Clan);
    CHECK(mock.elements["ms.rs.dn"].text == "Toreador");
    dump_elements_json(mock, "build/preview_rose_early.json");

    // The mouse: the reference frame's own coordinates at 1920 x 1080
    auto at = [&](float x, float y) { menu.on_mouse_move(0.0f, 0.0f, x / 1920.0f, y / 1080.0f); return menu.rose_sheet().selected(); };
    CHECK(at(960.0f, 575.0f - 88.0f).index == 2);                      // Stamina's ring
    CHECK((at(1050.0f, 420.0f) == giltui::RoseSheet::Selection{Kind::Attribute, 0}));  // Strength
    CHECK((at(1030.0f, 300.0f) == giltui::RoseSheet::Selection{Kind::Ability, 0}));    // Brawl
    CHECK((at(890.0f, 300.0f) == giltui::RoseSheet::Selection{Kind::Ability, 3}));     // Subterfuge
    CHECK((at(150.0f, 600.0f) == giltui::RoseSheet::Selection{Kind::Discipline, 1}));  // Auspex
    CHECK(at(200.0f, 830.0f).kind == Kind::Humanity && at(200.0f, 950.0f).kind == Kind::Masquerade);
    CHECK(at(1700.0f, 900.0f).kind == Kind::Masquerade);               // nothing there: the selection stays
    // One grid: every edge of an attribute meets an edge of an ability, and what makes up a feat lies side by side.
    for (const giltui::rose::Sector& c : giltui::rose::kSectors) CHECK(std::fmod(c.a0, 30.0f) == 0.0f && std::fmod(c.a1, 30.0f) == 0.0f);
    CHECK((at(700.0f, 505.0f) == giltui::RoseSheet::Selection{Kind::Ability, 11}));    // Scholarship: Intelligence and Charisma
    for (int i = 0; i < 30; ++i) draw();
    dump_elements_json(mock, "build/preview_rose_select.json");
    CHECK(mock.elements.count("ms.rs.o3") == 1 && mock.elements.count("ms.rs.o7") == 1 && mock.elements.count("ms.rs.o20") == 1);
    // Every sector's middle selects that sector, and every key press leads to something that exists
    at(960.0f, 575.0f);
    for (const char* k : {"w", "w", "w", "d", "d", "s", "s", "s", "a", "a", "s", "s", "w", "w", "d", "d", "d"}) {
        menu.on_key_down(k, "game");
        draw();
        CHECK(!mock.elements["ms.rs.dn"].text.empty());
    }
    at(960.0f, 575.0f);
    menu.on_key_down("w", "game"); menu.on_key_down("w", "game");
    CHECK((menu.rose_sheet().selected() == giltui::RoseSheet::Selection{Kind::Attribute, 0}));
    menu.on_key_down("w", "game");
    CHECK((menu.rose_sheet().selected() == giltui::RoseSheet::Selection{Kind::Ability, 0}));
    for (int i = 0; i < 12; ++i) menu.on_key_down("d", "game");        // once around
    CHECK((menu.rose_sheet().selected() == giltui::RoseSheet::Selection{Kind::Ability, 0}));

    // A late character: more points than panes, a bonus from the game, failing light, four disciplines
    const uint8_t attr2[9] = {5, 4, 4, 1, 2, 3, 2, 2, 4};
    const uint8_t abil2[12] = {5, 4, 4, 2, 0, 3, 2, 4, 1, 0, 2, 1};
    std::copy(attr2, attr2 + 9, s.attributes);
    std::copy(abil2, abil2 + 12, s.abilities);
    s.clan_id = 2;
    std::strncpy(s.clan_name, "Brujah", sizeof(s.clan_name) - 1);
    std::fill(std::begin(s.disciplines), std::end(s.disciplines), static_cast<uint8_t>(0));
    s.disciplines[2] = 4; s.disciplines[7] = 5; s.disciplines[8] = 1;
    s.humanity = 4; s.masquerade = 3; s.xp = 6; s.armor_rating = 3;
    s.feats[0] = 11;                                                   // Strength 5 + Brawl 5, and the clan's bonus
    menu.apply_snapshot(s);
    draw();
    CHECK(lit() == 27 + 28);
    CHECK(mock.elements.count("ms.rs.p9_5") == 1 && mock.elements.count("ms.rs.p9_6") == 1 && mock.elements.count("ms.rs.p13_5") == 0);
    CHECK(mock.elements.count("ms.rs.dk1") == 1);
    CHECK(mock.elements["ms.rs.xv0"].text == "11" && mock.elements["ms.rs.xf0"].text.find("1 bonus") != std::string::npos);
    const size_t els = canvas.active_element_count();
    std::printf("Stained-glass sheet elements: %u (budget <= 400)\n", static_cast<unsigned>(els));
    CHECK(els <= 400);
    dump_elements_json(mock, "build/preview_rose_late.json");
    g_alt_held = 1;
    draw();
    CHECK(mock.elements.count("ms.rs.lb") == 1 && mock.elements["ms.rs.lx0"].text == "5");
    dump_elements_json(mock, "build/preview_rose_list.json");
    g_alt_held = 0;
    draw();
    CHECK(mock.elements.count("ms.rs.lb") == 0);
    s.disciplines[10] = 2; s.disciplines[5] = 5; s.clan_id = 0;        // five disciplines, a clan from a mod
    s.humanity = 0;
    std::strncpy(s.clan_name, "Salubri", sizeof(s.clan_name) - 1);
    menu.apply_snapshot(s);
    at(200.0f, 600.0f);
    draw();
    CHECK(giltui::RoseSheet::shown_disciplines(s).size() == 5);
    dump_elements_json(mock, "build/preview_rose_five.json");
    menu.on_hud_click("ms.rs.tab2", "MOUSE1", 1104.0f / 1920.0f, 45.0f / 1080.0f);
    CHECK(menu.active_tab() == giltui::MenuTab::Journal);
    draw();
    CHECK(mock.elements.count("ms.rs.win") == 0 && mock.elements.count("ms.win") == 1);

    // On a wide, a narrow and a small screen nothing begins outside the screen
    for (const giltui::UiViewport& other : {giltui::UiViewport{2560, 1080, 1.0f}, giltui::UiViewport{1280, 1024, 1.0f}, giltui::UiViewport{1280, 720, 1.08f}}) {
        menu.set_open_for_preview(giltui::MenuTab::Character);
        canvas.begin_frame(other);
        menu.update_and_draw(canvas, 0.016f);
        canvas.end_frame();
        CHECK(mock.elements.count("ms.rs.hzb0") == 1);
    }
    CHECK(mock.refused_sprites == 0);
    // Every pane lies in the pictures, and in the window
    for (int i = 0; i < 21; ++i)
        for (int n = 0; n < 7; ++n) {
            const giltui::rose::Rect& r = giltui::rose::kPanes[i][n];
            CHECK((r.w > 0.0f) == (n < 5 || i >= 9));
            CHECK(r.x + r.w <= giltui::rose::kPanesW && r.y + r.h <= giltui::rose::kPanesH);
        }
}


void check_all_elements_in_bounds(const MockHostState& mock, const char* tag) {
    for (const auto& kv : mock.elements) {
        const auto& e = kv.second;
        if (e.kind == "box" || e.kind == "sprite" || e.kind == "input") {
            if (e.x < -0.005f || e.y < -0.005f || e.x + e.w > 1.005f || e.y + e.h > 1.005f) {
                std::fprintf(stderr, "OUT OF BOUNDS [%s] %s: x=%.4f y=%.4f w=%.4f h=%.4f\n",
                             tag, kv.first.c_str(), e.x, e.y, e.w, e.h);
                CHECK(false);
            }
        } else if (e.kind == "line") {
            if (e.x0 < -0.005f || e.x1 < -0.005f || e.x0 > 1.005f || e.x1 > 1.005f ||
                e.y0 < -0.005f || e.y1 < -0.005f || e.y0 > 1.005f || e.y1 > 1.005f) {
                std::fprintf(stderr, "OUT OF BOUNDS [%s] line %s\n", tag, kv.first.c_str());
                CHECK(false);
            }
        }
    }
}

void test_menu_suite_and_dump_previews() {
    giltui::UiViewport vp;
    vp.update(1920, 1080);

    // 1. Catalog vdata parser checks (real VTMB TraitEffectGroup, experience_table, base_ Python helper, items, quests)
    {
        // Verify Python helper reads base_<stat> for VTMB traits (Python 2.1 explicit-arg helpers)
        const char* py_src = giltui::python_menu_helper_source();
        CHECK(std::strstr(py_src, "'base_' + n") != nullptr);
        CHECK(std::strstr(py_src, "_giltui_gb(p, s, 1)") != nullptr);
        CHECK(std::strstr(py_src, "_giltui_gb(p, s, 0)") != nullptr);

        // Real Unofficial_Patch traiteffects000.txt TraitEffectGroup schema
        giltui::MenuCatalog cat;
        cat.parse_traiteffects(
            "TraitEffectsData\n{\n"
            "  TraitEffectCategory {\n"
            "    \"InternalName\" \"Item\"\n"
            "    TraitEffectGroup {\n"
            "      \"InternalName\" \"Item (Heavy Leather)\"\n"
            "      TraitEffect { \"Trait\" \"Armor_Rating\" \"Modifier\" \"+3\" }\n"
            "      TraitEffect { \"Trait\" \"Dexterity\" \"Modifier\" \"-1\" }\n"
            "    }\n"
            "    TraitEffectGroup {\n"
            "      \"InternalName\" \"Item (Body Armor)\"\n"
            "      TraitEffect { \"Trait\" \"Armor_Rating\" \"Modifier\" \"+5\" }\n"
            "      TraitEffect { \"Trait\" \"Dexterity\" \"Modifier\" \"-2\" }\n"
            "    }\n"
            "  }\n"
            "}\n");
        giltui::ItemCatalogMeta hl;
        hl.classname = "item_a_hvy_leather";
        cat.parse_item_vdata(
            "WeaponData {\n"
            "  \"printname\" \"Heavy Leather\"\n"
            "  \"item_type\" \"armor\"\n"
            "  \"item_worth\" \"285\"\n"
            "  \"wield_effect\" \"Item (Heavy Leather)\"\n"
            "  \"is_droppable\" \"0\"\n"
            "}\n", hl);
        CHECK(hl.display_name == "Heavy Leather");
        CHECK(hl.armor_rating == 3);
        CHECK(hl.dex_penalty == -1);
        CHECK(hl.worth == 285);
        CHECK(!hl.is_droppable);

        giltui::ItemCatalogMeta ba;
        ba.classname = "item_a_body_armor";
        cat.parse_item_vdata(
            "WeaponData {\n"
            "  \"printname\" \"Body Armor\"\n"
            "  \"item_type\" \"armor\"\n"
            "  \"wield_effect\" \"Item (Body Armor)\"\n"
            "}\n", ba);
        CHECK(ba.armor_rating == 5);
        CHECK(ba.dex_penalty == -2);

        // Real VTMB experience_table.txt resolver (key | desc | val -> val / 100)
        cat.parse_experience_table(
            "> comment\n"
            "Carson01 | Found Carson clue | 101\n"
            "Tutor01  | Escaped Sabbat    | 201\n"
            "Grout02  | Mansion           | 301\n");
        CHECK(cat.resolve_xp_award("Carson01") == 1);
        CHECK(cat.resolve_xp_award("Tutor01") == 2);
        CHECK(cat.resolve_xp_award("Grout02") == 3);
        CHECK(cat.resolve_xp_award("4") == 4);
        CHECK(cat.resolve_xp_award("UnknownKey99") == 0);

        // Quest history serialization & roundtrip across saves
        giltui::MenuWorld mw;
        mw.handle_quest_changed("Arthur Knox", 1);
        mw.handle_quest_changed("Arthur Knox", 2);
        mw.handle_level_shutdown(); // must NOT clear history on map transition.
        std::string ser = mw.serialize_quest_history();
        CHECK(ser.find("arthur knox=1,2") != std::string::npos);
        giltui::MenuWorld mw2;
        mw2.deserialize_quest_history(ser);
        CHECK(mw2.serialize_quest_history().find("arthur knox=1,2") != std::string::npos);
        mw2.handle_new_game(); // DOES clear on new game
        CHECK(mw2.serialize_quest_history().empty());

        // R5-1: Real BLSE new-game lifecycle: chargen_finished -> new_game (save store wiped!) -> level_init -> snapshot
        MockHostState save_mock;
        BLSE_HostAPI save_host = make_mock_host(save_mock);
        giltui::MenuWorld mw_cg;
        mw_cg.init(&save_host, BLSE_SPLIT_NONE);
        mw_cg.handle_chargen_finished("Elena Vance");
        save_mock.save_records.clear(); // VTMB starts new game with empty save globals
        mw_cg.handle_new_game();
        CHECK(save_mock.save_records.empty()); // not written before level_init
        mw_cg.handle_level_init("sp_theatre");
        CHECK(save_mock.save_records["giltui.cname"] == "Elena Vance");
        giltui::MenuRequestMsg req_cg;
        req_cg.op = static_cast<int32_t>(giltui::MenuOp::Snapshot);
        auto snap_cg_p = std::make_unique<giltui::MenuSnapshot>();
        mw_cg.handle_request(req_cg, *snap_cg_p);
        CHECK(std::strcmp(snap_cg_p->char_name, "Elena Vance") == 0);
        // Simulate save/load restore in a fresh MenuWorld
        giltui::MenuWorld mw_ld;
        mw_ld.init(&save_host, BLSE_SPLIT_NONE);
        mw_ld.handle_game_loaded();
        auto snap_ld_p = std::make_unique<giltui::MenuSnapshot>();
        mw_ld.handle_request(req_cg, *snap_ld_p);
        CHECK(std::strcmp(snap_ld_p->char_name, "Elena Vance") == 0);
        // A save from when the mod was called BloodUI: its values are found under the old names
        MockHostState old_mock;
        BLSE_HostAPI old_host = make_mock_host(old_mock);
        old_mock.save_records["bloodui.cname"] = "Old Name";
        old_mock.save_records["bloodui.qhist"] = ser;
        giltui::MenuWorld mw_old;
        mw_old.init(&old_host, BLSE_SPLIT_NONE);
        mw_old.handle_game_loaded();
        auto snap_old_p = std::make_unique<giltui::MenuSnapshot>();
        mw_old.handle_request(req_cg, *snap_old_p);
        CHECK(std::strcmp(snap_old_p->char_name, "Old Name") == 0);
        CHECK(mw_old.serialize_quest_history().find("arthur knox=1,2") != std::string::npos);

        // Regression: kPythonMenuHelper must be strict Python 2.1 (no ternary if/else, no nested def closures)
        {
            std::string py = giltui::python_menu_helper_source();
            CHECK(py.find(" else ") == std::string::npos);
            CHECK(py.find("    def ") == std::string::npos);
            CHECK(py.find("def _giltui_g(p,") != std::string::npos);
            CHECK(py.find("def _giltui_gb(p,") != std::string::npos);
        }

        // Regression: MenuWorld::init must seed linked_ from host->split_linked when already connected
        {
            static int sent_snaps = 0;
            sent_snaps = 0;
            BLSE_HostAPI split_host = make_mock_host(save_mock);
            split_host.split_linked = [](void*) -> int { return 1; };
            split_host.split_send = [](void*, const char* topic, const void*, size_t) -> int {
                if (topic && std::strcmp(topic, giltui::kTopicMenuSnap) == 0) ++sent_snaps;
                return 1;
            };
            giltui::MenuWorld mw_split;
            mw_split.init(&split_host, BLSE_SPLIT_WORLD);
            auto s_out = std::make_unique<giltui::MenuSnapshot>();
            mw_split.send_snapshot(*s_out);
            CHECK(sent_snaps == 1);

            // Regression: WorldStateBridge::handle_level_init marks in_level=1 immediately on split screen
            giltui::WorldStateBridge screen_bridge;
            screen_bridge.init(&split_host, BLSE_SPLIT_SCREEN, nullptr);
            const char map_payload[] = "sm_medical_1";
            screen_bridge.handle_level_init(map_payload, sizeof(map_payload) - 1);
            CHECK(screen_bridge.snapshot().in_level == 1);
            CHECK(std::strcmp(screen_bridge.snapshot().map_name, "sm_medical_1") == 0);
        }
    }

    // 2. Render all 3 unified tabs (Inventory, Character, Journal)
    MockHostState mock;
    BLSE_HostAPI host = make_mock_host(mock);
    giltui::UiCanvas canvas;
    canvas.attach(&host);

    auto menu_p = std::make_unique<giltui::MenuSuite>();
    auto& menu = *menu_p;
    menu.init(&host, nullptr, nullptr);

    auto snap_p = std::make_unique<giltui::MenuSnapshot>();
    auto& snap = *snap_p;
    std::unordered_map<std::string, std::vector<int>> qhist;
    populate_test_menu_data(menu.catalog(), snap, qhist);
    menu.set_quest_history(qhist);
    menu.set_active_weapon_ammo("item_w_colt_anaconda", 5, 6, 24);
    menu.apply_snapshot(snap);

    // Tab 1: Inventory — verify real vdata values loaded cleanly (Colt Anaconda, Katana, Heavy Leather)
    CHECK(menu.catalog().item_meta("item_w_colt_anaconda").dmg_num == 3);
    CHECK(menu.catalog().item_meta("item_w_colt_anaconda").worth == 250);
    CHECK(menu.catalog().item_meta("item_w_katana").dmg_num == 3);
    CHECK(menu.catalog().item_meta("item_w_katana").worth == 215);
    CHECK(menu.catalog().item_meta("item_a_hvy_leather").armor_rating == 3);
    CHECK(menu.catalog().item_meta("item_a_hvy_leather").dex_penalty == -1);
    CHECK(menu.catalog().resolve_xp_award("Carson01") == 1);

    menu.set_open_for_preview(giltui::MenuTab::Inventory);
    menu.set_category(giltui::ItemCategory::All);
    menu.set_sort(giltui::SortColumn::Name, true);
    // Select Colt Anaconda dynamically regardless of exact real printname sort order
    menu.set_selected_row(5);
    canvas.begin_frame(vp);
    menu.update_and_draw(canvas, 0.016f);
    canvas.end_frame();
    const size_t inv_els = canvas.active_element_count();
    std::printf("MenuSuite Inventory elements: %u (budget <= 400)\n", static_cast<unsigned>(inv_els));
    CHECK(inv_els > 80 && inv_els <= 400);
    // Standalone SkyUI Inventory must NOT render the Character/Journal tab bar.
    CHECK(mock.elements.count("ms.tab.0") == 0);
    CHECK(mock.elements.count("ms.tab.1") == 0);
    CHECK(mock.elements.count("ms.tab.2") == 0);
    CHECK(mock.elements.count("ms.card") == 1);
    CHECK(mock.elements.count("ms.bar.bg") == 1);

    // Settled frame must emit 0 redundant updates
    canvas.begin_frame(vp);
    menu.update_and_draw(canvas, 0.016f);
    canvas.end_frame();
    CHECK(canvas.last_frame_updates() == 0);

    // Unique sprite image budget check (<= 12)
    {
        std::unordered_set<std::string> imgs;
        for (const auto& kv : mock.elements) {
            if (kv.second.kind == "sprite" && !kv.second.path.empty()) imgs.insert(kv.second.path);
        }
        std::printf("MenuSuite Inventory unique images: %u (budget <= 12)\n", static_cast<unsigned>(imgs.size()));
        CHECK(imgs.size() <= 12);
    }
    dump_elements_json(mock, "build/preview_menu_inv.json");

    // Verify Esc after text_cancel does NOT close the suite
    menu.on_text_cancel("ms.inv.srch");
    menu.on_key_down("escape", "game");
    CHECK(menu.is_open());

    // Verify 1-5 column sort shortcut
    menu.on_key_down("4", "game");
    CHECK(menu.sort_column() == giltui::SortColumn::Value);
    menu.set_sort(giltui::SortColumn::Name, true);

    // Verify search filter (matches display_name AND type_label) and category filter work in 1 call
    menu.set_search_query("blood");
    CHECK(menu.filtered_item_count() >= 3); // Blood Pack, Blue Blood Pack, Elder Vitae (type=Blood)
    menu.set_search_query("");
    menu.set_category(giltui::ItemCategory::Firearms);
    CHECK(menu.filtered_item_count() == 3);
    menu.set_category(giltui::ItemCategory::All);

    // Ammo: a column in the Firearms category only, and on the card of every gun, held or not.
    {
        host.weapon_ammo = [](void*, const char* cls, BLSE_WeaponAmmo* out) -> int {
            const std::string c = cls;
            if (c == "item_w_colt_anaconda") { out->clip = 6; out->clip_size = 6; out->reserve = 24; return 1; }
            if (c == "item_w_ithaca_m_37") { out->clip = 0; out->clip_size = 8; out->reserve = 0; return 1; }
            if (c == "item_w_glock_17c") { out->clip = 3; out->clip_size = 15; out->reserve = 120; return 1; }
            return 0;
        };
        auto draw = [&] { canvas.begin_frame(vp); menu.update_and_draw(canvas, 0.016f); canvas.end_frame(); };
        auto card_stat = [&](const char* label) -> std::string {
            for (int i = 0; i < 6; ++i) {
                const std::string n = std::to_string(i);
                if (mock.elements.count("ms.st.l" + n) && mock.elements["ms.st.l" + n].text == label) return mock.elements["ms.st.v" + n].text;
            }
            return "";
        };
        for (int i = 0; i < menu.filtered_item_count(); ++i) {
            menu.set_selected_row(i);
            draw();
            if (mock.elements["ms.ins.nm"].text == "COLT ANACONDA") break;
        }
        CHECK(mock.elements.count("ms.col.5") == 0 && mock.elements.count("ms.ram0") == 0);
        CHECK(card_stat("AMMO") == "6 / 24" && !card_stat("RATE").empty() && !card_stat("VALUE").empty()); // the Anaconda
        CHECK(mock.elements["ms.ins.stt"].text.find(".44 Magnum") != std::string::npos);

        menu.set_category(giltui::ItemCategory::Firearms);
        draw();
        CHECK(mock.elements.count("ms.col.5") == 1);
        std::map<std::string, RecordedEl> by_gun;
        for (int i = 0; i < 3; ++i)
            by_gun[mock.elements["ms.rnm" + std::to_string(i)].text] = mock.elements["ms.ram" + std::to_string(i)];
        CHECK(by_gun["Colt Anaconda"].text == "6 / 24" && by_gun["Ithaca M37"].text == "0 / 0" && by_gun["GLOCK 19"].text == "3 / 120");
        CHECK(by_gun["Colt Anaconda"].color == by_gun["GLOCK 19"].color && by_gun["Ithaca M37"].color != by_gun["GLOCK 19"].color);
        CHECK(card_stat("AMMO") != "");
        check_all_elements_in_bounds(mock, "firearms");
        dump_elements_json(mock, "build/preview_menu_guns.json");
        // The empty space between each two columns is the same, in every category
        auto even_columns = [&](int rows, std::vector<std::string> cols, std::vector<std::string> cells) {
            std::vector<std::pair<float, float>> span;
            for (size_t c = 0; c < cols.size(); ++c) {
                float lo = 9.0f, hi = -9.0f;
                auto take = [&](const std::string& eid) {
                    if (!mock.elements.count(eid)) return;
                    const RecordedEl& e = mock.elements[eid];
                    float w = 0.0f, h = 0.0f;
                    mock_hud_measure_text(nullptr, e.text.c_str(), e.size, e.face.c_str(), e.weight, 0, 0.0f, 1.0f, &w, &h);
                    const float x0 = e.align == 2 ? e.x - w : e.x;
                    lo = std::min(lo, x0); hi = std::max(hi, x0 + w);
                };
                take(cols[c]);
                for (int i = 0; i < rows; ++i) take(cells[c] + std::to_string(i));
                span.push_back({lo, hi});
            }
            const float gap = span[1].first - span[0].second;
            CHECK(gap * 1920.0f > 27.0f);
            for (size_t c = 2; c < span.size(); ++c) CHECK(std::fabs((span[c].first - span[c - 1].second - gap) * 1920.0f) < 1.5f);
        };
        even_columns(3, {"ms.col.t0", "ms.col.t1", "ms.col.t2", "ms.col.t5", "ms.col.t3"}, {"ms.rnm", "ms.rtp", "ms.ref", "ms.ram", "ms.rvl"});
        menu.set_category(giltui::ItemCategory::Melee);
        draw();
        even_columns(18, {"ms.col.t0", "ms.col.t1", "ms.col.t2", "ms.col.t3"}, {"ms.rnm", "ms.rtp", "ms.ref", "ms.rvl"});
        menu.set_category(giltui::ItemCategory::All);
        draw();
        const float type_x = mock.elements["ms.col.t1"].x;
        menu.set_search_query("kat"); // typing in the search box moves nothing
        draw();
        CHECK(menu.filtered_item_count() >= 1 && mock.elements["ms.col.t1"].x == type_x);
        menu.set_search_query("");
        menu.set_category(giltui::ItemCategory::Firearms);
        draw();
        // Click the column: most rounds first; again: fewest first
        menu.on_hud_click("ms.col.5", "MOUSE1", 0.5f, 0.5f);
        CHECK(menu.sort_column() == giltui::SortColumn::Ammo);
        draw();
        CHECK(mock.elements["ms.rnm0"].text == "GLOCK 19" && mock.elements["ms.rnm2"].text == "Ithaca M37");
        menu.on_key_down("4", "game");
        draw();
        CHECK(mock.elements["ms.rnm0"].text == "Ithaca M37");
        menu.on_key_down("5", "game");
        CHECK(menu.sort_column() == giltui::SortColumn::Value);
        menu.set_sort(giltui::SortColumn::Ammo, false);
        menu.set_category(giltui::ItemCategory::All); // the column is gone, its order too
        CHECK(menu.sort_column() == giltui::SortColumn::Name);
        draw();
        CHECK(mock.elements.count("ms.col.5") == 0 && mock.elements.count("ms.ram0") == 0);
        host.weapon_ammo = nullptr; // an older BLSE: only the gun in hand
        menu.set_category(giltui::ItemCategory::Firearms);
        draw();
        int known = 0;
        for (int i = 0; i < 3; ++i) known += mock.elements["ms.ram" + std::to_string(i)].text == "5 / 24";
        CHECK(known == 1);
        menu.set_category(giltui::ItemCategory::All);
        menu.set_selected_row(5);
    }

    // Tab 2: Character — verify WASD keyboard navigation across Attributes -> Abilities -> Disciplines
    menu.set_open_for_preview(giltui::MenuTab::Character);
    menu.on_key_down("s", "game"); // Str(0) -> Dex(1)
    CHECK(menu.char_focus_kind() == 0 && menu.char_focus_index() == 1);
    menu.on_key_down("s", "game"); // Dex(1) -> Sta(2)
    menu.on_key_down("s", "game"); // Sta(2) -> Brawl(0) in Abilities
    CHECK(menu.char_focus_kind() == 1 && menu.char_focus_index() == 0);
    menu.on_key_down("d", "game"); // Brawl -> Firearms(4)
    menu.on_key_down("d", "game"); // Firearms -> Computer(8)
    menu.on_key_down("d", "game"); // Computer -> First owned Discipline (Auspex=1)
    CHECK(menu.char_focus_kind() == 2 && menu.char_focus_index() == 1);
    menu.on_key_down("a", "game"); // Back to Attributes
    menu.on_key_down("a", "game");
    menu.on_key_down("a", "game"); // Back to Strength(0) for clean preview
    canvas.begin_frame(vp);
    menu.update_and_draw(canvas, 0.016f);
    canvas.end_frame();
    const size_t char_els = canvas.active_element_count();
    std::printf("MenuSuite Character elements: %u (budget <= 400)\n", static_cast<unsigned>(char_els));
    CHECK(char_els > 80 && char_els <= 400);
    // Character/Journal dossier has 2 tabs (CHARACTER | JOURNAL), NOT Inventory.
    CHECK(mock.elements.count("ms.tab.0") == 0);
    CHECK(mock.elements.count("ms.tab.1") == 1);
    CHECK(mock.elements.count("ms.tab.2") == 1);
    dump_elements_json(mock, "build/preview_menu_char.json");

    test_rose_sheet(vp);
    test_ui_sounds(vp);

    // Tab 3: Journal — verify status filters, Z/X hub filter cycling, and real-vdata quest stages
    menu.set_open_for_preview(giltui::MenuTab::Journal);
    menu.set_journal_filter(giltui::JournalFilter::Completed);
    CHECK(menu.filtered_journal_count() == 1);
    menu.set_journal_filter(giltui::JournalFilter::Failed);
    CHECK(menu.filtered_journal_count() == 1);
    menu.set_journal_filter(giltui::JournalFilter::Letters);
    CHECK(menu.filtered_journal_count() == 2);
    menu.set_journal_filter(giltui::JournalFilter::Active);
    CHECK(menu.filtered_journal_count() == 3);
    menu.on_key_down("x", "game"); // All -> Santa Monica
    CHECK(menu.journal_hub_filter() == 1);
    CHECK(menu.filtered_journal_count() == 2);
    menu.on_key_down("z", "game"); // Back to All
    CHECK(menu.journal_hub_filter() == 0);
    menu.set_selected_row(1); // A Bounty For The Hunter (Stage 2 + Carson01 -> 1 XP)
    canvas.begin_frame(vp);
    menu.update_and_draw(canvas, 0.016f);
    canvas.end_frame();
    const size_t jour_els = canvas.active_element_count();
    std::printf("MenuSuite Journal elements: %u (budget <= 400)\n", static_cast<unsigned>(jour_els));
    CHECK(jour_els > 60 && jour_els <= 400);
    dump_elements_json(mock, "build/preview_menu_journal.json");

    // Verify '/' search hotkey strips stray leading '/' typed on the same keystroke
    menu.set_open_for_preview(giltui::MenuTab::Inventory);
    menu.on_key_down("/", "game");
    menu.on_text_changed("ms.inv.srch", "/");
    CHECK(menu.inventory_search().empty());
    menu.on_text_changed("ms.inv.srch", "katana");
    CHECK(menu.inventory_search() == "katana");
    menu.on_text_submit("ms.inv.srch");
    menu.set_search_query("");

    // Verify B2: I / C / L / Tab hotkeys toggle & switch while open
    menu.set_open_for_preview(giltui::MenuTab::Inventory);
    menu.on_key_down("i", "game");
    CHECK(!menu.is_open());
    menu.set_open_for_preview(giltui::MenuTab::Inventory);
    menu.on_key_down("c", "game");
    // Flush tab transition
    for (int i = 0; i < 20; ++i) { canvas.begin_frame(vp); menu.update_and_draw(canvas, 0.02f); canvas.end_frame(); }
    CHECK(menu.is_open() && menu.active_tab() == giltui::MenuTab::Character);
    // Q/E flips strictly between Character <-> Journal (never into standalone Inventory)
    menu.on_key_down("e", "game");
    for (int i = 0; i < 20; ++i) { canvas.begin_frame(vp); menu.update_and_draw(canvas, 0.02f); canvas.end_frame(); }
    CHECK(menu.is_open() && menu.active_tab() == giltui::MenuTab::Journal);
    menu.on_key_down("e", "game");
    for (int i = 0; i < 20; ++i) { canvas.begin_frame(vp); menu.update_and_draw(canvas, 0.02f); canvas.end_frame(); }
    CHECK(menu.is_open() && menu.active_tab() == giltui::MenuTab::Character);
    menu.set_tab_closes_menus(true);
    // Tab closes the pages; with that turned off it returns to the Tween Menu, and closes that when pressed again
    for (const giltui::MenuTab page : {giltui::MenuTab::Inventory, giltui::MenuTab::Character, giltui::MenuTab::Journal, giltui::MenuTab::Upgrades}) {
        menu.set_open_for_preview(page);
        menu.on_key_down("tab", "game");
        CHECK(!menu.is_open());
    }
    menu.set_tab_closes_menus(false);
    for (const giltui::MenuTab page : {giltui::MenuTab::Inventory, giltui::MenuTab::Journal, giltui::MenuTab::Upgrades, giltui::MenuTab::Character}) {
        menu.set_open_for_preview(page);
        menu.on_key_down("tab", "game");
        for (int i = 0; i < 20; ++i) { canvas.begin_frame(vp); menu.update_and_draw(canvas, 0.02f); canvas.end_frame(); }
        CHECK(menu.is_open() && menu.active_tab() == giltui::MenuTab::Tween);
    }
    menu.set_tab_closes_menus(true);
    menu.set_open_for_preview(giltui::MenuTab::Tween);
    for (int i = 0; i < 20; ++i) { canvas.begin_frame(vp); menu.update_and_draw(canvas, 0.02f); canvas.end_frame(); }
    CHECK(menu.is_open() && menu.active_tab() == giltui::MenuTab::Tween);
    menu.on_key_down("tab", "game");
    CHECK(!menu.is_open());
    menu.set_open_for_preview(giltui::MenuTab::Character);
    menu.on_key_down("l", "game");
    for (int i = 0; i < 20; ++i) { canvas.begin_frame(vp); menu.update_and_draw(canvas, 0.02f); canvas.end_frame(); }
    CHECK(menu.is_open() && menu.active_tab() == giltui::MenuTab::Journal);
    menu.on_key_down("l", "game");
    CHECK(!menu.is_open());

    // Verify B1: Aspect-ratio safety across 1920x1200 (16:10), 2560x1080 (21:9), 1280x1024 (5:4) & 1280x720 (min font >= 11px)
    struct AspectCase { int w; int h; const char* name; };
    const AspectCase aspects[] = {
        {1920, 1200, "1920x1200"},
        {2560, 1080, "2560x1080"},
        {1280, 1024, "1280x1024"},
        {1280, 720,  "1280x720"},
    };
    for (const auto& ac : aspects) {
        giltui::UiViewport avp;
        avp.update(ac.w, ac.h);
        for (int t = 0; t < 4; ++t) {
            menu.set_open_for_preview(static_cast<giltui::MenuTab>(t));
            canvas.begin_frame(avp);
            menu.update_and_draw(canvas, 0.016f);
            canvas.end_frame();
            check_all_elements_in_bounds(mock, ac.name);
            if (ac.h == 720) {
                for (const auto& kv : mock.elements) {
                    if (kv.second.kind == "text") CHECK(kv.second.size >= 11);
                }
                // Check footer left vitals don't collide with footer right prompts at 720p
                auto fxv = mock.elements.find("ms.ft.xv");
                auto fpr = mock.elements.find("ms.ft.pr");
                if (fxv != mock.elements.end() && fpr != mock.elements.end()) {
                    float pr_w = 0.0f, pr_h = 0.0f;
                    mock_hud_measure_text(nullptr, fpr->second.text.c_str(), fpr->second.size, fpr->second.face.c_str(), 400, 0, 0.0f, 1.0f, &pr_w, &pr_h);
                    CHECK(fxv->second.x + 0.04f < fpr->second.x - pr_w);
                }
                // Check Inventory stat ribbon columns don't overlap each other at 720p
                if (t == 0) {
                    auto l0 = mock.elements.find("ms.st.l0");
                    auto l1 = mock.elements.find("ms.st.l1");
                    if (l0 != mock.elements.end() && l1 != mock.elements.end()) {
                        float w0 = 0.0f, h0 = 0.0f, w1 = 0.0f, h1 = 0.0f;
                        mock_hud_measure_text(nullptr, l0->second.text.c_str(), l0->second.size, l0->second.face.c_str(), 700, 0, 0.0f, 1.0f, &w0, &h0);
                        mock_hud_measure_text(nullptr, l1->second.text.c_str(), l1->second.size, l1->second.face.c_str(), 700, 0, 0.0f, 1.0f, &w1, &h1);
                        CHECK(l0->second.x + w0 * 0.5f < l1->second.x - w1 * 0.5f);
                    }
                }
            }
        }
    }

    // Verify Soak includes Fortitude + 4 Disciplines never collide with FEATS
    {
        auto s2_p = std::make_unique<giltui::MenuSnapshot>(snap);
        auto& s2 = *s2_p;
        s2.disciplines[5] = 3; // Fortitude 3 (with Stamina 2 + Armor 3 => Soak 8)
        menu.apply_snapshot(s2);
        menu.set_open_for_preview(giltui::MenuTab::Character);
        canvas.begin_frame(vp);
        menu.update_and_draw(canvas, 0.016f);
        canvas.end_frame();
        auto soak_it = mock.elements.find("ms.ch.fv4");
        CHECK(soak_it != mock.elements.end() && soak_it->second.text == "8");
        auto fth_it = mock.elements.find("ms.ch.fth");
        auto d4_it  = mock.elements.find("ms.ch.d10"); // 4th discipline (Thaumaturgy)
        CHECK(fth_it != mock.elements.end() && d4_it != mock.elements.end());
        CHECK(fth_it->second.y > d4_it->second.y + d4_it->second.h);
        menu.apply_snapshot(snap);
    }

    // Tab 1 Inspect Modal preview (shows 2x icon fallback when 3D scene inactive)
    menu.set_open_for_preview(giltui::MenuTab::Inventory);
    menu.set_category(giltui::ItemCategory::All);
    menu.set_sort(giltui::SortColumn::Name, true);
    menu.set_selected_row(5); // Colt Anaconda
    menu.open_inspect_modal_for_preview();
    canvas.begin_frame(vp);
    menu.update_and_draw(canvas, 0.016f);
    canvas.end_frame();
    CHECK(mock.elements.count("ms.mod.ic") == 1);
    dump_elements_json(mock, "build/preview_menu_inspect.json");

    // Tab 3 Completed & Failed Wax Seal previews
    menu.set_open_for_preview(giltui::MenuTab::Journal);
    menu.set_journal_filter(giltui::JournalFilter::Completed);
    menu.set_selected_row(0);
    canvas.begin_frame(vp);
    menu.update_and_draw(canvas, 0.016f);
    canvas.end_frame();
    CHECK(mock.elements.count("ms.jc.sl") == 1);
    CHECK(mock.elements.count("ms.jh.ul") == 0);
    dump_elements_json(mock, "build/preview_menu_journal_completed.json");

    menu.set_journal_filter(giltui::JournalFilter::Failed);
    menu.set_selected_row(0);
    canvas.begin_frame(vp);
    menu.update_and_draw(canvas, 0.016f);
    canvas.end_frame();
    CHECK(mock.elements.count("ms.jc.sl") == 1);
    dump_elements_json(mock, "build/preview_menu_journal_failed.json");

    // Close cleans up 100% of elements AND resets hidden search filters
    menu.set_open_for_preview(giltui::MenuTab::Inventory);
    menu.set_search_query("katana");
    menu.close();
    CHECK(menu.inventory_search().empty());
    canvas.begin_frame(vp);
    menu.update_and_draw(canvas, 0.016f);
    canvas.end_frame();
    CHECK(canvas.active_element_count() == 0);
}

// The dialogue box: a conversation with skill replies, a pick, the NPC's answer (with the echo), the end.
void test_dialog_box_and_dump_previews() {
    MockHostState mock;
    BLSE_HostAPI host = make_mock_host(mock);
    giltui::UiCanvas canvas;
    canvas.attach(&host);
    giltui::UiViewport vp;
    vp.update(1920, 1080);
    giltui::DialogPanel box;

    auto frames = [&](giltui::DialogView& v, int n) {
        for (int i = 0; i < n; ++i) {
            canvas.begin_frame(vp);
            box.update_and_draw(canvas, v, 0.016f);
            canvas.end_frame();
        }
    };

    giltui::DialogView v;
    v.active = true;
    v.replies_shown = true;
    v.npc_text = "You've got a lot of nerve showing your face in here, fledgling. Half the Kindred in Santa Monica "
                 "already know what you did to the Sheriff's ghoul. Talk fast.";
    v.reply_count = 4;
    v.replies[0] = "I don't know what you're talking about.";
    v.replies[1] = "Relax. If I wanted trouble, you'd already be ash. Let's talk business instead.";
    v.reply_kind[1] = BLSE_DIALOG_REPLY_PERSUASION;
    v.reply_level[1] = 3;
    v.replies[2] = "You will tell me everything you know.";
    v.reply_kind[2] = BLSE_DIALOG_REPLY_DOMINATE;
    v.reply_level[2] = 2;
    v.replies[3] = "....";
    frames(v, 60);
    CHECK(box.visible());
    CHECK(mock.elements.count("dlg.box") == 1 && mock.elements.count("dlg.npc") == 1 && mock.elements.count("dlg.r3.t") == 1);
    CHECK(mock.elements.count("dlg.r1.tg") == 1 && mock.elements["dlg.r1.tg"].text == "PERSUASION");
    CHECK(mock.elements.count("dlg.r1.p2") == 1 && mock.elements.count("dlg.r1.p3") == 0);
    CHECK(mock.elements.count("dlg.r0.tg") == 0 && mock.elements.count("dlg.echo") == 0);
    CHECK(mock.elements["dlg.r3.t"].text == "\xE2\x80\xA6");
    // Shown over game screens (BLSE counts the conversation as one), and the replies are clickable.
    CHECK(mock.elements["dlg.npc"].in_menus && mock.elements["dlg.box"].in_menus && mock.elements["dlg.r0"].in_menus);
    CHECK(mock.elements["dlg.r0"].clickable && !mock.elements["dlg.box"].clickable);
    CHECK(box.wants_cursor());
    // Everything sits inside the screen, the replies below the NPC's line.
    CHECK(mock.elements["dlg.box"].y > 0.3f && mock.elements["dlg.box"].y + mock.elements["dlg.box"].h < 1.0f);
    CHECK(mock.elements["dlg.r0.t"].y > mock.elements["dlg.npc"].y);
    canvas.begin_frame(vp);
    box.update_and_draw(canvas, v, 0.016f);
    canvas.end_frame();
    CHECK(canvas.last_frame_updates() == 0); // settled
    CHECK(box.on_hud_click("dlg.r1") == 1 && box.on_hud_click("dlg.box") == -1 && box.on_hud_click("dlg.skip") == -1 &&
          box.on_hud_click("ms.act.1") == -1);
    box.on_hud_hover("dlg.r1");
    CHECK(box.hovered() == 1);
    frames(v, 2);
    dump_elements_json(mock, "build/preview_dialog.json");

    // The player picks reply 2: it stays lit while the others fade; clicking anywhere skips the NPC's line,
    // and cursor mode stays active so the pointer never re-centers mid-dialogue.
    box.on_hud_hover("");
    v.replies_shown = false;
    v.picked_shown = true;
    v.picked = 1;
    v.picked_text = v.replies[1];
    frames(v, 30);
    CHECK(box.wants_cursor());
    CHECK(mock.elements.count("dlg.skip") == 1 && mock.elements["dlg.skip"].clickable && mock.elements["dlg.box"].clickable);
    CHECK(box.on_hud_click("dlg.skip") == giltui::DialogPanel::kSkip &&
          box.on_hud_click("dlg.box") == giltui::DialogPanel::kSkip &&
          box.on_hud_click("") == giltui::DialogPanel::kSkip &&
          box.on_hud_click("dlg.r1") == -1);
    CHECK(mock.elements.count("dlg.r1.t") == 1 && mock.elements.count("dlg.r0.t") == 0);
    dump_elements_json(mock, "build/preview_dialog_pick.json");

    // NPC speaking with neither replies nor picked banner visible (Mode::None): cursor stays on and LMB skips.
    v.picked_shown = false;
    v.picked = -1;
    frames(v, 10);
    CHECK(box.wants_cursor());
    CHECK(mock.elements.count("dlg.skip") == 1 && mock.elements["dlg.skip"].clickable);
    CHECK(box.on_hud_click("dlg.skip") == giltui::DialogPanel::kSkip &&
          box.on_hud_click("dlg.box") == giltui::DialogPanel::kSkip &&
          box.on_hud_click("") == giltui::DialogPanel::kSkip);
    v.picked_shown = true;
    v.picked = 1;
    frames(v, 2);

    // The NPC answers: the pick is echoed above the answer; new replies come.
    v.npc_text = "Business. Right. Fine. There's a warehouse on the pier the Anarchs won't go near. Find out why, "
                 "and maybe I forget I ever saw you.";
    frames(v, 5);
    CHECK(box.echo() == v.replies[1]);
    v.picked_shown = false;
    v.picked = -1;
    v.replies_shown = true;
    v.reply_count = 3;
    v.replies[0] = "What's in it for me?";
    v.reply_kind[0] = BLSE_DIALOG_REPLY_NORMAL;
    v.reply_level[0] = 0;
    v.replies[1] = "Maybe you'd rather forget it right now.";
    v.reply_kind[1] = BLSE_DIALOG_REPLY_INTIMIDATION;
    v.reply_level[1] = 2;
    v.replies[2] = "I'll look into it. [Leave]";
    v.reply_kind[2] = BLSE_DIALOG_REPLY_NORMAL;
    v.reply_level[2] = 0;
    v.malkavian = true;
    frames(v, 60);
    CHECK(mock.elements.count("dlg.echo") == 1 && mock.elements.count("dlg.r3") == 0);
    CHECK(mock.elements["dlg.echo"].y < mock.elements["dlg.npc"].y);
    CHECK(mock.elements["dlg.r0.t"].flags & BLSE_FONT_ITALIC); // Malkavian replies (default stylized OFF -> italic)
    dump_elements_json(mock, "build/preview_dialog_answer.json");

    // The conversation ends: the box fades out and leaves nothing behind.
    v.active = false;
    frames(v, 30);
    CHECK(!box.visible() && canvas.active_element_count() == 0);

    // dialog_state -> view
    BLSE_DialogState st{};
    st.struct_size = sizeof(st);
    st.active = 1;
    st.reply_count = 9;
    std::snprintf(st.npc_text, sizeof(st.npc_text), "Hello.");
    std::snprintf(st.replies[0], sizeof(st.replies[0]), "Hi.");
    st.reply_kind[0] = BLSE_DIALOG_REPLY_SEDUCTION;
    const giltui::DialogView sv = giltui::dialog_view_from(st);
    CHECK(sv.active && sv.reply_count == 4 && sv.npc_text == "Hello." && sv.replies[0] == "Hi." &&
          sv.reply_kind[0] == BLSE_DIALOG_REPLY_SEDUCTION);
    CHECK(std::strcmp(giltui::dialog_kind_tag(BLSE_DIALOG_REPLY_DOMINATE), "DOMINATE") == 0 &&
          giltui::dialog_kind_tag(BLSE_DIALOG_REPLY_NORMAL)[0] == 0 && giltui::dialog_kind_tag(BLSE_DIALOG_REPLY_SKILL)[0] == 0);
}

void test_front_end_and_dump_previews() {
    // menu_panels records: path, class, visible, x, y, w, h, label, text, kind, image, command
    const std::string rec = std::string("BTN_LOADGAME\x1f" "CVMenuButton\x1f" "1\x1f" "10\x1f" "300\x1f" "200\x1f" "30\x1f" "\x1f" "Load Game\x1f" "button\x1f" "\x1f" "load\x1e") +
                            "BTN_NEWGAME\x1f" "CVMenuButton\x1f" "1\x1f" "10\x1f" "250\x1f" "200\x1f" "30\x1f" "\x1f" "New Game\x1f" "button\x1f" "\x1f" "new\x1e";
    const auto recs = giltui::parse_menu_panels(rec.data(), rec.size());
    CHECK(recs.size() == 2 && recs[0].path == "BTN_LOADGAME" && recs[0].cls == "CVMenuButton" && recs[0].visible &&
          recs[0].kind == "button" && recs[0].text == "Load Game" && recs[1].y == 250.0f);

    MockHostState mock;
    BLSE_HostAPI host = make_mock_host(mock);
    giltui::UiCanvas canvas;
    canvas.attach(&host);
    giltui::UiViewport vp;
    vp.update(1920, 1080);
    giltui::FrontEnd fe;
    auto frames = [&](const giltui::FrontView& v, int n) {
        for (int i = 0; i < n; ++i) {
            canvas.begin_frame(vp);
            fe.draw(canvas, v, 0.016f);
            canvas.end_frame();
        }
    };

    giltui::FrontView v;
    v.mode = giltui::FrontView::Mode::Menu;
    v.buttons = {{"BTN_NEWGAME", "New Game", 250}, {"BTN_LOADGAME", "Load Game", 300}, {"BTN_OPTIONS", "Options", 350},
                 {"BTN_QUIT", "Quit", 400}};
    frames(v, 60);
    CHECK(mock.elements.count("fe.b0") == 1 && mock.elements.count("fe.b3") == 1 && mock.elements.count("fe.b4") == 0);
    CHECK(mock.elements.count("fe.logo") == 1 && std::fabs((mock.elements["fe.logo"].x + mock.elements["fe.logo"].w * 0.5f) - 0.5f) < 0.01f);
    CHECK(mock.elements.count("fe.b0.t") == 1 && std::fabs(mock.elements["fe.b0.t"].x - 0.5f) < 0.01f);
    CHECK(mock.elements["fe.b0"].clickable && mock.elements["fe.b0"].in_menus);
    CHECK(mock.elements["fe.b1"].y > mock.elements["fe.b0"].y);
    CHECK(fe.on_hud_click("fe.b2") == 2 && fe.on_hud_click("dlg.r0") == -1);
    fe.on_hud_hover("fe.b1");
    frames(v, 20);
    dump_elements_json(mock, "build/preview_menu_main.json");
    CHECK(fe.on_key("DOWNARROW", 4) == -1 && fe.on_key("ENTER", 4) >= 0);

    // The Esc menu in a level.
    fe.on_hud_hover("");
    v.in_level = true;
    v.buttons = {{"BTN_CONTINUE", "Continue", 200}, {"BTN_SAVEGAME", "Save Game", 250}, {"BTN_LOADGAME", "Load Game", 300},
                 {"BTN_OPTIONS", "Options", 350}, {"BTN_MAINMENU", "Main Menu", 400}, {"BTN_QUIT", "Quit", 450}};
    frames(v, 60);
    CHECK(mock.elements.count("fe.b5") == 1);
    dump_elements_json(mock, "build/preview_menu_esc.json");

    // A game dialog (Options, Load) over the menu: GiltUI steps aside.
    v.dialog_over = true;
    frames(v, 40);
    CHECK(mock.elements.count("fe.b0") == 0);

    // Loading.
    v = giltui::FrontView{};
    v.mode = giltui::FrontView::Mode::Loading;
    v.tip = "Feeding on the innocent costs Humanity. Choose your vessels with care: rats, bagged blood and the guilty "
            "keep the Beast quiet without staining your soul.";
    v.progress = 64;
    frames(v, 90);
    CHECK(mock.elements.count("fe.tip") == 1 && mock.elements.count("fe.fill") == 1 && mock.elements.count("fe.b0") == 0);
    CHECK(mock.elements["fe.fill"].in_menus);
    dump_elements_json(mock, "build/preview_loading.json");

    v.mode = giltui::FrontView::Mode::None;
    frames(v, 40);
    CHECK(canvas.active_element_count() == 0);

    // ScreenTransition: In (frames 1..35) -> peak callback -> Hold -> Out (reverse frames 35..1) -> Idle.
    giltui::ScreenTransition tr;
    int peak_calls = 0;
    tr.start_in([&]() { ++peak_calls; }, 0.20f, 0.05f, 0.20f);
    bool saw_ink_in = false, saw_blk = false, saw_ink_out = false;
    for (int i = 0; i < 60 && tr.active(); ++i) {
        canvas.begin_frame(vp);
        tr.update_and_draw(canvas, 0.016f);
        canvas.end_frame();
        if (mock.elements.count("tr.ink")) {
            const auto& el = mock.elements["tr.ink"];
            CHECK(el.in_menus);
            if (tr.phase() == giltui::ScreenTransition::Phase::In) saw_ink_in = true;
            if (tr.phase() == giltui::ScreenTransition::Phase::Out) saw_ink_out = true;
        }
        if (mock.elements.count("tr.blk")) saw_blk = true;
    }
    CHECK(!tr.active());
    CHECK(peak_calls == 1);
    CHECK(saw_ink_in && saw_blk && saw_ink_out);

    // start_in_hold: creeps in, fires peak callback, holds full pitch black indefinitely until start_out().
    int hold_peaks = 0;
    tr.start_in_hold([&]() { ++hold_peaks; }, 0.16f, 10.0f, 0.20f);
    for (int i = 0; i < 40; ++i) {
        canvas.begin_frame(vp);
        tr.update_and_draw(canvas, 0.016f);
        canvas.end_frame();
    }
    CHECK(hold_peaks == 1);
    CHECK(tr.is_holding());
    CHECK(tr.coverage() >= 0.999f);
    CHECK(mock.elements.count("tr.blk") == 1);
    tr.start_out(0.04f, 0.16f);
    for (int i = 0; i < 40 && tr.active(); ++i) {
        canvas.begin_frame(vp);
        tr.update_and_draw(canvas, 0.016f);
        canvas.end_frame();
    }
    CHECK(!tr.active());

    // Pause menu with pause_blur enabled draws the full-screen corner vignette behind buttons.
    v = {};
    v.mode = giltui::FrontView::Mode::Menu;
    v.in_level = true;
    v.pause_blur = true;
    v.buttons = {{"Continue", "Continue", 100.0f}, {"Reload", "Reload", 140.0f}};
    frames(v, 30);
    CHECK(mock.elements.count("fe.pvig") == 1);
    // When a VGUI dialog (Options / Load / Save) sits over the pause menu, the HUD vignette must hide so it doesn't darken VGUI.
    v.dialog_over = true;
    frames(v, 4);
    CHECK(mock.elements.count("fe.pvig") == 0);
}

void test_creation_and_dump_previews() {
    CHECK(giltui::creation_pool_from_heading("Social(2)") == 2 && giltui::creation_pool_from_heading("Physical") == 0 &&
          giltui::creation_pool_from_heading("") == -1 && giltui::creation_pool_from_heading("Abilities(12)") == 12);
    CHECK(giltui::creation_clean_answer("1. Answer a series of questions?") == "Answer a series of questions");
    CHECK(giltui::creation_clean_answer("3. <<< SPOILERS >>> Replay as a hunter? <<< SPOILERS >>>") == "Replay as a hunter");

    MockHostState mock;
    BLSE_HostAPI host = make_mock_host(mock);
    giltui::UiCanvas canvas;
    canvas.attach(&host);
    giltui::UiViewport vp;
    vp.update(1920, 1080);
    giltui::CreationUI cc;
    auto frames = [&](const giltui::CreationView& v, int n) {
        for (int i = 0; i < n; ++i) {
            canvas.begin_frame(vp);
            cc.draw(canvas, v, 0.016f);
            canvas.end_frame();
        }
    };

    // The questionnaire: the origin, then a question.
    giltui::CreationView w;
    w.mode = giltui::CreationView::Mode::Wizard;
    w.step = "help_popup0";
    w.question = "A new game starts with creating a new character. Would you like to...";
    w.answers = {"1. Answer a series of questions about the type of vampire you would like to play and allow the game to create your character?",
                 "2. Go directly to the Character Sheet and set your character's clan, gender, history, Attributes, Abilities and Disciplines yourself?",
                 "3. <<< SPOILERS >>> Replay several Bloodlines levels as a human hunter from the Society of Leopold? <<< SPOILERS >>>"};
    frames(w, 60);
    CHECK(mock.elements.count("cc.a0") == 1 && mock.elements.count("cc.a2") == 1 && mock.elements["cc.a0"].clickable &&
          mock.elements["cc.a0"].in_menus && mock.elements.count("cc.stage") == 1);
    cc.on_hud_hover("cc.a1");
    frames(w, 20);
    dump_elements_json(mock, "build/preview_creation_origin.json");
    const giltui::CreationAction pick = cc.on_hud_click("cc.a1");
    CHECK(pick.kind == giltui::CreationAction::Kind::Answer && pick.value == 2);

    w.step = "trait_male_vs_female";
    w.question_number = 3;
    w.question = "You are standing at a crossroads late at night. A stranger offers you a ride, but something about his smile "
                 "is wrong. What do you do?";
    w.answers = {"1. Accept the ride: a little danger keeps life interesting.", "2. Refuse politely and keep walking.",
                 "3. Ask him what is wrong with his smile.", "4. Take his car."};
    cc.on_hud_hover("");
    frames(w, 60);
    CHECK(mock.elements.count("cc.a3") == 1 && mock.elements.count("cc.q.t") == 1);
    cc.on_hud_hover("cc.a0");
    frames(w, 20);
    dump_elements_json(mock, "build/preview_creation_question.json");

    // The sheet.
    giltui::CreationView v;
    v.mode = giltui::CreationView::Mode::Sheet;
    v.name = "Mara Vey";
    v.clan = "Toreador ";
    v.gender = "Female";
    v.history = "None";
    v.clans = {"Brujah ", "Gangrel ", "Malkavian ", "Nosferatu ", "Toreador ", "Tremere ", "Ventrue "};
    v.genders = {"Female", "Male"};
    v.histories = {"None", "Homosexual", "Teamster", "Degenerate Gambler", "Rehab Counselor", "Velvet Rope Doorman"};
    v.base_title = "Toreador ";
    v.base_text = "Toreador picture themselves as artistes and visionaries, and they value the high society mentality that the "
                  "Camarilla reinforces. Of all clans, the Toreador are the most connected to the mortal world, and their "
                  "Humanity is often the strongest. Clan Weakness: the Toreador are entranced by beauty.";
    v.disciplines = {"Auspex", "Celerity", "Presence"};
    v.pool_attr[0] = 3; v.pool_attr[1] = 0; v.pool_attr[2] = 2; v.pool_attr[3] = 1;
    v.pool_abil[0] = 6; v.pool_abil[1] = 3; v.pool_abil[2] = 1; v.pool_abil[3] = 2;
    v.pool_disc = 1;
    for (int i = 0; i < giltui::kCreationTraitCount; ++i) v.values[giltui::kCreationTraits[i].stat] = giltui::kCreationTraits[i].group < 3 ? 1 + (i % 3 == 0) : (i % 4 == 1);
    v.values["auspex"] = 1; v.values["celerity"] = 1; v.values["presence"] = 2;
    v.values_known = true;
    v.have_acc = true;
    frames(v, 60);
    CHECK(mock.elements.count("cc.st0") == 1 && mock.elements.count("cc.st3") == 1 && mock.elements.count("cc.cl4") == 1);
    CHECK(mock.elements.count("cc.cl4.b") == 1);  // Toreador is the chosen one
    dump_elements_json(mock, "build/preview_creation_clan.json");
    const giltui::CreationAction clan = cc.on_hud_click("cc.cl0");
    CHECK(clan.kind == giltui::CreationAction::Kind::Clan && clan.arg == "Brujah ");

    CHECK(cc.on_hud_click("cc.next").kind == giltui::CreationAction::Kind::Step && cc.step() == giltui::CreationUI::kIdentity);
    frames(v, 60);
    float nx, ny, nw, nh;
    cc.name_field_rect(nx, ny, nw, nh);
    CHECK(nw > 100.0f && mock.elements.count("cc.g0") == 1 && mock.elements.count("cc.h5") == 1);
    dump_elements_json(mock, "build/preview_creation_identity.json");

    cc.set_step(giltui::CreationUI::kTraits);
    frames(v, 60);
    cc.name_field_rect(nx, ny, nw, nh);
    CHECK(nw == 0.0f && mock.elements.count("cc.tc.strength.5") == 1 && mock.elements.count("cc.tc.presence.1") == 1);
    CHECK(mock.elements.count("cc.tp.strength") == 1 && mock.elements.count("cc.tm.strength") == 1);
    const giltui::CreationAction dot = cc.on_hud_click("cc.tc.charisma.3");
    CHECK(dot.kind == giltui::CreationAction::Kind::Dot && dot.arg == "charisma" && dot.value == 3);
    // Physical has no points left: + refuses; - takes one back (the current value); undo puts it back.
    CHECK(cc.on_hud_click("cc.tp.strength").kind == giltui::CreationAction::Kind::Denied);
    CHECK(cc.on_hud_click("cc.tm.dexterity").kind == giltui::CreationAction::Kind::Denied);  // at its base (1)
    const giltui::CreationAction sell = cc.on_hud_click("cc.tm.charisma");
    CHECK(sell.kind == giltui::CreationAction::Kind::Dot && sell.value == 2);
    v.values["charisma"] = 1;
    frames(v, 2);
    const giltui::CreationAction undo = cc.on_hud_click("cc.undo");
    CHECK(undo.kind == giltui::CreationAction::Kind::Dot && undo.arg == "charisma" && undo.value == 2);
    v.values["charisma"] = 2;
    // Keys: Q/E step, W/S/Tab move, D buys the trait in hand.
    CHECK(cc.on_key("e").kind == giltui::CreationAction::Kind::Step && cc.step() == giltui::CreationUI::kAppearance);
    CHECK(cc.on_key("q").kind == giltui::CreationAction::Kind::Step && cc.step() == giltui::CreationUI::kTraits);
    frames(v, 2);
    CHECK(cc.on_key("tab").kind == giltui::CreationAction::Kind::Info);
    const giltui::CreationAction kd = cc.on_key("d");
    CHECK(kd.kind == giltui::CreationAction::Kind::Dot || kd.kind == giltui::CreationAction::Kind::Denied);
    CHECK(giltui::creation_feat_value(giltui::feat_rule_of(nullptr, 0), v.values) == v.values["strength"] + v.values["brawl"]);
    CHECK(cc.on_hud_click("cc.tp.strength").kind == giltui::CreationAction::Kind::Denied);
    frames(v, 6);
    dump_elements_json(mock, "build/preview_creation_traits_deny.json");
    frames(v, 200);
    v.trait_title = "Charisma";
    v.trait_text = "Charisma is your ability to attract and please others through your personality. It is used when you want "
                   "to win people over to your side, and it helps in Persuasion.";
    const giltui::CreationAction info = cc.on_hud_hover("cc.tc.charisma.3");
    CHECK(info.kind == giltui::CreationAction::Kind::Info && info.arg == "charisma");
    frames(v, 4);
    cc.on_hud_hover("cc.tp.charisma");
    frames(v, 30);
    dump_elements_json(mock, "build/preview_creation_traits.json");

    cc.on_hud_hover("");
    cc.set_step(giltui::CreationUI::kBegin);
    frames(v, 60);
    CHECK(mock.elements.count("cc.m0") == 1 && mock.elements.count("cc.next") == 1 && !mock.elements["cc.next"].clickable);
    dump_elements_json(mock, "build/preview_creation_begin.json");
    CHECK(cc.on_hud_click("cc.m0").kind == giltui::CreationAction::Kind::Step && cc.step() == giltui::CreationUI::kTraits);

    // Advanced Character Creation's studio open: only the header.
    cc.set_step(giltui::CreationUI::kAppearance);
    v.acc_open = true;
    frames(v, 30);
    CHECK(mock.elements.count("cc.st3") == 1 && mock.elements.count("cc.fo") == 0);
    dump_elements_json(mock, "build/preview_creation_acc.json");
    v.acc_open = false;

    v.mode = giltui::CreationView::Mode::None;
    frames(v, 40);
    CHECK(canvas.active_element_count() == 0);
}

void test_mcm() {
    CHECK(giltui::mcm_humanize_key("bNoTracers") == "No Tracers");
    CHECK(giltui::mcm_humanize_key("pause_blur") == "Pause Blur");
    CHECK(giltui::mcm_humanize_key("bFixDoorsAtHighFPS") == "Fix Doors At High FPS");

    // Comment-preserving INI update
    const std::string ini =
        "; Header comment\r\n"
        "[General]\r\n"
        "enabled = 1 ; keep inline\r\n"
        "master_volume = 1.0\r\n"
        "\r\n"
        "[Spatial]\r\n"
        "; Reverb mode\r\n"
        "reverb_mode=hybrid\r\n";
    const std::string upd = giltui::mcm_update_ini_text(ini, "General", "enabled", "0");
    std::string read_back;
    CHECK(giltui::mcm_read_ini_value(upd, "General", "enabled", read_back) && read_back == "0");
    CHECK(upd.find("; keep inline") != std::string::npos);
    CHECK(upd.find("; Header comment") != std::string::npos);
    const std::string upd2 = giltui::mcm_update_ini_text(upd, "Spatial", "reverb_wet", "0.75");
    CHECK(giltui::mcm_read_ini_value(upd2, "Spatial", "reverb_wet", read_back) && read_back == "0.75");

    // Smart INI auto-parser (toggle, range slider, choice + live In-game command)
    const std::string auto_ini =
        "[Spatial]\n"
        "; Walls muffle sounds (1 = on, 0 = off). In-game: sa_occlusion 0 / 1\n"
        "occlusion=1\n"
        "; Loudness (0.0 to 2.0, default 0.55). In-game: sa_reverb 1 0.55\n"
        "reverb_wet=0.55\n"
        "; In-game: sa_reverb_mode hybrid / parametric\n"
        "reverb_mode=hybrid\n";
    giltui::McmMod auto_mod;
    auto_mod.id = "test_audio";
    auto_mod.name = "Test Audio";
    auto_mod.kind = "BLSE";
    CHECK(giltui::mcm_parse_ini_auto(auto_ini, auto_mod));
    CHECK(auto_mod.live);
    CHECK(auto_mod.pages.size() == 1 && auto_mod.pages[0].controls.size() == 4);
    CHECK(auto_mod.pages[0].controls[1].kind == giltui::McmKind::Toggle);
    CHECK(auto_mod.pages[0].controls[1].command == "sa_occlusion {value}");
    CHECK(auto_mod.pages[0].controls[2].kind == giltui::McmKind::Slider);
    CHECK(std::fabs(auto_mod.pages[0].controls[2].max_val - 2.0f) < 0.01f);
    CHECK(auto_mod.pages[0].controls[3].kind == giltui::McmKind::Choice);
    CHECK(auto_mod.pages[0].controls[3].choices.size() == 2);

    // Schema JSON parsing overlaid with live INI values
    const std::string schema =
        "{\"name\":\"Sample\",\"live\":true,\"pages\":[{\"name\":\"Main\",\"controls\":["
        "{\"type\":\"header\",\"label\":\"Core\",\"column\":0},"
        "{\"type\":\"toggle\",\"section\":\"General\",\"key\":\"enabled\",\"label\":\"Enable\",\"default\":\"1\"},"
        "{\"type\":\"slider\",\"section\":\"General\",\"key\":\"master_volume\",\"label\":\"Vol\",\"min\":0,\"max\":2,\"step\":0.1,\"default\":\"1.0\"}"
        "]}]}";
    giltui::McmMod smod;
    smod.id = "sample";
    smod.kind = "BLSE";
    CHECK(giltui::mcm_parse_schema_json(schema, upd, smod));
    CHECK(smod.pages.size() == 1 && smod.pages[0].controls.size() == 3);
    CHECK(smod.pages[0].controls[1].value == "0"); // read from updated INI

    // Interactive McmScreen UI flow (splash logo -> select mod -> toggle & slider -> Esc back -> Esc close)
    MockHostState mock;
    BLSE_HostAPI host = make_mock_host(mock);
    giltui::UiCanvas canvas;
    canvas.attach(&host);
    giltui::UiViewport vp;
    vp.update(1920, 1080);
    giltui::McmScreen mcm;
    int applied = 0;
    std::string last_val;
    mcm.set_apply_callback([&](const giltui::McmApplyEvent& ev) {
        ++applied;
        if (ev.control) last_val = ev.control->value;
    });
    mcm.open_with_mods({smod, auto_mod});
    auto step = [&](int n) {
        for (int i = 0; i < n; ++i) {
            canvas.begin_frame(vp);
            mcm.draw(canvas, 0.016f, 0.5f, 0.5f, false);
            canvas.end_frame();
        }
    };
    step(20);
    CHECK(mcm.is_open());
    CHECK(mock.elements.count("mcm.frm") == 1);
    CHECK(mock.elements["mcm.frm"].x > 0.0f && mock.elements["mcm.frm"].x < 0.2f &&
          mock.elements["mcm.frm"].y > 0.0f && mock.elements["mcm.frm"].y < 0.2f &&
          mock.elements["mcm.frm"].w > 0.5f && mock.elements["mcm.frm"].w <= 1.0f &&
          mock.elements["mcm.frm"].h > 0.5f && mock.elements["mcm.frm"].h <= 1.0f);
    CHECK(mock.elements.count("mcm.logo") == 1 && mock.elements.count("mcm.m0") == 1);
    CHECK(mcm.on_hud_click("mcm.m0", "MOUSE1", 0.2f, 0.2f));
    step(10);
    CHECK(mcm.selected_mod() == 0);
    CHECK(mock.elements.count("mcm.r1") == 1 && mock.elements.count("mcm.sp2") == 1);
    CHECK(mcm.on_hud_click("mcm.r1", "MOUSE1", 0.4f, 0.3f));
    CHECK(applied == 1 && last_val == "1");
    CHECK(mcm.on_hud_click("mcm.sp2", "MOUSE1", 0.5f, 0.35f));
    CHECK(applied == 2);
    CHECK(mcm.on_key("ESCAPE") && mcm.selected_mod() == -1 && mcm.is_open());
    CHECK(mcm.on_key("ESCAPE") && !mcm.is_open());

    // Python script auto-parser, live snippet generator, and override replay script
    const std::string py_src =
        "\"\"\"\nIGNORED_IN_DOC = 1\n\"\"\"\n"
        "VERSION = '1.0'\n"
        "# Enables lethal sunlight damage.\n"
        "ENABLE_SUNLIGHT = 1\n"
        "# Damage multiplier (0.5 to 3.0, default 1.5)\n"
        "DAMAGE_MULT = 1.5\n"
        "def foo():\n"
        "    LOCAL_IGNORED = 1\n";
    const std::string py_ovr = "[sunlight_mod]\nDAMAGE_MULT = 2.25\n";
    giltui::McmMod py_mod;
    py_mod.id = "sunlight_mod";
    py_mod.name = "Sunlight Mod";
    py_mod.kind = "PY";
    CHECK(giltui::mcm_parse_python_auto(py_src, "sunlight_mod", py_ovr, py_mod));
    CHECK(py_mod.live && py_mod.pages.size() == 1 && py_mod.pages[0].controls.size() == 3);
    CHECK(py_mod.pages[0].controls[1].key == "ENABLE_SUNLIGHT" && py_mod.pages[0].controls[1].kind == giltui::McmKind::Toggle);
    CHECK(py_mod.pages[0].controls[1].python_var == "sunlight_mod.ENABLE_SUNLIGHT");
    CHECK(py_mod.pages[0].controls[2].key == "DAMAGE_MULT" && py_mod.pages[0].controls[2].value == "2.25");

    const std::string sn_mod = giltui::mcm_build_python_var_snippet("sunlight_mod.DAMAGE_MULT", "2.25", giltui::McmKind::Slider, 2);
    CHECK(sn_mod.find("blsemod_sunlight_mod") != std::string::npos && sn_mod.find("2.25") != std::string::npos);
    const std::string sn_g = giltui::mcm_build_python_var_snippet("G.Patch_Plus", "1", giltui::McmKind::Toggle, 0);
    CHECK(sn_g.find("__main__.G['Patch_Plus'] = 1") != std::string::npos);
    const std::string batch = giltui::mcm_build_python_overrides_script(py_ovr);
    CHECK(batch.find("blsemod_sunlight_mod") != std::string::npos && batch.find("2.25") != std::string::npos);

    // Regression: UTF-8 BOM and high-precision floats (e.g. 0.005) preserved in Python overrides replay
    const std::string bom_ovr = "\xEF\xBB\xBF[sunlight_mod]\r\nFINE_STEP = 0.005\r\nOFFSET = 0.125\r\n";
    const std::string bom_batch = giltui::mcm_build_python_overrides_script(bom_ovr);
    CHECK(bom_batch.find("FINE_STEP") != std::string::npos && bom_batch.find("0.005") != std::string::npos);
    CHECK(bom_batch.find("OFFSET") != std::string::npos && bom_batch.find("0.125") != std::string::npos);

    // Regression: Python auto-parser ignores triple-quotes inside '#' comments and mismatched quotes inside docstrings
    const std::string py_tricky =
        "\"\"\"\n''' still inside double-quoted docstring\nIGNORED = 1\n\"\"\"\n"
        "# Note: avoid \"\"\" here\n"
        "ENABLE_FEATURE = 1\n"
        "SCALE_MULT = 1.25\n";
    giltui::McmMod py_tricky_mod;
    py_tricky_mod.id = "tricky";
    py_tricky_mod.kind = "PY";
    CHECK(giltui::mcm_parse_python_auto(py_tricky, "tricky", "", py_tricky_mod));
    CHECK(py_tricky_mod.pages.size() == 1 && py_tricky_mod.pages[0].controls.size() == 3);
    CHECK(py_tricky_mod.pages[0].controls[1].key == "ENABLE_FEATURE");
    CHECK(py_tricky_mod.pages[0].controls[2].key == "SCALE_MULT");

    // Regression: JSON \uXXXX escapes, inverted slider min/max, and non-positive step clamped safely
    const std::string tricky_schema =
        "{\"name\":\"Alpha\\u00b7Beta\",\"pages\":[{\"name\":\"Main\",\"controls\":["
        "{\"type\":\"slider\",\"section\":\"S\",\"key\":\"k\",\"label\":\"L\",\"min\":5,\"max\":1,\"step\":0,\"default\":\"3\"}"
        "]}]}";
    giltui::McmMod tmod;
    tmod.id = "tricky_json";
    CHECK(giltui::mcm_parse_schema_json(tricky_schema, "", tmod));
    CHECK(tmod.name == "Alpha\xC2\xB7" "Beta");
    CHECK(tmod.pages[0].controls[0].min_val == 1.0f && tmod.pages[0].controls[0].max_val == 5.0f);
    CHECK(tmod.pages[0].controls[0].step > 0.0f);

    // Regression: releasing mouse button after clicking a slider does not snap to drifted mouse_x
    {
        MockHostState m2;
        BLSE_HostAPI h2 = make_mock_host(m2);
        giltui::UiCanvas c2;
        c2.attach(&h2);
        giltui::McmScreen mcm2;
        std::string slider_val;
        mcm2.set_apply_callback([&](const giltui::McmApplyEvent& ev) {
            if (ev.control) slider_val = ev.control->value;
        });
        mcm2.open_with_mods({smod});
        c2.begin_frame(vp); mcm2.draw(c2, 0.016f, 0.5f, 0.5f, false); c2.end_frame();
        CHECK(mcm2.on_hud_click("mcm.m0", "MOUSE1", 0.2f, 0.2f));
        c2.begin_frame(vp); mcm2.draw(c2, 0.016f, 0.5f, 0.5f, false); c2.end_frame();
        // Click near right end of slider track in col 0 (kCol0X=498, kSliderTrackOff=415, kSliderTrackW=104 -> x~1005/1920=0.523)
        CHECK(mcm2.on_hud_click("mcm.sl2", "MOUSE1", 0.523f, 0.35f));
        const std::string clicked_val = slider_val;
        CHECK(std::atof(clicked_val.c_str()) > 1.5);
        // Next frame: mouse button already released, cursor drifted to 0.0f -> value must stay clicked_val.
        c2.begin_frame(vp); mcm2.draw(c2, 0.016f, 0.0f, 0.0f, false); c2.end_frame();
        CHECK(slider_val == clicked_val);
    }
}

void test_audit_regressions() {
    giltui::UiViewport vp;
    vp.update(1920, 1080);

    // 1. ScreenTransition::add_on_peak chains while closing and flush_and_reset runs pending callbacks
    {
        MockHostState mock;
        BLSE_HostAPI host = make_mock_host(mock);
        giltui::UiCanvas canvas;
        canvas.attach(&host);
        giltui::ScreenTransition tr;
        int c1 = 0, c2 = 0, c3 = 0;
        tr.start_in_hold([&]() { ++c1; }, 0.16f, 10.0f, 0.20f);
        CHECK(tr.is_closing());
        tr.add_on_peak([&]() { ++c2; });
        for (int i = 0; i < 20; ++i) {
            canvas.begin_frame(vp);
            tr.update_and_draw(canvas, 0.016f);
            canvas.end_frame();
        }
        CHECK(c1 == 1 && c2 == 1 && tr.is_holding());
        tr.add_on_peak([&]() { ++c3; }); // already holding -> fires immediately
        CHECK(c3 == 1);

        int flushed = 0;
        tr.start_in_hold([&]() { ++flushed; }, 0.30f, 10.0f, 0.20f);
        tr.flush_and_reset();
        CHECK(flushed == 1 && !tr.active());
    }

    // 2. UiCanvas::text clears wrap_w when an element switches from wrapped to unwrapped
    {
        MockHostState mock;
        BLSE_HostAPI host = make_mock_host(mock);
        giltui::UiCanvas canvas;
        canvas.attach(&host);
        canvas.begin_frame(vp);
        canvas.text("t.reuse", "Wrapped text", 0.5f, 0.5f, 0xFFFFFFFFu, 18, "GiltUI Text", 400, 0, 0, 0, 10, 0.35f, 1.2f);
        canvas.end_frame();
        CHECK(mock.elements["t.reuse"].wrap_w > 0.3f);
        canvas.begin_frame(vp);
        canvas.text("t.reuse", "Single line", 0.5f, 0.5f, 0xFFFFFFFFu, 18, "GiltUI Text", 400, 0, 0, 0, 10, 0.0f, 1.0f);
        canvas.end_frame();
        CHECK(mock.elements["t.reuse"].wrap_w == 0.0f);
    }

    // 3. HudScreen wrapped subtitles do not overlap, and reset() clears subtitles & weapon list
    {
        MockHostState mock;
        BLSE_HostAPI host = make_mock_host(mock);
        giltui::UiCanvas canvas;
        canvas.attach(&host);
        giltui::HudScreen hud;
        giltui::HudSnapshot snap{};
        snap.in_level = 1; snap.health = 100; snap.max_health = 100; snap.blood = 10; snap.max_blood = 10;
        giltui::SubtitleView sv{};
        sv.count = 2;
        std::snprintf(sv.lines[0].text, sizeof(sv.lines[0].text),
                      "NPC: This is a very long ambient subtitle line that must wrap onto multiple lines cleanly without overlapping the line beneath it in Santa Monica.");
        sv.lines[0].alpha = 1.0f;
        std::snprintf(sv.lines[1].text, sizeof(sv.lines[1].text), "NPC: Short second line.");
        sv.lines[1].alpha = 1.0f;
        hud.set_subtitles(sv);
        canvas.begin_frame(vp);
        hud.update_and_draw(canvas, snap, 0.016f);
        canvas.end_frame();
        CHECK(mock.elements.count("hud.sub0.t") == 1 && mock.elements.count("hud.sub1.t") == 1);
        const float dy = mock.elements["hud.sub1.t"].y - mock.elements["hud.sub0.t"].y;
        CHECK(dy > 38.0f / 1080.0f); // strictly more than single-line step (34px)

        hud.reset();
        canvas.begin_frame(vp);
        hud.update_and_draw(canvas, snap, 0.016f);
        canvas.end_frame();
        CHECK(mock.elements.count("hud.sub0.t") == 0);
    }

    // 4. MenuSuite '/' hotkey on Journal must not lock keyboard navigation
    {
        MockHostState mock;
        BLSE_HostAPI host = make_mock_host(mock);
        auto snap_p = std::make_unique<giltui::MenuSnapshot>();
        auto& snap = *snap_p;
        std::unordered_map<std::string, std::vector<int>> hist;
        auto menu_p = std::make_unique<giltui::MenuSuite>();
        auto& menu = *menu_p;
        menu.init(&host, nullptr, nullptr);
        populate_test_menu_data(menu.catalog(), snap, hist);
        menu.apply_snapshot(snap);
        menu.set_open_for_preview(giltui::MenuTab::Journal);
        menu.on_key_down("/", "menu");
        CHECK(!menu.is_search_focused());
        menu.on_key_down("q", "menu"); // must still respond (switch to Character tab)
        CHECK(menu.active_tab() == giltui::MenuTab::Character);
        menu.close();
    }

    // 5. clan_seal_path supports Inquisitor (Society of Leopold)
    CHECK(std::strstr(giltui::clan_seal_path("Inquisitor", false), "seal_leopold.png") != nullptr);
    CHECK(std::strstr(giltui::clan_seal_path("Inquisitor", true), "seal_leopold_broken.png") != nullptr);

    // 6. CreationUI clears undo stack on Clan change and flags UNNAMED consistently
    {
        MockHostState mock;
        BLSE_HostAPI host = make_mock_host(mock);
        giltui::UiCanvas canvas;
        canvas.attach(&host);
        giltui::CreationUI cc;
        giltui::CreationView v;
        v.mode = giltui::CreationView::Mode::Sheet;
        v.name = "UNNAMED";
        v.clan = "Toreador ";
        v.clans = {"Brujah ", "Toreador "};
        v.genders = {"Female", "Male"};
        v.histories = {"None", "Teamster"};
        v.disciplines = {"Auspex", "Celerity", "Presence"};
        v.pool_attr[0] = 3; v.pool_attr[2] = 2;
        v.values["charisma"] = 2;
        v.values_known = true;
        canvas.begin_frame(vp); cc.draw(canvas, v, 0.016f); canvas.end_frame();
        cc.set_step(giltui::CreationUI::kIdentity);
        for (int i = 0; i < 10; ++i) { canvas.begin_frame(vp); cc.draw(canvas, v, 0.05f); canvas.end_frame(); }
        CHECK(mock.elements.count("cc.i.req") == 1 && mock.elements.count("cc.st1.o") == 1);

        cc.set_step(giltui::CreationUI::kTraits);
        canvas.begin_frame(vp); cc.draw(canvas, v, 0.016f); canvas.end_frame();
        CHECK(cc.on_hud_click("cc.tm.charisma").kind == giltui::CreationAction::Kind::Dot);
        cc.set_step(giltui::CreationUI::kClan);
        canvas.begin_frame(vp); cc.draw(canvas, v, 0.016f); canvas.end_frame();
        CHECK(cc.on_hud_click("cc.cl0").kind == giltui::CreationAction::Kind::Clan);
        cc.set_step(giltui::CreationUI::kTraits);
        v.values["charisma"] = 1;
        canvas.begin_frame(vp); cc.draw(canvas, v, 0.016f); canvas.end_frame();
        CHECK(cc.on_hud_click("cc.undo").kind == giltui::CreationAction::Kind::None);
    }

    // 7. UiViewport::ui_scale scales HUD & clamps MenuFrame safely to avoid clipping
    {
        giltui::UiViewport svp;
        svp.update(1920, 1080);
        svp.ui_scale = 0.80f;
        CHECK(std::fabs(svp.scale() - 0.80f) < 0.001f);
        giltui::MenuFrame mf_small(svp);
        CHECK(std::fabs(mf_small.fit - 0.80f) < 0.001f);
        CHECK(std::fabs(mf_small.to_ref_x(mf_small.x(960.0f)) - 960.0f) < 0.01f);
        svp.ui_scale = 1.30f;
        CHECK(std::fabs(svp.scale() - 1.30f) < 0.001f);
        giltui::MenuFrame mf_large(svp);
        CHECK(std::fabs(mf_large.fit - 1.08f) < 0.001f);
    }

    // 8. Memory Expansion auto-parse omits [Split] port
    {
        giltui::McmMod mem;
        mem.id = "memory_expansion";
        mem.name = "Memory Expansion";
        const std::string ini =
            "[Split]\n"
            "enabled = 1\n"
            "port = 27115\n"
            "server_fps = 100\n";
        CHECK(giltui::mcm_parse_ini_auto(ini, mem));
        bool saw_port = false, saw_fps = false;
        for (const auto& p : mem.pages) {
            for (const auto& c : p.controls) {
                if (c.key == "port") saw_port = true;
                if (c.key == "server_fps") saw_fps = true;
            }
        }
        CHECK(!saw_port);
        CHECK(saw_fps);
    }

    // 9. GiltUI mcm.json removes "Enable GiltUI" and exposes "UI Scale"
    {
        std::string schema_txt;
        CHECK(giltui::mcm_read_text_file(L"mod\\giltui\\mcm.json", schema_txt));
        giltui::McmMod bm;
        bm.id = "giltui";
        CHECK(giltui::mcm_parse_schema_json(schema_txt, "[HUD]\nui_scale=1.10\n", bm));
        bool saw_enable = false, saw_scale = false;
        for (const auto& p : bm.pages) {
            for (const auto& c : p.controls) {
                if (c.section == "HUD" && c.key == "enabled") saw_enable = true;
                if (c.section == "HUD" && c.key == "ui_scale") {
                    saw_scale = true;
                    CHECK(c.kind == giltui::McmKind::Slider);
                    CHECK(c.value == "1.10");
                }
            }
        }
        CHECK(!saw_enable);
        CHECK(saw_scale);
    }

    // 10. HudScreen routes system notices ("Game Saved") to top-left while NPC subtitles stay bottom-center
    {
        MockHostState mock;
        BLSE_HostAPI host = make_mock_host(mock);
        giltui::UiCanvas canvas;
        canvas.attach(&host);
        giltui::HudScreen hud;
        giltui::HudSnapshot snap{};
        snap.in_level = 1; snap.health = 100; snap.max_health = 100; snap.blood = 10; snap.max_blood = 10;
        giltui::SubtitleView sv{};
        sv.count = 2;
        std::snprintf(sv.lines[0].text, sizeof(sv.lines[0].text), "Game Saved");
        sv.lines[0].alpha = 1.0f;
        std::snprintf(sv.lines[1].text, sizeof(sv.lines[1].text), "Jack: Welcome to Santa Monica.");
        sv.lines[1].alpha = 1.0f;
        hud.set_subtitles(sv);
        canvas.begin_frame(vp);
        hud.update_and_draw(canvas, snap, 0.016f);
        canvas.end_frame();
        CHECK(mock.elements.count("hud.sys0.t") == 1 && mock.elements["hud.sys0.t"].text == "Game Saved");
        CHECK(mock.elements["hud.sys0.t"].x < 0.10f && mock.elements["hud.sys0.t"].y < 0.10f);
        CHECK(mock.elements.count("hud.sub0.t") == 1 && mock.elements["hud.sub0.t"].y > 0.70f);
    }

    // 11. MenuWorld::gather_snapshot uses host.player_name and filters placeholder "unnamed"
    {
        MockHostState mock;
        mock.mock_player_name = "Julian Cross";
        BLSE_HostAPI host = make_mock_host(mock);
        giltui::MenuWorld world;
        world.init(&host, BLSE_SPLIT_NONE);
        giltui::MenuRequestMsg req{};
        req.op = static_cast<int32_t>(giltui::MenuOp::Snapshot);
        auto snap_p = std::make_unique<giltui::MenuSnapshot>();
        world.handle_request(req, *snap_p);
        CHECK(std::strcmp(snap_p->char_name, "Julian Cross") == 0);
        // Fresh world with placeholder "unnamed" falls back to "Fledgling"
        giltui::MenuWorld world2;
        mock.mock_player_name = "unnamed";
        world2.init(&host, BLSE_SPLIT_NONE);
        world2.handle_request(req, *snap_p);
        CHECK(std::strcmp(snap_p->char_name, "Fledgling") == 0);
    }

    // 12. MCM Hotkey interactive press-any-key capture & ESC cancel
    {
        const std::string hk_schema =
            "{\"name\":\"Sprint\",\"live\":true,\"pages\":[{\"name\":\"Sprint\",\"controls\":["
            "{\"type\":\"hotkey\",\"section\":\"Sprint\",\"key\":\"key\",\"label\":\"Sprint Key\",\"default\":\"ALT\"}"
            "]}]}";
        giltui::McmMod hkmod;
        hkmod.id = "sprint";
        hkmod.kind = "BLSE";
        CHECK(giltui::mcm_parse_schema_json(hk_schema, "[Sprint]\nkey=ALT\n", hkmod));
        CHECK(hkmod.pages[0].controls[0].kind == giltui::McmKind::Hotkey);
        CHECK(hkmod.pages[0].controls[0].value == "ALT");

        MockHostState mock;
        BLSE_HostAPI host = make_mock_host(mock);
        giltui::UiCanvas canvas;
        canvas.attach(&host);
        giltui::McmScreen mcm;
        std::string bound_val;
        mcm.set_apply_callback([&](const giltui::McmApplyEvent& ev) {
            if (ev.control) bound_val = ev.control->value;
        });
        mcm.open_with_mods({hkmod});
        canvas.begin_frame(vp); mcm.draw(canvas, 0.016f, 0.5f, 0.5f, false); canvas.end_frame();
        CHECK(mcm.on_hud_click("mcm.m0", "MOUSE1", 0.2f, 0.2f));
        canvas.begin_frame(vp); mcm.draw(canvas, 0.016f, 0.5f, 0.5f, false); canvas.end_frame();
        CHECK(mock.elements.count("mcm.hk0") == 1);
        CHECK(!mcm.is_capturing_hotkey());

        // Click hotkey pill -> opens capture modal; ESC cancels without closing mod
        CHECK(mcm.on_hud_click("mcm.hk0", "MOUSE1", 0.5f, 0.3f));
        CHECK(mcm.is_capturing_hotkey());
        canvas.begin_frame(vp); mcm.draw(canvas, 0.016f, 0.5f, 0.5f, false); canvas.end_frame();
        CHECK(mock.elements.count("mcm.cap.bg") == 1 && mock.elements.count("mcm.cap.pr") == 1);
        CHECK(mcm.on_key("ESCAPE") && !mcm.is_capturing_hotkey() && mcm.selected_mod() == 0);

        // Click row -> press "shift" -> binds "SHIFT" immediately
        CHECK(mcm.on_hud_click("mcm.r0", "MOUSE1", 0.4f, 0.3f));
        CHECK(mcm.is_capturing_hotkey());
        CHECK(mcm.on_key("shift") && !mcm.is_capturing_hotkey());
        CHECK(bound_val == "SHIFT");
    }

    // 12b. The MCM footer shows every description of GiltUI whole; one that needs more than two lines is cut
    {
        std::string schema;
        CHECK(giltui::mcm_read_text_file(L"mod\\giltui\\mcm.json", schema));
        giltui::McmMod gm;
        gm.name = "GiltUI";
        gm.id = "giltui";
        CHECK(giltui::mcm_parse_schema_json(schema, "", gm) && gm.pages.size() > 3);
        gm.pages[0].controls[1].description = std::string(150, 'w');
        for (int i = 0; i < 80; ++i) gm.pages[0].controls[1].description += " word";
        int checked = 0;
        for (size_t p = 0; p < gm.pages.size(); ++p) {
            giltui::McmMod one = gm; // the page under test comes first, so it is the one shown
            one.pages = {gm.pages[p]};
            MockHostState mock;
            BLSE_HostAPI host = make_mock_host(mock);
            giltui::UiCanvas canvas;
            canvas.attach(&host);
            giltui::McmScreen mcm;
            mcm.open_with_mods({one});
            canvas.begin_frame(vp); mcm.draw(canvas, 0.016f, 0.5f, 0.5f, false); canvas.end_frame();
            CHECK(mcm.on_hud_click("mcm.m0", "MOUSE1", 0.2f, 0.2f));
            if (!g_preview_lang.empty()) {
                mcm.on_hud_hover("mcm.r2");
                for (int i = 0; i < 10; ++i) { canvas.begin_frame(vp); mcm.draw(canvas, 0.016f, 0.5f, 0.5f, false); canvas.end_frame(); }
                dump_in_language(mock, "mcm_" + std::to_string(p));
            }
            for (size_t c = 0; c < one.pages[0].controls.size(); ++c) {
                const std::string& want = one.pages[0].controls[c].description;
                if (want.empty()) continue;
                mcm.on_hud_hover(("mcm.r" + std::to_string(c)).c_str());
                canvas.begin_frame(vp); mcm.draw(canvas, 0.016f, 0.5f, 0.5f, false); canvas.end_frame();
                CHECK(mock.elements.count("mcm.ft.d") == 1);
                const std::string& got = mock.elements["mcm.ft.d"].text;
                if (p == 0 && c == 1) CHECK(got.size() < want.size() && got.size() > 165 && got.substr(got.size() - 3) == "...");
                else CHECK(got == want);
                ++checked;
            }
        }
        CHECK(checked > 20);
    }

    // 13. CreationUI Name input box has no red bottom bar (cc.i.wg) when focused
    {
        MockHostState mock;
        BLSE_HostAPI host = make_mock_host(mock);
        giltui::UiCanvas canvas;
        canvas.attach(&host);
        giltui::CreationUI cc;
        giltui::CreationView v;
        v.mode = giltui::CreationView::Mode::Sheet;
        v.name = "Mara";
        v.name_focus = true;
        v.clan = "Gangrel ";
        v.clans = {"Gangrel "};
        v.genders = {"Female", "Male"};
        v.histories = {"None"};
        v.disciplines = {"Animalism", "Fortitude", "Protean"};
        v.values_known = true;
        canvas.begin_frame(vp); cc.draw(canvas, v, 0.016f); canvas.end_frame();
        cc.set_step(giltui::CreationUI::kIdentity);
        for (int i = 0; i < 6; ++i) { canvas.begin_frame(vp); cc.draw(canvas, v, 0.05f); canvas.end_frame(); }
        CHECK(mock.elements.count("cc.i.wb") == 1);
        CHECK(mock.elements.count("cc.i.wg") == 0);
    }

    // 14. MCM unifies engine_fixes_intro.ini into engine_fixes as "Quick Startup" and writes to each INI cleanly
    {
        namespace fs = std::filesystem;
        const std::wstring tmp_root = L"build\\tmp_mcm_ef\\";
        std::error_code ec;
        fs::remove_all(tmp_root, ec);
        fs::create_directories(tmp_root + L"blse\\mods\\engine_fixes", ec);
        const std::wstring ef_ini = tmp_root + L"blse\\mods\\engine_fixes\\engine_fixes.ini";
        const std::wstring intro_ini = tmp_root + L"engine_fixes_intro.ini";
        {
            std::ofstream f(ef_ini.c_str(), std::ios::binary);
            f << "[Fixes]\neye_target_interpolation=1\n[Startup]\nstartup_trace=1\n[Loading]\nloading_trace=1\n";
        }
        {
            std::ofstream f(intro_ini.c_str(), std::ios::binary);
            f << "[IntroFirst]\nenabled=1\nskip_videos=1\n";
        }
        auto mods = giltui::mcm_scan_loader_dir(tmp_root);
        CHECK(mods.size() == 1 && mods[0].id == "engine_fixes");
        int qs_idx = -1;
        for (int i = 0; i < static_cast<int>(mods[0].pages.size()); ++i) {
            if (mods[0].pages[static_cast<size_t>(i)].name == "Quick Startup") qs_idx = i;
        }
        CHECK(qs_idx == 2); // Fixes (0), Startup (1), Quick Startup (2), Loading (3)
        if (qs_idx >= 0) {
            MockHostState mock;
            BLSE_HostAPI host = make_mock_host(mock);
            giltui::UiCanvas canvas;
            canvas.attach(&host);
            giltui::McmScreen mcm;
            mcm.open_with_mods(mods);
            canvas.begin_frame(vp); mcm.draw(canvas, 0.016f, 0.5f, 0.5f, false); canvas.end_frame();
            CHECK(mcm.on_hud_click("mcm.m0", "MOUSE1", 0.2f, 0.2f));
            CHECK(mcm.on_hud_click("mcm.p2", "MOUSE1", 0.2f, 0.3f));
            // Toggle control 1 ("enabled" in Quick Startup) -> must write to engine_fixes_intro.ini
            CHECK(mcm.on_hud_click("mcm.r1", "MOUSE1", 0.4f, 0.3f));
            std::string intro_txt, val;
            CHECK(giltui::mcm_read_text_file(intro_ini, intro_txt));
            CHECK(giltui::mcm_read_ini_value(intro_txt, "IntroFirst", "enabled", val) && val == "0");
            // Verify per-page live badges: Fixes (page 0) is LIVE APPLY, Startup (page 1) and Quick Startup (page 2) are SAVES TO INI
            canvas.begin_frame(vp); mcm.draw(canvas, 0.016f, 0.5f, 0.5f, false); canvas.end_frame();
            CHECK(mock.elements.count("mcm.bdg.t") && mock.elements["mcm.bdg.t"].text == "SAVES TO INI");
            CHECK(mcm.on_hud_click("mcm.p0", "MOUSE1", 0.2f, 0.3f));
            canvas.begin_frame(vp); mcm.draw(canvas, 0.016f, 0.5f, 0.5f, false); canvas.end_frame();
            CHECK(mock.elements.count("mcm.bdg.t") && mock.elements["mcm.bdg.t"].text == "LIVE APPLY");
            CHECK(mcm.on_hud_click("mcm.p1", "MOUSE1", 0.2f, 0.3f));
            canvas.begin_frame(vp); mcm.draw(canvas, 0.016f, 0.5f, 0.5f, false); canvas.end_frame();
            CHECK(mock.elements.count("mcm.bdg.t") && mock.elements["mcm.bdg.t"].text == "SAVES TO INI");
        }
    }

    // 15. MCM tags BLSE · DLL / BLSE · PY / VTM and auto-detects live INI+Python scripts
    {
        namespace fs = std::filesystem;
        const std::wstring tmp_root = L"build\\tmp_mcm_kinds\\";
        std::error_code ec;
        fs::remove_all(tmp_root, ec);
        fs::create_directories(tmp_root + L"blse\\mods\\engine_fixes\\blse\\plugins", ec);
        fs::create_directories(tmp_root + L"blse\\mods\\py_mod\\blse\\scripts", ec);
        fs::create_directories(tmp_root + L"blse\\mods\\hybrid\\blse\\plugins", ec);
        fs::create_directories(tmp_root + L"blse\\mods\\hybrid\\blse\\scripts", ec);
        {
            std::ofstream f((tmp_root + L"blse\\mods\\engine_fixes\\blse\\plugins\\engine_fixes.dll").c_str(), std::ios::binary);
            f << "MZ";
        }
        {
            std::ofstream f((tmp_root + L"blse\\mods\\engine_fixes\\engine_fixes.ini").c_str(), std::ios::binary);
            f << "[Fixes]\neye_target_interpolation=1\n[Startup]\nstartup_trace=1\n";
        }
        {
            std::ofstream f((tmp_root + L"blse\\mods\\py_mod\\py_mod.ini").c_str(), std::ios::binary);
            f << "[hitmarkers]\nenabled=1\n[punch]\nknockback=0.5\n";
        }
        {
            std::ofstream f((tmp_root + L"blse\\mods\\py_mod\\blse\\scripts\\py_mod.py").c_str(), std::ios::binary);
            f << "import blse\ndef _on_mcm(t, d): pass\nblse.subscribe('mcm.changed', _on_mcm)\n";
        }
        {
            std::ofstream f((tmp_root + L"blse\\mods\\hybrid\\blse\\plugins\\hybrid.dll").c_str(), std::ios::binary);
            f << "MZ";
        }
        {
            std::ofstream f((tmp_root + L"blse\\mods\\hybrid\\blse\\scripts\\hybrid.py").c_str(), std::ios::binary);
            f << "def on_mcm_reload(): pass\n";
        }
        {
            std::ofstream f((tmp_root + L"blse\\mods\\hybrid\\hybrid.ini").c_str(), std::ios::binary);
            f << "[Main]\nflag=1\n";
        }
        {
            std::ofstream f((tmp_root + L"vtmb-tweaks.ini").c_str(), std::ios::binary);
            f << "[Tweaks]\nfoo=1\n";
        }
        auto mods = giltui::mcm_scan_loader_dir(tmp_root);
        auto find_mod = [&](const char* id) -> const giltui::McmMod* {
            for (const auto& m : mods) if (m.id == id) return &m;
            return nullptr;
        };
        const auto* ef = find_mod("engine_fixes");
        const auto* gp = find_mod("py_mod");
        const auto* hy = find_mod("hybrid");
        const auto* vtm = find_mod("vtmb-tweaks");
        CHECK(ef && ef->kind == "BLSE \xC2\xB7 DLL" && ef->live);
        CHECK(gp && gp->kind == "BLSE \xC2\xB7 PY" && gp->live);
        CHECK(hy && hy->kind == "BLSE \xC2\xB7 DLL/PY" && hy->live);
        CHECK(hy && hy->pages.size() == 1 && hy->pages[0].controls.size() >= 2 &&
              !hy->pages[0].controls[1].python_code.empty());
        CHECK(vtm && vtm->kind == "VTM" && !vtm->live);
    }

    // 16. Tween Menu (TAB), Character Sheet without Trait Editor button, and centered Journal right pane
    {
        MockHostState mock;
        BLSE_HostAPI host = make_mock_host(mock);
        giltui::UiCanvas canvas;
        canvas.attach(&host);
        auto menu_p = std::make_unique<giltui::MenuSuite>();
        auto& menu = *menu_p;
        int vanilla_char_opens = 0;
        menu.init(&host, nullptr, [&]() { ++vanilla_char_opens; });
        auto snap_p = std::make_unique<giltui::MenuSnapshot>();
        auto& snap = *snap_p;
        std::strncpy(snap.char_name, "Mara", sizeof(snap.char_name) - 1);
        std::strncpy(snap.clan_name, "Gangrel", sizeof(snap.clan_name) - 1);
        std::strncpy(snap.map_name, "sm_hub_1", sizeof(snap.map_name) - 1);
        snap.xp = 5;
        snap.blood = 8;
        snap.max_blood = 10;
        snap.health = 90;
        snap.max_health = 100;
        snap.quest_count = 1;
        std::strncpy(snap.quests[0].title, "Mercurio", sizeof(snap.quests[0].title) - 1);
        snap.quests[0].state = 1;
        menu.apply_snapshot(snap);

        // Character Sheet must NOT draw ms.ch.spend / OPEN TRAIT EDITOR anymore
        menu.set_open_for_preview(giltui::MenuTab::Character);
        canvas.begin_frame(vp); menu.update_and_draw(canvas, 0.016f); canvas.end_frame();
        CHECK(mock.elements.count("ms.ch.spend") == 0 && mock.elements.count("ms.ch.spt") == 0);
        CHECK(mock.elements.count("ms.ch.xp") == 1 && mock.elements.count("ms.ch.hl") == 1);

        // Journal right chronicle pane title & needle rule must be horizontally centered at ref cx = 1288 (1288/1920)
        menu.set_open_for_preview(giltui::MenuTab::Journal);
        canvas.begin_frame(vp); menu.update_and_draw(canvas, 0.016f); canvas.end_frame();
        CHECK(mock.elements.count("ms.jc.tt") == 1);
        CHECK(mock.elements["ms.jc.tt"].align == 1);
        CHECK(std::fabs(mock.elements["ms.jc.tt"].x - (1288.0f / 1920.0f)) < 0.01f);

        // Tween Menu draws all 4 directions with soft Gaussian shadow, no subtitles/orange glow/inner petal inlay
        menu.set_open_for_preview(giltui::MenuTab::Tween);
        menu.on_key_down("s", "game");
        canvas.begin_frame(vp); menu.update_and_draw(canvas, 0.016f); canvas.end_frame();
        CHECK(mock.elements.count("ms.tw.0") == 1 && mock.elements.count("ms.tw.1") == 1 &&
              mock.elements.count("ms.tw.2") == 1 && mock.elements.count("ms.tw.3") == 1);
        CHECK(mock.elements.count("ms.tw.core") == 1 && mock.elements.count("ms.tw.id") == 1);
        CHECK(mock.elements.count("ms.tw.sh") == 1 && mock.elements.count("ms.tw.sh0") == 0);
        CHECK(mock.elements.count("ms.tw.s0") == 0 && mock.elements.count("ms.tw.s1") == 0 &&
              mock.elements.count("ms.tw.s2") == 0 && mock.elements.count("ms.tw.s3") == 0);
        CHECK(mock.elements.count("ms.tw.gl2") == 0 && mock.elements.count("ms.tw.in2") == 0);

        // WASD highlight + E activation: Right -> Items (Inventory)
        menu.on_key_down("d", "game");
        CHECK(menu.tween_selected_dir() == 1);
        menu.on_key_down("e", "game");
        CHECK(menu.is_open() && menu.active_tab() == giltui::MenuTab::Inventory);

        menu.set_tab_closes_menus(true);
        // TAB closes the Inventory (also while its page is still fading in)
        menu.on_key_down("tab", "game");
        CHECK(!menu.is_open());

        // Tween Menu again; Left -> Character
        menu.set_open_for_preview(giltui::MenuTab::Tween);
        CHECK(menu.is_open() && menu.active_tab() == giltui::MenuTab::Tween);
        menu.on_hud_click("ms.tw.3", "MOUSE1", 0.35f, 0.50f);
        CHECK(menu.is_open() && menu.active_tab() == giltui::MenuTab::Character);

        // TAB closes the Character page; Tween Menu, Down -> Journal
        menu.on_key_down("tab", "game");
        CHECK(!menu.is_open());
        menu.set_open_for_preview(giltui::MenuTab::Tween);
        menu.on_hud_click("ms.tw.2", "MOUSE1", 0.50f, 0.72f);
        CHECK(menu.is_open() && menu.active_tab() == giltui::MenuTab::Journal);

        // TAB closes the Journal; Tween Menu, Up -> Upgrades (opens native GiltUI Upgrades tab)
        menu.on_key_down("tab", "game");
        CHECK(!menu.is_open());
        menu.set_open_for_preview(giltui::MenuTab::Tween);
        menu.on_key_down("w", "game");
        CHECK(menu.tween_selected_dir() == 0);
        menu.on_key_down("w", "game"); // second press activates immediately
        CHECK(menu.is_open() && menu.active_tab() == giltui::MenuTab::Upgrades && vanilla_char_opens == 0);
    }

    // Native GiltUI Upgrades menu: exact XP costs, staging, Nosferatu lock, live Feats, Apply & Reset, bounds
    {
        CHECK(giltui::stat_upgrade_cost(0, 0) == 1 && giltui::stat_upgrade_cost(0, 1) == 4 &&
              giltui::stat_upgrade_cost(0, 4) == 16 && giltui::stat_upgrade_cost(0, 5) == 0);
        CHECK(giltui::stat_upgrade_cost(1, 0) == 3 && giltui::stat_upgrade_cost(1, 1) == 3 &&
              giltui::stat_upgrade_cost(1, 2) == 6 && giltui::stat_upgrade_cost(1, 5) == 0);
        CHECK(giltui::stat_upgrade_cost(2, 0) == 10 && giltui::stat_upgrade_cost(2, 1) == 5 &&
              giltui::stat_upgrade_cost(2, 4) == 20 && giltui::stat_upgrade_cost(2, 5) == 0);
        CHECK(giltui::stat_upgrade_cost(3, 0) == 2 && giltui::stat_upgrade_cost(3, 7) == 14 &&
              giltui::stat_upgrade_cost(3, 9) == 18 && giltui::stat_upgrade_cost(3, 10) == 0);

        MockHostState mock;
        BLSE_HostAPI host = make_mock_host(mock);
        giltui::UiCanvas canvas;
        canvas.attach(&host);
        std::vector<giltui::MenuRequestMsg> dispatched;
        auto menu_p = std::make_unique<giltui::MenuSuite>();
        auto& menu = *menu_p;
        menu.init(&host, [&](const giltui::MenuRequestMsg& req) { dispatched.push_back(req); }, nullptr);

        auto snap_p = std::make_unique<giltui::MenuSnapshot>();
        auto& snap = *snap_p;
        std::strncpy(snap.char_name, "Nines", sizeof(snap.char_name) - 1);
        snap.clan_id = 5; // Nosferatu (Appearance locked at 0; clan discs Ani/Obf/Pot)
        std::strncpy(snap.clan_name, "Nosferatu", sizeof(snap.clan_name) - 1);
        snap.xp = 26;
        snap.humanity = 7;
        snap.attributes[0] = 1; // Strength 1 -> 2 costs 4 XP
        snap.abilities[0] = 0;  // Brawl 0 -> 1 costs 3 XP
        snap.disciplines[0] = 1;// Animalism 1 -> 2 costs 5 XP
        menu.apply_snapshot(snap);
        menu.set_open_for_preview(giltui::MenuTab::Upgrades);

        // Nosferatu Appearance (attr idx 5) cannot be upgraded
        CHECK(!menu.stage_upgrade(0, 5, +1));
        CHECK(menu.staged_xp_spent() == 0 && menu.remaining_xp() == 26);

        // Stage Strength +1 (4 XP), Brawl +1 (3 XP), Animalism +1 (5 XP), Humanity +1 (14 XP) = 26 XP total
        CHECK(menu.stage_upgrade(0, 0, +1));
        CHECK(menu.stage_upgrade(1, 0, +1));
        CHECK(menu.stage_upgrade(2, 0, +1));
        CHECK(menu.stage_upgrade(3, 0, +1));
        CHECK(menu.staged_xp_spent() == 26 && menu.remaining_xp() == 0);
        // Overspending must be rejected
        CHECK(!menu.stage_upgrade(0, 1, +1));

        // Render across 4 aspect ratios & verify bounds + element budget (< 400)
        const std::pair<int, int> res_list[4] = {{1920, 1080}, {1680, 1050}, {1024, 768}, {2560, 1080}};
        for (int r = 0; r < 4; ++r) {
            giltui::UiViewport rvp;
            rvp.update(res_list[r].first, res_list[r].second);
            canvas.begin_frame(rvp);
            menu.update_and_draw(canvas, 0.016f);
            canvas.end_frame();
            check_all_elements_in_bounds(mock, "upgrades");
            // The drawn - (and +) signs are exactly in the middle of their buttons, in whole pixels
            int signs = 0;
            for (const auto& [eid, el] : mock.elements) {
                if (mock.elements.count(eid + ".h") == 0) continue;
                const RecordedEl& bar = mock.elements[eid + ".h"];
                const auto px = [&](float v) { return static_cast<int>(v * static_cast<float>(res_list[r].first)); };
                const auto py = [&](float v) { return static_cast<int>(v * static_cast<float>(res_list[r].second)); };
                CHECK(px(bar.x) - px(el.x) == px(el.x + el.w) - px(bar.x + bar.w));
                CHECK(py(bar.y) - py(el.y) == py(el.y + el.h) - py(bar.y + bar.h));
                CHECK(px(el.x + el.w) - px(el.x) == py(el.y + el.h) - py(el.y)); // the button is square
                ++signs;
            }
            CHECK(signs > 0);
            CHECK(canvas.active_element_count() < 400);
        }
        CHECK(mock.elements.count("ms.up.apply") == 1 && mock.elements.count("ms.up.reset") == 1);
        CHECK(mock.elements.count("ms.up.fv0") == 1 && mock.elements["ms.up.fv0"].text.find("1") != std::string::npos &&
              mock.elements["ms.up.fv0"].text.find("3") != std::string::npos); // Unarmed 1 -> 3 live preview.

        // Undo & Reset refund staged XP
        CHECK(menu.stage_upgrade(3, 0, -1));
        CHECK(menu.staged_xp_spent() == 12 && menu.remaining_xp() == 14);
        menu.reset_staged_upgrades();
        CHECK(menu.staged_xp_spent() == 0 && menu.remaining_xp() == 26);

        // Stage Strength +2 (4 + 8 = 12 XP) & Humanity +1 (14 XP), then Apply
        CHECK(menu.stage_upgrade(0, 0, +1) && menu.stage_upgrade(0, 0, +1));
        CHECK(menu.stage_upgrade(3, 0, +1));
        CHECK(menu.staged_xp_spent() == 26);
        menu.apply_staged_upgrades();
        CHECK(menu.staged_xp_spent() == 0);
        CHECK(dispatched.size() == 2);
        CHECK(dispatched[0].op == static_cast<int32_t>(giltui::MenuOp::UpgradeStat) &&
              std::strcmp(dispatched[0].classname, "strength") == 0 && dispatched[0].count == 2);
        CHECK(dispatched[1].op == static_cast<int32_t>(giltui::MenuOp::UpgradeStat) &&
              std::strcmp(dispatched[1].classname, "humanity") == 0 && dispatched[1].count == 1);
    }

    // Gothic Tutorial Popups & Skyrim-style Quest Banner (2-stage Started -> Objective, Updated, Completed)
    {
        MockHostState mock;
        BLSE_HostAPI host = make_mock_host(mock);
        giltui::UiCanvas canvas;
        canvas.attach(&host);
        giltui::UiViewport qvp;
        qvp.update(1920, 1080);

        giltui::HudScreen hud;
        giltui::HudSnapshot hsnap;
        hsnap.in_level = 1;
        hsnap.health = 100; hsnap.max_health = 100;
        hsnap.blood = 10; hsnap.max_blood = 10;

        // 1. Tutorial popup must render even when suppressed_by_game == true (VTMB HideHud 1)
        giltui::TutorialPopupView tv;
        tv.active = true;
        tv.alpha = 1.0f;
        tv.title = "Blood Pool";
        tv.text = "This is your blood pool.\n\nBlood is the fuel for your vampiric powers.";
        tv.prompt = "left-click to continue";
        hud.set_tutorial_popup(tv);
        for (int f = 0; f < 10; ++f) {
            canvas.begin_frame(qvp);
            hud.update_and_draw(canvas, hsnap, 0.05f, false, true);
            canvas.end_frame();
        }
        CHECK(hud.tutorial_popup_visible());
        CHECK(mock.elements.count("hud.tut.bg") == 1 && mock.elements.count("hud.tut.tt") == 1 &&
              mock.elements.count("hud.tut.bd") == 1 && mock.elements.count("hud.tut.pr") == 1);
        check_all_elements_in_bounds(mock, "tutorial_popup");

        // Clear popup and let it fade out
        hud.set_tutorial_popup(giltui::TutorialPopupView{});
        for (int f = 0; f < 20; ++f) {
            canvas.begin_frame(qvp);
            hud.update_and_draw(canvas, hsnap, 0.05f, false, false);
            canvas.end_frame();
        }
        CHECK(!hud.tutorial_popup_visible());

        // 2. Skyrim-style 2-stage Quest Started banner: Stage 1 ("STARTED: ...") -> Stage 2 (objective) -> Done
        hud.push_quest_banner(giltui::QuestBannerKind::Started, "Surf's Up",
                              "Find Mercurio at his apartment on the beach in Santa Monica.");
        CHECK(hud.quest_banner_count() == 1);

        // Advance to t = 1.0s (Stage 1: headline shown, no body yet)
        for (int f = 0; f < 10; ++f) {
            canvas.begin_frame(qvp);
            hud.update_and_draw(canvas, hsnap, 0.1f, false, false);
            canvas.end_frame();
        }
        CHECK(mock.elements.count("hud.qb.hl") == 1);
        CHECK(mock.elements["hud.qb.hl"].text.find("S T A R T E D") != std::string::npos);
        CHECK(mock.elements.count("hud.qb.bd") == 0);

        // Advance to t = 4.6s (Stage 2: CURRENT OBJECTIVE + wrapped objective text)
        for (int f = 0; f < 36; ++f) {
            canvas.begin_frame(qvp);
            hud.update_and_draw(canvas, hsnap, 0.1f, false, false);
            canvas.end_frame();
        }
        CHECK(mock.elements.count("hud.qb.cp") == 1 && mock.elements.count("hud.qb.bd") == 1);
        CHECK(mock.elements["hud.qb.bd"].text.find("Find Mercurio") != std::string::npos);
        check_all_elements_in_bounds(mock, "quest_banner_stage2");

        // Advance past expiry -> banner clears from queue
        for (int f = 0; f < 60; ++f) {
            canvas.begin_frame(qvp);
            hud.update_and_draw(canvas, hsnap, 0.1f, false, false);
            canvas.end_frame();
        }
        CHECK(hud.quest_banner_count() == 0);

        // 3. Updated + Completed banners
        hud.push_quest_banner(giltui::QuestBannerKind::Updated, "Surf's Up", "Recover the astrolite from the beach house.");
        hud.push_quest_banner(giltui::QuestBannerKind::Completed, "Surf's Up", "", "+2 Experience  \xC2\xB7  $150");
        CHECK(hud.quest_banner_count() == 2);
        for (int f = 0; f < 10; ++f) {
            canvas.begin_frame(qvp);
            hud.update_and_draw(canvas, hsnap, 0.1f, false, false);
            canvas.end_frame();
        }
        CHECK(mock.elements.count("hud.qb.cp") == 1 && mock.elements["hud.qb.cp"].text.find("S U R F") != std::string::npos &&
              mock.elements["hud.qb.cp"].text.find("O B J E C T I V E") == std::string::npos);
        CHECK(mock.elements.count("hud.qb.bd") == 1 && mock.elements["hud.qb.bd"].text.find("astrolite") != std::string::npos);

        // 4. Short quest objectives: curated lookup, override priority, and smart fallback condenser
        giltui::MenuCatalog ocat;
        if (g_preview_lang.empty()) giltui::lang::load_texts("english", language_file("english"), "");
        CHECK(ocat.short_quest_objective("Strauss", 1, "Long riddle paragraph...") ==
              "Find Regent Strauss in Downtown Los Angeles");
        CHECK(ocat.short_quest_objective("ASTROLITE", 1, "") ==
              "Retrieve the Astrolite from the beach house");
        CHECK(ocat.short_quest_objective("Mitnick", 2, "") ==
              "Activate the Santa Monica hub at Megahurtz Computing");
        ocat.parse_quest_objectives(
            "# custom override\n"
            "Strauss | 1 | Visit the Tremere Chantry Downtown\n"
            "CustomModQuest | 1 | Steal the ledger from the pier\n");
        CHECK(ocat.short_quest_objective("Strauss", 1, "") == "Visit the Tremere Chantry Downtown");
        CHECK(ocat.short_quest_objective("CustomModQuest", 1, "") == "Steal the ledger from the pier");

        // Fallback condenser strips riddles/quotes & narrative framing into concise imperative <= 74 chars
        const std::string condensed = ocat.short_quest_objective(
            "UnknownModQuest", 9,
            "M. Strauss, the Tremere regent, has invited you to his home in downtown Los Angeles. "
            "You need to find him there once you have left Santa Monica. His invitation left a cryptic "
            "riddle which reads: \"Dark blood, our curse, a light this verse, come find me where burns the mystical sun.\"");
        CHECK(!condensed.empty() && condensed.size() <= 74);
        CHECK(condensed.find("Dark blood") == std::string::npos);
        CHECK(condensed.find("Find him there") != std::string::npos);
    }

    // SkyUI Barter / Shop screen (Buy/Sell switcher, money delta, actions, 4 aspect ratios)
    {
        MockHostState mock;
        BLSE_HostAPI api = make_mock_host(mock);
        giltui::UiCanvas canvas;
        canvas.attach(&api);

        giltui::MenuCatalog cat;
        auto barter_p = std::make_unique<giltui::BarterScreen>();
        auto& barter = *barter_p;
        int last_action = -1;
        int last_entity = -1;
        barter.init(&api, &cat, [&](int action, int entity_index) {
            last_action = action;
            last_entity = entity_index;
        });

        auto st_p = std::make_unique<BLSE_BarterState>();
        auto& st = *st_p;
        st.struct_size = sizeof(st);
        st.active = 1;
        st.mode = BLSE_BARTER_MODE_SHOP;
        st.target_entity = 12;
        st.player_money = 120;
        std::snprintf(st.merchant_name, sizeof(st.merchant_name), "Trip's Pawnshop");

        st.merchant_count = 3;
        std::snprintf(st.merchant_items[0].classname, sizeof(st.merchant_items[0].classname), "item_w_tire_iron");
        std::snprintf(st.merchant_items[0].name, sizeof(st.merchant_items[0].name), "Tire Iron");
        st.merchant_items[0].entity_index = 42;
        st.merchant_items[0].price = 25;
        st.merchant_items[0].count = 1;
        st.merchant_items[0].flags = BLSE_BARTER_ITEM_CAN_TRADE;

        std::snprintf(st.merchant_items[1].classname, sizeof(st.merchant_items[1].classname), "item_w_thirtyeight");
        std::snprintf(st.merchant_items[1].name, sizeof(st.merchant_items[1].name), ".38 Rounds");
        st.merchant_items[1].entity_index = 43;
        st.merchant_items[1].price = 12;
        st.merchant_items[1].count = 1;
        st.merchant_items[1].ammo_have = 18;
        st.merchant_items[1].max_count = 60;
        st.merchant_items[1].flags = BLSE_BARTER_ITEM_CAN_TRADE | BLSE_BARTER_ITEM_AMMO;

        std::snprintf(st.merchant_items[2].classname, sizeof(st.merchant_items[2].classname), "item_a_body_armor");
        std::snprintf(st.merchant_items[2].name, sizeof(st.merchant_items[2].name), "Body Armor");
        st.merchant_items[2].entity_index = 44;
        st.merchant_items[2].price = 250;
        st.merchant_items[2].count = 1;
        st.merchant_items[2].flags = 0; // unaffordable

        st.player_count = 2;
        std::snprintf(st.player_items[0].classname, sizeof(st.player_items[0].classname), "item_g_watch_fancy");
        std::snprintf(st.player_items[0].name, sizeof(st.player_items[0].name), "Fancy Watch");
        st.player_items[0].entity_index = 88;
        st.player_items[0].price = 65;
        st.player_items[0].count = 1;
        st.player_items[0].flags = BLSE_BARTER_ITEM_CAN_TRADE;

        std::snprintf(st.player_items[1].classname, sizeof(st.player_items[1].classname), "item_w_knife");
        std::snprintf(st.player_items[1].name, sizeof(st.player_items[1].name), "Knife");
        st.player_items[1].entity_index = 89;
        st.player_items[1].price = 15;
        st.player_items[1].count = 1;
        st.player_items[1].flags = BLSE_BARTER_ITEM_EQUIPPED;

        barter.set_preview_state(st, "Elena");
        CHECK(barter.is_active());
        CHECK(!barter.is_selling());
        CHECK(barter.filtered_count() == 3);

        const struct { int w; int h; const char* tag; } ratios[4] = {
            {1920, 1080, "barter_16x9"},
            {1680, 1050, "barter_16x10"},
            {1024,  768, "barter_4x3"},
            {2560, 1080, "barter_21x9"},
        };
        for (const auto& r : ratios) {
            giltui::UiViewport bvp;
            bvp.update(r.w, r.h);
            canvas.begin_frame(bvp);
            barter.update_and_draw(canvas, 0.016f);
            canvas.end_frame();
            check_all_elements_in_bounds(mock, r.tag);
            CHECK(mock.elements.size() < 400);
            if (r.h == 1080 && r.w == 1920) dump_in_language(mock, "barter_buy");
        }

        // Verify Buy tab labels, money, and live delta preview
        CHECK(mock.elements.count("br.s0.t") == 1 && mock.elements["br.s0.t"].text == "TRIP'S PAWNSHOP");
        CHECK(mock.elements.count("br.s1.t") == 1 && mock.elements["br.s1.t"].text == "ELENA");
        CHECK(mock.elements.count("br.ft.mn") == 1 && mock.elements["br.ft.mn"].text == "$120");
        CHECK(mock.elements.count("br.ft.dl") == 1 && mock.elements["br.ft.dl"].text == "(-$12)");

        // Press E -> Buy selected item (".38 Rounds" sorts first alphabetically, entity 43)
        barter.on_key_down("e", "menu");
        CHECK(last_action == 1 && last_entity == 43);

        // Click player side tab -> switch to Sell mode
        barter.on_hud_click("br.side.1", "mouse1", 0.3f, 0.88f);
        CHECK(barter.is_selling());
        CHECK(barter.filtered_count() == 2);

        giltui::UiViewport bvp;
        bvp.update(1920, 1080);
        canvas.begin_frame(bvp);
        barter.update_and_draw(canvas, 0.016f);
        canvas.end_frame();
        CHECK(mock.elements.count("br.ft.dl") == 1 && mock.elements["br.ft.dl"].text == "(+$65)");

        // Press E -> Sell selected item ("Fancy Watch", entity 88)
        barter.on_key_down("e", "menu");
        CHECK(last_action == 2 && last_entity == 88);

        // Press Escape -> Close barter action (0)
        barter.on_key_down("escape", "menu");
        CHECK(last_action == 0);

        // QuickLoot mode (Fallout 4 / Skyrim compact container card + Q Search/Store transfer mode)
        auto ql_p = std::make_unique<BLSE_BarterState>();
        auto& ql = *ql_p;
        ql.struct_size = sizeof(ql);
        ql.active = 1;
        ql.mode = BLSE_BARTER_MODE_LOOT;
        ql.target_entity = 77;
        ql.player_money = 120;
        std::snprintf(ql.merchant_name, sizeof(ql.merchant_name), "Safe");

        ql.merchant_count = 2;
        std::snprintf(ql.merchant_items[0].classname, sizeof(ql.merchant_items[0].classname), "item_g_watch_fancy");
        std::snprintf(ql.merchant_items[0].name, sizeof(ql.merchant_items[0].name), "Fancy Watch");
        ql.merchant_items[0].entity_index = 201;
        ql.merchant_items[0].price = 100;
        ql.merchant_items[0].count = 1;
        ql.merchant_items[0].flags = BLSE_BARTER_ITEM_CAN_TRADE;

        std::snprintf(ql.merchant_items[1].classname, sizeof(ql.merchant_items[1].classname), "item_g_bloodpack");
        std::snprintf(ql.merchant_items[1].name, sizeof(ql.merchant_items[1].name), "Blood Pack");
        ql.merchant_items[1].entity_index = 202;
        ql.merchant_items[1].price = 45;
        ql.merchant_items[1].count = 2;
        ql.merchant_items[1].flags = BLSE_BARTER_ITEM_CAN_TRADE | BLSE_BARTER_ITEM_STACKABLE;

        ql.player_count = 1;
        std::snprintf(ql.player_items[0].classname, sizeof(ql.player_items[0].classname), "item_g_astrolite");
        std::snprintf(ql.player_items[0].name, sizeof(ql.player_items[0].name), "Astrolite");
        ql.player_items[0].entity_index = 305;
        ql.player_items[0].price = 0;
        ql.player_items[0].count = 1;
        ql.player_items[0].flags = BLSE_BARTER_ITEM_CAN_TRADE;

        barter.set_preview_state(ql, "Elena");
        CHECK(barter.is_active() && barter.is_modal() && barter.is_quickloot());
        CHECK(barter.filtered_count() == 2);

        for (const auto& r : ratios) {
            giltui::UiViewport qvp;
            qvp.update(r.w, r.h);
            canvas.begin_frame(qvp);
            barter.update_and_draw(canvas, 0.016f);
            canvas.end_frame();
            check_all_elements_in_bounds(mock, r.tag);
            CHECK(mock.elements.size() < 200);
            if (r.h == 1080 && r.w == 1920) dump_in_language(mock, "quickloot");
        }
        CHECK(mock.elements.count("ql.ttl") == 1 && mock.elements["ql.ttl"].text == "Safe");
        CHECK(mock.elements.count("ql.rnm0") == 1 && mock.elements["ql.rnm0"].text == "Fancy Watch");

        // Press E in QuickLoot -> Take (action 3, entity 201 — highest value sorts first)
        last_action = -1; last_entity = -1;
        barter.on_key_down("e", "menu");
        CHECK(last_action == BLSE_BARTER_ACTION_TAKE && last_entity == 201);

        // Press Q in QuickLoot -> expands into full SkyUI Container Search/Store mode
        barter.on_key_down("q", "menu");
        CHECK(barter.is_loot_search_expanded() && !barter.is_quickloot());

        // Press Tab -> switch to Player side ("Store in Container"), press E -> Give (action 4, entity 305)
        barter.on_key_down("tab", "menu");
        CHECK(barter.is_selling());
        last_action = -1; last_entity = -1;
        barter.on_key_down("e", "menu");
        CHECK(last_action == BLSE_BARTER_ACTION_GIVE && last_entity == 305);

        // Seamless zero-blink Hover QuickLoot E quick-take flow with VTMB m_hMyWeapons slot shifting
        // (slots 0 & 1 -> take slot 0 -> server shifts remaining item to slot 0 -> MUST NOT drop extra or hide)
        barter.force_close();
        auto hql_p = std::make_unique<BLSE_BarterState>(ql);
        auto& hql = *hql_p;
        hql.mode = BLSE_BARTER_MODE_HOVER_LOOT;
        hql.player_count = 0;
        hql.merchant_items[0].entity_index = 0;
        hql.merchant_items[1].entity_index = 1;
        barter.sync_state(hql);
        CHECK(barter.is_active() && !barter.is_modal() && barter.is_quickloot());
        CHECK(barter.filtered_count() == 2);

        barter.on_key_down("e", "play");
        // Hold must be armed immediately on E press so a transient NONE frame before showloot never blinks QuickLoot
        CHECK(barter.in_quick_take_hold());
        last_action = -1; last_entity = -1;
        auto open_ql_p = std::make_unique<BLSE_BarterState>(hql);
        auto& open_ql = *open_ql_p;
        open_ql.mode = BLSE_BARTER_MODE_LOOT;
        barter.sync_state(open_ql);
        CHECK(last_action == BLSE_BARTER_ACTION_TAKE && last_entity == 0);
        CHECK(barter.in_quick_take_hold());

        // Before server confirms item removal, dt=0.07f MUST NOT close VBarterUI prematurely (avoids split-mode race)
        last_action = -1;
        canvas.begin_frame(bvp);
        barter.update_and_draw(canvas, 0.07f);
        canvas.end_frame();
        CHECK(last_action == -1);

        // Server removes slot 0 and shifts remaining Blood Pack from slot 1 -> slot 0
        auto after_take_p = std::make_unique<BLSE_BarterState>(open_ql);
        auto& after_take = *after_take_p;
        after_take.merchant_count = 1;
        after_take.merchant_items[0] = ql.merchant_items[1];
        after_take.merchant_items[0].entity_index = 0; // shifted to slot 0.
        barter.sync_state(after_take);
        CHECK(barter.is_active() && barter.filtered_count() == 1);

        // Auto-close fires on dt=0.07f, yet QuickLoot MUST still draw on this frame (zero blank frame)
        last_action = -1;
        canvas.begin_frame(bvp);
        barter.update_and_draw(canvas, 0.07f);
        canvas.end_frame();
        CHECK(last_action == BLSE_BARTER_ACTION_CLOSE);
        CHECK(mock.elements.count("ql.ttl") == 1 && mock.elements.count("ql.rnm0") == 1);
        CHECK(mock.elements["ql.rnm0"].text == "Blood Pack (2)");
        // QuickLoot polish: ornate brass corners present, no double ql.top line, no flickering [Esc] Close during silent hover take
        CHECK(mock.elements.count("ql.frm.tl") == 1 && mock.elements.count("ql.frm.br") == 1);
        CHECK(mock.elements.count("ql.top") == 0);
        CHECK(mock.elements.count("ql.k4.k") == 0);

        // Transient NONE frames right after VBarterUI::Hide MUST NOT blink QuickLoot off
        auto empty_ql_p = std::make_unique<BLSE_BarterState>();
        auto& empty_ql = *empty_ql_p;
        empty_ql.struct_size = sizeof(empty_ql);
        for (int f = 0; f < 2; ++f) {
            barter.sync_state(empty_ql);
            CHECK(barter.is_active() && !barter.is_modal() && barter.is_quickloot());
            canvas.begin_frame(bvp);
            barter.update_and_draw(canvas, 0.016f);
            canvas.end_frame();
            CHECK(mock.elements.count("ql.ttl") == 1 && mock.elements["ql.rnm0"].text == "Blood Pack (2)");
        }

        // Real HOVER_LOOT resumes with the shifted slot 0 item: MUST stay visible (no premature hide)
        auto resumed_p = std::make_unique<BLSE_BarterState>(after_take);
        auto& resumed = *resumed_p;
        resumed.mode = BLSE_BARTER_MODE_HOVER_LOOT;
        barter.sync_state(resumed);
        CHECK(barter.is_active() && barter.filtered_count() == 1);
        canvas.begin_frame(bvp);
        barter.update_and_draw(canvas, 0.016f);
        canvas.end_frame();
        CHECK(mock.elements.count("ql.ttl") == 1 && mock.elements["ql.rnm0"].text == "Blood Pack (2)");

        // Stacked ammo in QuickLoot: shows total rounds & blocks taking when FULL
        auto ammo_ql_p = std::make_unique<BLSE_BarterState>();
        auto& ammo_ql = *ammo_ql_p;
        ammo_ql.struct_size = sizeof(ammo_ql);
        ammo_ql.active = 1;
        ammo_ql.mode = BLSE_BARTER_MODE_LOOT;
        ammo_ql.target_entity = 88;
        std::snprintf(ammo_ql.merchant_name, sizeof(ammo_ql.merchant_name), "Box");
        ammo_ql.merchant_count = 1;
        std::snprintf(ammo_ql.merchant_items[0].classname, sizeof(ammo_ql.merchant_items[0].classname), "item_w_thirtyeight");
        std::snprintf(ammo_ql.merchant_items[0].name, sizeof(ammo_ql.merchant_items[0].name), ".38 Caliber Rounds");
        ammo_ql.merchant_items[0].entity_index = 0;
        ammo_ql.merchant_items[0].price = 5;
        ammo_ql.merchant_items[0].count = 24;
        ammo_ql.merchant_items[0].max_count = 30;
        ammo_ql.merchant_items[0].ammo_have = 30;
        ammo_ql.merchant_items[0].flags = BLSE_BARTER_ITEM_AMMO | BLSE_BARTER_ITEM_FULL; // full -> no CAN_TRADE
        barter.set_preview_state(ammo_ql, "Elena");
        canvas.begin_frame(bvp);
        barter.update_and_draw(canvas, 0.016f);
        canvas.end_frame();
        CHECK(mock.elements.count("ql.rnm0") == 1 && mock.elements["ql.rnm0"].text == ".38 Caliber Rounds (24)");
        CHECK(mock.elements.count("ql.rvl0") == 1 && mock.elements["ql.rvl0"].text == "FULL");
        last_action = -1;
        barter.on_key_down("e", "menu");
        CHECK(last_action == -1); // full ammo must NOT fire vbarter take

        // Barter ammo EFFECT column shows em-dash (not carried ammo count) while detail card keeps CARRIED
        auto ammo_shop_p = std::make_unique<BLSE_BarterState>(ammo_ql);
        auto& ammo_shop = *ammo_shop_p;
        ammo_shop.mode = BLSE_BARTER_MODE_SHOP;
        ammo_shop.player_money = 50;
        ammo_shop.merchant_items[0].ammo_have = 12;
        ammo_shop.merchant_items[0].max_count = 30;
        ammo_shop.merchant_items[0].flags = BLSE_BARTER_ITEM_AMMO | BLSE_BARTER_ITEM_CAN_TRADE;
        barter.set_preview_state(ammo_shop, "Elena");
        canvas.begin_frame(bvp);
        barter.update_and_draw(canvas, 0.016f);
        canvas.end_frame();
        CHECK(mock.elements.count("br.ref0") == 1 && mock.elements["br.ref0"].text == "\xE2\x80\x94");
    }

    // NPC hover name cleaning, Presence dialogue tag, interactable crosshair ring,
    // top-center Feeding Bar, and clean Objective Updated banner (quest name only).
    {
        char nbuf[64] = {};
        giltui::clean_npc_target_name("Tutorial_Security_Guard", nbuf, sizeof(nbuf));
        CHECK(std::string(nbuf) == "Security Guard");
        giltui::clean_npc_target_name("SMblueblood_1", nbuf, sizeof(nbuf));
        CHECK(std::string(nbuf) == "Blue Blood");
        giltui::clean_npc_target_name("DT_cop_m_02", nbuf, sizeof(nbuf));
        CHECK(std::string(nbuf) == "Cop");
        giltui::clean_npc_target_name("Jack_tutorial", nbuf, sizeof(nbuf));
        CHECK(std::string(nbuf) == "Jack");
        giltui::clean_npc_target_name("Prince_LaCroix", nbuf, sizeof(nbuf));
        CHECK(std::string(nbuf) == "Prince LaCroix");
        giltui::clean_npc_target_name("Smiley", nbuf, sizeof(nbuf));
        CHECK(std::string(nbuf) == "Smiley");
        giltui::clean_npc_target_name("Damsel", nbuf, sizeof(nbuf));
        CHECK(std::string(nbuf) == "Damsel");

        CHECK(std::string(giltui::dialog_kind_tag(BLSE_DIALOG_REPLY_PRESENCE)) == "PRESENCE");
        CHECK(giltui::dialog_kind_color(BLSE_DIALOG_REPLY_PRESENCE) != giltui::dialog_kind_color(BLSE_DIALOG_REPLY_DEMENTATION));

        MockHostState mock;
        BLSE_HostAPI host = make_mock_host(mock);
        giltui::UiCanvas canvas;
        canvas.attach(&host);
        giltui::UiViewport hvp;
        hvp.update(1920, 1080);

        giltui::HudScreen hud;
        hud.reset();
        giltui::HudSnapshot snap{};
        snap.in_level = 1;
        snap.health = 100; snap.max_health = 100;
        snap.blood = 8; snap.max_blood = 10;

        hud.set_interactable(true);
        giltui::FeedingBarView fv;
        fv.active = true; fv.is_feeding = true; fv.ratio = 0.65f; fv.blood = 6; fv.max_blood = 10;
        hud.set_feeding_state(fv);
        hud.push_quest_banner(giltui::QuestBannerKind::Updated, "Jyhad For Beginners", "Head downstairs");

        for (int i = 0; i < 30; ++i) {
            canvas.begin_frame(hvp);
            hud.update_and_draw(canvas, snap, 0.016f, false, false);
            canvas.end_frame();
        }
        CHECK(hud.interact_ring_alpha() > 0.8f && mock.elements.count("hud.xh.rg") == 1);
        CHECK(hud.feeding_alpha() > 0.8f && mock.elements.count("hud.fd.hs") == 1 &&
              mock.elements.count("hud.fd.tb") == 1 && mock.elements.count("hud.fd.fl") == 1 &&
              mock.elements.count("hud.fd.lc") == 1);
        CHECK(mock.elements.count("hud.fd.cp") == 0 && mock.elements.count("hud.fd.cs") == 0); // no "FEEDING" caption

        // Curated item description override replaces vanilla prose cleanly
        {
            giltui::MenuCatalog ov_cat;
            if (g_preview_lang.empty()) giltui::lang::load_texts("english", "Items\n{\n\t\"item_a_lt_cloth\" \"Everyday streetwear cut for the night.\"\n}\n", "");
            ov_cat.refresh_texts();
            const auto& lt = ov_cat.item_meta("item_a_lt_cloth");
            CHECK(lt.description == "Everyday streetwear cut for the night.");
            if (g_preview_lang.empty()) giltui::lang::load_texts("english", language_file("english"), "");
        }
        CHECK(mock.elements.count("hud.qb.cp") == 1);
        CHECK(mock.elements["hud.qb.cp"].text.find("OBJECTIVE") == std::string::npos);
        CHECK(mock.elements["hud.qb.cp"].text.find("J Y H A D") != std::string::npos);

        // Aiming down iron sights hides both crosshair dot and interactable ring cleanly, then restores on release
        hud.set_aiming_sights(true);
        for (int i = 0; i < 30; ++i) {
            canvas.begin_frame(hvp);
            hud.update_and_draw(canvas, snap, 0.016f, false, false);
            canvas.end_frame();
        }
        CHECK(hud.crosshair_alpha() < 0.02f && mock.elements.count("hud.xh") == 0 && mock.elements.count("hud.xh.rg") == 0);
        hud.set_aiming_sights(false);
        for (int i = 0; i < 30; ++i) {
            canvas.begin_frame(hvp);
            hud.update_and_draw(canvas, snap, 0.016f, false, false);
            canvas.end_frame();
        }
        CHECK(hud.crosshair_alpha() > 0.9f && mock.elements.count("hud.xh") == 1 && mock.elements.count("hud.xh.rg") == 1);

        // Humanity Lost suppresses right-corner text toast and plays cylindrical slot-wheel roll-up / hold / roll-down
        giltui::HudToastMsg hl_msg{};
        hl_msg.kind = static_cast<int32_t>(giltui::ToastKind::Humanity);
        std::snprintf(hl_msg.title, sizeof(hl_msg.title), "Humanity Lost");
        std::snprintf(hl_msg.detail, sizeof(hl_msg.detail), "Level 6");
        hud.push_toast(hl_msg);
        CHECK(hud.toast_count() == 0);
        CHECK(hud.humanity_lost_active());

        // Frame 1 (even with large dt=0.08s hitch!) starts cleanly at t=0: receding cylindrical slices ABOVE center, no brass slab
        canvas.begin_frame(hvp);
        hud.update_and_draw(canvas, snap, 0.08f, false, false);
        canvas.end_frame();
        CHECK(hud.humanity_lost_age() == 0.0f);
        CHECK(mock.elements.count("hud.hl.s5") == 1 && mock.elements.count("hud.hl.s11") == 1);
        CHECK(mock.elements.count("hud.hl.ed") == 0 && mock.elements.count("hud.hl.hz") == 1);
        CHECK(mock.elements["hud.hl.s5"].w < mock.elements["hud.hl.s11"].w); // top curves further back over the cylinder
        const float hl_enter_y = mock.elements["hud.hl.s5"].y;
        const float hl_enter_w = mock.elements["hud.hl.s11"].w;

        // Advance to landing overshoot (~0.231s, 7 steps) then spring rebound (~0.363s, +4 steps) then steady hold (~1.05s, +21 steps)
        for (int i = 0; i < 7; ++i) {
            canvas.begin_frame(hvp);
            hud.update_and_draw(canvas, snap, 0.033f, false, false);
            canvas.end_frame();
        }
        CHECK(mock.elements.count("hud.hl.s0") == 1 && mock.elements.count("hud.hl.s11") == 1);
        const float hl_overshoot_y = mock.elements["hud.hl.s0"].y;
        const float hl_overshoot_span = (mock.elements["hud.hl.s11"].y + mock.elements["hud.hl.s11"].h) - mock.elements["hud.hl.s0"].y;

        for (int i = 0; i < 4; ++i) {
            canvas.begin_frame(hvp);
            hud.update_and_draw(canvas, snap, 0.033f, false, false);
            canvas.end_frame();
        }
        CHECK(mock.elements.count("hud.hl.s0") == 1);
        const float hl_rebound_y = mock.elements["hud.hl.s0"].y;

        for (int i = 0; i < 21; ++i) {
            canvas.begin_frame(hvp);
            hud.update_and_draw(canvas, snap, 0.033f, false, false);
            canvas.end_frame();
        }
        CHECK(mock.elements.count("hud.hl.ic") == 1 && mock.elements.count("hud.hl.s5") == 0 && mock.elements.count("hud.hl.hz") == 0);
        const float hl_hold_x = mock.elements["hud.hl.ic"].x;
        const float hl_hold_y = mock.elements["hud.hl.ic"].y;
        const float hl_hold_w = mock.elements["hud.hl.ic"].w;
        const float hl_hold_h = mock.elements["hud.hl.ic"].h;
        CHECK(hl_hold_x > 0.92f && hl_hold_y > 0.35f && hl_hold_y < 0.55f);
        CHECK(hl_hold_h < 0.032f);
        CHECK(hl_enter_y < hl_hold_y);             // rolled DOWN from above center (top of wheel)
        CHECK(hl_enter_w < hl_hold_w);             // receding on cylinder, NEVER flares wider than hold.
        CHECK(hl_overshoot_y > hl_hold_y + 0.004f); // bouncy landing overshoots below center
        CHECK(hl_overshoot_span < hl_hold_h);       // squashed subtly during downward catch
        CHECK(hl_rebound_y < hl_hold_y - 0.001f);   // spring rebounds slightly above center before settling

        // Advance to anticipation jump apex (~2.607s, +47 steps): subtle upward hop before spinning down
        for (int i = 0; i < 47; ++i) {
            canvas.begin_frame(hvp);
            hud.update_and_draw(canvas, snap, 0.033f, false, false);
            canvas.end_frame();
        }
        CHECK(mock.elements.count("hud.hl.s0") == 1);
        CHECK(mock.elements["hud.hl.s0"].y < hl_hold_y - 0.004f); // subtle upward anticipation jump.

        // Advance into brisk whip-down exit (~2.805s, +6 steps): rolls DOWN below center, squashed & curving back around cylinder
        for (int i = 0; i < 6; ++i) {
            canvas.begin_frame(hvp);
            hud.update_and_draw(canvas, snap, 0.033f, false, false);
            canvas.end_frame();
        }
        CHECK(mock.elements.count("hud.hl.s0") == 1 && mock.elements.count("hud.hl.s11") == 1 && mock.elements.count("hud.hl.ed") == 0);
        CHECK(mock.elements.count("hud.hl.hz") == 1);
        CHECK(mock.elements["hud.hl.s11"].w < mock.elements["hud.hl.s0"].w);
        const float hl_exit_span = (mock.elements["hud.hl.s11"].y + mock.elements["hud.hl.s11"].h) - mock.elements["hud.hl.s0"].y;
        CHECK(hl_exit_span < hl_hold_h * 0.86f);
        CHECK(mock.elements["hud.hl.s0"].y > hl_hold_y + 0.008f);

        // Finish animation (>2.96s): cleanly removed
        for (int i = 0; i < 10; ++i) {
            canvas.begin_frame(hvp);
            hud.update_and_draw(canvas, snap, 0.033f, false, false);
            canvas.end_frame();
        }
        CHECK(!hud.humanity_lost_active() && mock.elements.count("hud.hl.ic") == 0 && mock.elements.count("hud.hl.s0") == 0 && mock.elements.count("hud.hl.hz") == 0);

        // Snapshot humanity drop alone must NOT falsely trigger Humanity Lost (only genuine SendInfobar(12) events do)
        snap.humanity = 6;
        canvas.begin_frame(hvp);
        hud.update_and_draw(canvas, snap, 0.016f, false, false);
        canvas.end_frame();
        CHECK(!hud.humanity_lost_active());

        // Masquerade indicator is completely removed from above the HUD health/blood vials
        snap.masquerade_violations = 2;
        canvas.begin_frame(hvp);
        hud.update_and_draw(canvas, snap, 0.016f, false, false);
        canvas.end_frame();
        CHECK(mock.elements.count("hud.msq0") == 0 && mock.elements.count("hud.msq0.sh") == 0);

        // Symmetric Skyrim-style stealth eye: single closed vesica piscis strip (hud.eye.bd),
        // equidistant top/bottom, and no premature red detection when stealth_level==2 at mid-exposure (meter=72)
        snap.crouched = 1;
        snap.stealth_level = 2;
        snap.stealth_meter = 72;
        snap.combat_state = static_cast<int32_t>(giltui::CombatState::Normal);
        for (int i = 0; i < 60; ++i) {
            canvas.begin_frame(hvp);
            hud.update_and_draw(canvas, snap, 0.03f, false, false);
            canvas.end_frame();
        }
        CHECK(mock.elements.count("hud.eye.bd") == 1 && mock.elements.count("hud.eye.bds") == 1);
        CHECK(mock.elements.count("hud.eye.ul") == 0 && mock.elements.count("hud.eye.ur") == 0);
        CHECK(mock.elements.count("hud.eye.ir") == 1);
        CHECK(mock.elements["hud.eye.bd"].color == giltui::theme::kEyeInk); // not red until >=92% or combat
        {
            // Verify single closed loop (first pair == last pair) and vertical symmetry about cy = 0.5f
            const auto& pts = mock.elements["hud.eye.bd"].pts;
            CHECK(pts.size() == 49u * 4u);
            CHECK(std::fabs(pts[0] - pts[pts.size() - 4]) < 1e-5f);
            CHECK(std::fabs(pts[1] - pts[pts.size() - 3]) < 1e-5f);
            const size_t top_i = 12;
            const size_t bot_i = 36;
            const float top_y = 0.5f * (pts[top_i * 4 + 1] + pts[top_i * 4 + 3]);
            const float bot_y = 0.5f * (pts[bot_i * 4 + 1] + pts[bot_i * 4 + 3]);
            CHECK(std::fabs((0.5f - top_y) - (bot_y - 0.5f)) < 1e-4f);
        }
        // Normal interactable circle stays crisp bone-ivory; ONLY stealth-kill assassination ring is crimson red
        hud.set_interactable(true, false);
        canvas.begin_frame(hvp);
        hud.update_and_draw(canvas, snap, 0.016f, false, false);
        canvas.end_frame();
        CHECK(mock.elements.count("hud.xh.rg") == 1);
        CHECK((mock.elements["hud.xh.rg"].color & 0xFFFFFF00u) == (giltui::theme::kBone & 0xFFFFFF00u));

        hud.set_interactable(true, true);
        canvas.begin_frame(hvp);
        hud.update_and_draw(canvas, snap, 0.016f, false, false);
        canvas.end_frame();
        CHECK(mock.elements.count("hud.xh.rg") == 1);
        CHECK((mock.elements["hud.xh.rg"].color & 0xFFFFFF00u) == (giltui::theme::kEyeDetected & 0xFFFFFF00u));
        hud.set_interactable(false, false);

        // Crosshair hides cleanly while reading a note (non-popup CSignUI)
        hud.set_note_open(true);
        for (int i = 0; i < 20; ++i) {
            canvas.begin_frame(hvp);
            hud.update_and_draw(canvas, snap, 0.05f, false, false);
            canvas.end_frame();
        }
        CHECK(hud.crosshair_alpha() < 0.02f && mock.elements.count("hud.xh") == 0);
        hud.set_note_open(false);
        for (int i = 0; i < 20; ++i) {
            canvas.begin_frame(hvp);
            hud.update_and_draw(canvas, snap, 0.05f, false, false);
            canvas.end_frame();
        }
        CHECK(hud.crosshair_alpha() > 0.9f && mock.elements.count("hud.xh") == 1);

        // Overhauled lockpicking / progress bar (visible during HideHud, UNLOCKED takes precedence over
        // non-zero +0x1B0, and cleanly fades away after 1.25s instead of lingering forever)
        {
            giltui::ProgressBarView pv{};
            pv.active = true;
            pv.percent = 45;
            pv.difficulty = 3;
            pv.failed = 1; // VTMB sends non-zero +0x1B0 even on active/success.
            pv.flags = 0x05u; // active | lockpick
            pv.label = "LOCKPICKING";
            hud.set_progress_bar(pv);
            for (int i = 0; i < 12; ++i) {
                canvas.begin_frame(hvp);
                // Must draw even while VTMB sets HideHud (suppressed_by_game = true) during lockpicking.
                hud.update_and_draw(canvas, snap, 0.05f, false, true);
                canvas.end_frame();
            }
            CHECK(hud.progress_alpha() > 0.9f);
            CHECK(mock.elements.count("hud.pg.lbl") == 1 && mock.elements["hud.pg.lbl"].text == "LOCKPICKING");

            // Unlock success state (active flips 1 -> 0, flags has 0x08 even with failed > 0)
            pv.active = false;
            pv.percent = 100;
            pv.failed = 1;
            pv.flags = 0x0Cu; // lockpick | success
            hud.set_progress_bar(pv);
            canvas.begin_frame(hvp);
            hud.update_and_draw(canvas, snap, 0.05f, false, false);
            canvas.end_frame();
            CHECK(mock.elements.count("hud.pg.lbl") == 1 && mock.elements["hud.pg.lbl"].text == "UNLOCKED");

            // Must fade completely away after hold timer expires (never linger forever)
            for (int i = 0; i < 45; ++i) {
                canvas.begin_frame(hvp);
                hud.update_and_draw(canvas, snap, 0.05f, false, false);
                canvas.end_frame();
            }
            CHECK(hud.progress_alpha() < 0.01f && mock.elements.count("hud.pg.lbl") == 0);

            // Genuine failure state (active 1 -> 0, flags has NO 0x08, failed > 0)
            pv.active = true;
            pv.percent = 60;
            pv.failed = 0;
            pv.flags = 0x05u;
            hud.set_progress_bar(pv);
            canvas.begin_frame(hvp);
            hud.update_and_draw(canvas, snap, 0.05f, false, true);
            canvas.end_frame();

            pv.active = false;
            pv.failed = 1;
            pv.flags = 0x04u;
            hud.set_progress_bar(pv);
            canvas.begin_frame(hvp);
            hud.update_and_draw(canvas, snap, 0.05f, false, false);
            canvas.end_frame();
            CHECK(mock.elements.count("hud.pg.lbl") == 1 && mock.elements["hud.pg.lbl"].text == "LOCKPICKING FAILED");

            hud.set_progress_bar(giltui::ProgressBarView{});
        }

        // Character Creation Esc menu (Wizard & Sheet)
        {
            giltui::CreationUI cc;
            giltui::CreationView cv{};
            cv.mode = giltui::CreationView::Mode::Wizard;
            cv.question = "How would you like to create your character?";
            cv.answers = {"1. Questionnaire", "2. Character Sheet"};
            canvas.begin_frame(hvp);
            cc.draw(canvas, cv, 0.05f);
            canvas.end_frame();
            CHECK(!cc.esc_menu_open());
            cc.on_key("ESCAPE");
            CHECK(cc.esc_menu_open());
            for (int i = 0; i < 10; ++i) {
                canvas.begin_frame(hvp);
                cc.draw(canvas, cv, 0.05f);
                canvas.end_frame();
            }
            CHECK(mock.elements.count("cc.esc.cont") == 1 && mock.elements.count("cc.esc.menu") == 1);
            const auto act_menu = cc.on_hud_click("cc.esc.menu");
            CHECK(act_menu.kind == giltui::CreationAction::Kind::MainMenu && !cc.esc_menu_open());

            // Also works on Sheet via keyboard
            cv.mode = giltui::CreationView::Mode::Sheet;
            cv.clans = {"Brujah", "Toreador"};
            cv.clan = "Brujah";
            canvas.begin_frame(hvp);
            cc.draw(canvas, cv, 0.05f);
            canvas.end_frame();
            cc.on_key("ESCAPE");
            CHECK(cc.esc_menu_open());
            cc.on_key("s"); // Mod Configuration
            cc.on_key("s"); // Main Menu
            const auto act_kb = cc.on_key("enter");
            CHECK(act_kb.kind == giltui::CreationAction::Kind::MainMenu && !cc.esc_menu_open());
        }

        // Uncapped inventory capacity (BLSE 256/section = 1792 slots, GiltUI 1024 items, Barter 256 items)
        {
            CHECK(giltui::kMaxMenuItems == 1024);
            CHECK(BLSE_BARTER_MAX_ITEMS == 256);
            auto big = std::make_unique<giltui::MenuSnapshot>();
            big->item_count = 350;
            for (int i = 0; i < 350; ++i) {
                std::snprintf(big->items[i].classname, sizeof(big->items[i].classname), "item_mod_%d", i);
                big->items[i].count = 1;
            }
            CHECK(std::string(big->items[349].classname) == "item_mod_349");
        }

        // Default/natural items (Wallet, Unarmed, Hands/Fists) never emit "Acquired" toasts,
        // while real items (Lockpick) and Need Lockpick notices emit clean GiltUI corner toasts.
        {
            std::vector<giltui::HudToastMsg> got;
            giltui::WorldStateBridge br;
            br.init(&host, BLSE_SPLIT_NONE, [&](const giltui::HudToastMsg& m) { got.push_back(m); });
            const char map_p[] = "sm_hub_1";
            br.handle_level_init(map_p, sizeof(map_p) - 1);
            auto push_item = [&](const char* cls) {
                std::string p = std::string("player") + '\0' + "player" + '\0' + cls + '\0';
                br.handle_item_added(p.data(), p.size());
            };
            push_item("item_w_fists");
            push_item("item_w_unarmed");
            push_item("item_w_hands");
            push_item("item_g_wallet");
            push_item("item_g_keyring");
            CHECK(got.empty());

            push_item("item_g_lockpick");
            CHECK(got.size() == 1 && std::string(got[0].title) == "Acquired");

            br.handle_need_lockpick();
            CHECK(got.size() == 2 && std::string(got[1].title) == "Need Lockpick" &&
                  got[1].kind == static_cast<int32_t>(giltui::ToastKind::Alert));
            const std::string low_ev = std::string("skill_low") + '\0' + "3";
            br.handle_lockpick_event(low_ev.data(), low_ev.size());
            CHECK(got.size() == 3 && got[2].kind == static_cast<int32_t>(giltui::ToastKind::Alert) &&
                  std::string(got[2].title) == "Lockpicking Failed" &&
                  std::string(got[2].detail).find("3") != std::string::npos);
            const std::string ok_ev = std::string("succeeded") + '\0' + "3";
            br.handle_lockpick_event(ok_ev.data(), ok_ev.size());
            CHECK(got.size() == 4 && got[3].kind == static_cast<int32_t>(giltui::ToastKind::Item) &&
                  std::string(got[3].title) == "Lockpicking Succeeded" &&
                  std::string(got[3].detail).find("3") != std::string::npos);

            // Unified infobar_event replaces all remaining vanilla top-center banners (Frenzy, Criminal, Police, Elysium, Money, Inventory Full)
            auto send_ib = [&](int idx, int val) {
                std::string p = std::to_string(idx);
                p.push_back('\0');
                p.append(std::to_string(val));
                br.handle_infobar_event(p.data(), p.size());
            };
            send_ib(0, 0);   // Frenzy
            send_ib(5, 0);   // Criminal Violation
            send_ib(59, 0);  // Police Hunting
            send_ib(60, 0);  // Police Giving Up
            send_ib(61, 0);  // Weapons Not Allowed
            send_ib(10, 75); // Money Gained
            CHECK(got.size() == 10);
            CHECK(got[4].kind == static_cast<int32_t>(giltui::ToastKind::Alert) && std::string(got[4].title) == "Frenzy");
            CHECK(got[5].kind == static_cast<int32_t>(giltui::ToastKind::Alert) && std::string(got[5].title) == "Criminal Violation");
            CHECK(got[6].kind == static_cast<int32_t>(giltui::ToastKind::Alert) && std::string(got[6].title) == "Police Hunting");
            CHECK(got[7].kind == static_cast<int32_t>(giltui::ToastKind::Item)  && std::string(got[7].title) == "Pursuit Ended");
            CHECK(got[8].kind == static_cast<int32_t>(giltui::ToastKind::Alert) && std::string(got[8].title) == "Elysium");
            CHECK(got[9].kind == static_cast<int32_t>(giltui::ToastKind::Item)  && std::string(got[9].title) == "+$75");

            // Identical active toast refreshes instead of stacking duplicates
            hud.reset();
            hud.push_toast(got[1]);
            hud.push_toast(got[1]);
            CHECK(hud.toast_count() == 1);
        }

        // VTMB max blood pool is 15 (not 10): blood=15/15 fills 100%, blood=10/15 fills ~67%
        {
            giltui::HudSnapshot bs{};
            CHECK(bs.max_blood == 15);
            auto ms_def = std::make_unique<giltui::MenuSnapshot>();
            CHECK(ms_def->max_blood == 15);
        }
        snap.crouched = 0;
        snap.stealth_level = 0;
        snap.stealth_meter = 0;

        // A very short line without a speaker is speech, not a status notice ("... ended").
        {
            hud.set_hide_status_notices(true);
            giltui::SubtitleView shortv{};
            shortv.count = 1;
            std::snprintf(shortv.lines[0].text, sizeof(shortv.lines[0].text), "Hey.");
            hud.set_subtitles(shortv);
            canvas.begin_frame(hvp);
            hud.update_and_draw(canvas, snap, 0.05f, false, false);
            canvas.end_frame();
            CHECK(mock.elements.count("hud.sub0.t") == 1);
            hud.set_hide_status_notices(false);
            hud.set_subtitles(giltui::SubtitleView{});
            canvas.begin_frame(hvp);
            hud.update_and_draw(canvas, snap, 0.05f, false, false);
            canvas.end_frame();
        }

        // Subtitle pacing & MCM duration scaling + same-speaker rapid fade
        hud.set_subtitle_duration(0.50f);
        giltui::SubtitleView sv{};
        sv.count = 1;
        std::snprintf(sv.lines[0].text, sizeof(sv.lines[0].text), "Jack: Hey there.");
        sv.lines[0].alpha = 1.0f;
        hud.set_subtitles(sv);
        canvas.begin_frame(hvp);
        hud.update_and_draw(canvas, snap, 0.05f, false, false);
        canvas.end_frame();
        CHECK(mock.elements.count("hud.sub0.t") == 1);
        for (int i = 0; i < 20; ++i) {
            canvas.begin_frame(hvp);
            hud.update_and_draw(canvas, snap, 0.05f, false, false);
            canvas.end_frame();
        }
        // At 0.50x duration (1.4 * 0.5 = 0.70s), 1.0s later the subtitle has faded out cleanly
        CHECK(mock.elements.count("hud.sub0.t") == 0);

        // Experimental status effect widgets: top-to-bottom dimming + red debuff tint
        hud.set_status_widgets_enabled(true);
        std::vector<giltui::StatusEffectView> effs;
        effs.push_back({"healing_rate", "Healing Rate", 0.5f, 15.0f, false, 8});
        effs.push_back({"strength", "Strength", 1.0f, 0.0f, true, -4});
        hud.set_status_effects(effs);
        canvas.begin_frame(hvp);
        hud.update_and_draw(canvas, snap, 0.016f, false, false);
        canvas.end_frame();
        CHECK(mock.elements.count("hud.se0.d") == 1 && mock.elements.count("hud.se0.f") == 1);
        CHECK(mock.elements["hud.se0.f"].path == "materials/giltui/effects/healing_rate.png");
        CHECK(mock.elements["hud.se0.f"].y > mock.elements["hud.se0.d"].y); // top 50% dimmed, bottom 50% bright
        CHECK(mock.elements["hud.se1.f"].path == "materials/giltui/effects/strength.png");
        CHECK(((mock.elements["hud.se1.f"].color >> 24) & 0xFFu) > 0x98u &&
              ((mock.elements["hud.se1.f"].color >> 16) & 0xFFu) < 0x40u); // deep crimson red debuff
        hud.set_status_widgets_enabled(false);

        // Empty QuickLoot container repeated E press closes silently without flashing BOX EMPTY
        {
            int close_calls = 0;
            auto bs_p = std::make_unique<giltui::BarterScreen>();
            auto& bs = *bs_p;
            bs.init(&host, nullptr, [&](int act, int) {
                if (act == BLSE_BARTER_ACTION_CLOSE) ++close_calls;
            });
            auto st_p = std::make_unique<BLSE_BarterState>();
            auto& st = *st_p;
            st.struct_size = sizeof(st);
            st.active = 1;
            st.mode = BLSE_BARTER_MODE_HOVER_LOOT;
            st.target_entity = 42;
            std::snprintf(st.merchant_name, sizeof(st.merchant_name), "Box");
            st.merchant_count = 1;
            st.merchant_items[0].entity_index = 100;
            std::snprintf(st.merchant_items[0].classname, sizeof(st.merchant_items[0].classname), "item_w_tire_iron");
            std::snprintf(st.merchant_items[0].name, sizeof(st.merchant_items[0].name), "Tire Iron");
            st.merchant_items[0].count = 1;
            st.merchant_items[0].flags = BLSE_BARTER_ITEM_CAN_TRADE;
            bs.sync_state(st);
            st.mode = BLSE_BARTER_MODE_LOOT;
            bs.sync_state(st);
            st.merchant_count = 0;
            bs.sync_state(st);
            st.active = 0;
            st.mode = BLSE_BARTER_MODE_NONE;
            bs.sync_state(st);
            const int closes_before = close_calls;
            st.active = 1;
            st.mode = BLSE_BARTER_MODE_LOOT;
            st.target_entity = 42;
            st.merchant_count = 0;
            bs.sync_state(st);
            CHECK(!bs.is_active() && close_calls == closes_before + 1);

            auto press_e_after = [&](float seconds) {
                st.active = 0;
                st.mode = BLSE_BARTER_MODE_NONE;
                bs.sync_state(st);
                bs.tick_idle(seconds);
                st.active = 1;
                st.mode = BLSE_BARTER_MODE_LOOT;
                bs.sync_state(st);
            };
            // Mashing E goes on closing silently, however long it lasts ...
            for (int i = 0; i < 12; ++i) {
                press_e_after(0.3f);
                CHECK(!bs.is_active());
            }
            // ... and a press after a short pause opens the full container menu, with nothing closing it.
            const int closes_mashed = close_calls;
            press_e_after(1.0f);
            CHECK(bs.is_modal() && bs.is_fullscreen_mode() && bs.is_loot_search_expanded());
            for (int i = 0; i < 30; ++i) {
                bs.sync_state(st);
                canvas.begin_frame(hvp);
                bs.update_and_draw(canvas, 0.05f);
                canvas.end_frame();
            }
            CHECK(bs.is_modal() && close_calls == closes_mashed);
            bs.reset_for_level();
            CHECK(!bs.is_active());
        }

        // The shop sells no second melee weapon of a kind while the game would not pick it up again.
        {
            int buys = 0, sells = 0;
            giltui::MenuCatalog cat;
            for (const char* c : {"item_w_baseball_bat", "item_w_thirtyeight"}) {
                giltui::ItemCatalogMeta m;
                m.classname = c;
                m.display_name = c;
                const bool melee = std::strstr(c, "bat") != nullptr;
                m.type_raw = melee ? "weapon_melee" : "weapon_firearm";
                m.category = melee ? giltui::ItemCategory::Melee : giltui::ItemCategory::Firearms;
                cat.register_item_meta(m);
            }
            auto bs_p = std::make_unique<giltui::BarterScreen>();
            auto& bs = *bs_p;
            bs.init(&host, &cat, [&](int act, int) {
                if (act == BLSE_BARTER_ACTION_BUY) ++buys;
                if (act == BLSE_BARTER_ACTION_SELL) ++sells;
            });
            auto st_p = std::make_unique<BLSE_BarterState>();
            auto& st = *st_p;
            st.struct_size = sizeof(st);
            st.active = 1;
            st.mode = BLSE_BARTER_MODE_SHOP;
            st.target_entity = 44;
            st.player_money = 500;
            st.merchant_count = 1;
            st.merchant_items[0].entity_index = 1;
            std::snprintf(st.merchant_items[0].classname, sizeof(st.merchant_items[0].classname), "item_w_baseball_bat");
            st.merchant_items[0].price = 15;
            st.merchant_items[0].count = 1;
            st.merchant_items[0].max_count = 10;
            st.merchant_items[0].flags = BLSE_BARTER_ITEM_CAN_TRADE | BLSE_BARTER_ITEM_STACKABLE;
            const auto draw = [&](float dt) {
                bs.sync_state(st);
                canvas.begin_frame(hvp);
                bs.update_and_draw(canvas, dt);
                canvas.end_frame();
            };
            const auto shows = [&](const char* text) {
                for (const auto& kv : mock.elements) if (kv.second.text.find(text) != std::string::npos) return true;
                return false;
            };
            bs.set_one_melee_each(true);
            draw(0.05f);
            bs.execute_trade_selected();
            CHECK(buys == 1 && mock.sounds.back() == giltui::kClickOn);
            bs.execute_trade_selected(); // pressed again before the game shows the first bat
            CHECK(buys == 1);
            st.player_count = 1;
            st.player_items[0] = st.merchant_items[0];
            for (int i = 0; i < 60; ++i) draw(0.05f);
            bs.execute_trade_selected();
            draw(0.05f);
            CHECK(buys == 1 && shows("Already Carried") && shows("You already carry this weapon."));
            CHECK(mock.sounds.back() == "interface/error.wav");
            // Selling the one carried is allowed, and stacking switched on sells more of them.
            bs.set_selling(true);
            bs.execute_trade_selected();
            CHECK(sells == 1);
            bs.set_selling(false);
            bs.set_one_melee_each(false);
            draw(0.05f);
            CHECK(!shows("Already Carried"));
            bs.execute_trade_selected();
            CHECK(buys == 2);
            // Everything else is untouched: a gun already owned, and melee weapons in containers.
            bs.set_one_melee_each(true);
            std::snprintf(st.merchant_items[0].classname, sizeof(st.merchant_items[0].classname), "item_w_thirtyeight");
            st.player_items[0] = st.merchant_items[0];
            draw(0.05f);
            bs.execute_trade_selected();
            CHECK(buys == 3);
            bs.force_close();
        }

        // Take All stops by itself when the game keeps refusing an item it lists as tradeable.
        {
            int takes = 0;
            auto bs_p = std::make_unique<giltui::BarterScreen>();
            auto& bs = *bs_p;
            bs.init(&host, nullptr, [&](int act, int) {
                if (act == BLSE_BARTER_ACTION_TAKE) ++takes;
            });
            auto st_p = std::make_unique<BLSE_BarterState>();
            auto& st = *st_p;
            st.struct_size = sizeof(st);
            st.active = 1;
            st.mode = BLSE_BARTER_MODE_LOOT;
            st.target_entity = 43;
            st.merchant_count = 1;
            st.merchant_items[0].entity_index = 100;
            std::snprintf(st.merchant_items[0].classname, sizeof(st.merchant_items[0].classname), "item_w_tire_iron");
            st.merchant_items[0].count = 1;
            st.merchant_items[0].flags = BLSE_BARTER_ITEM_CAN_TRADE;
            bs.sync_state(st);
            mock.sounds.clear();
            bs.begin_take_all();
            for (int i = 0; i < 60; ++i) {
                bs.sync_state(st);
                canvas.begin_frame(hvp);
                bs.update_and_draw(canvas, 0.05f);
                canvas.end_frame();
            }
            const int after_stall = takes;
            CHECK(after_stall > 1);
            const auto heard = std::count(mock.sounds.begin(), mock.sounds.end(), std::string(giltui::kClickOn));
            CHECK(heard > 1 && heard < after_stall); // not one sound per item
            for (int i = 0; i < 20; ++i) {
                canvas.begin_frame(hvp);
                bs.update_and_draw(canvas, 0.05f);
                canvas.end_frame();
            }
            CHECK(takes == after_stall);
            bs.force_close();
        }

        // MCM centered sidebar: colored dots in mod list (no text kind) & full category in top-left corner inside mod page
        {
            giltui::McmScreen mcm;
            giltui::McmMod m1;
            m1.id = "giltui"; m1.name = "GiltUI"; m1.kind = "BLSE \xC2\xB7 DLL"; m1.enabled = true;
            m1.pages.push_back({"Interface", {{giltui::McmKind::Toggle, 0, "HUD", "k", "Test", "", "1", "1"}}});
            giltui::McmMod m2;
            m2.id = "disabled_vtm"; m2.name = "Old VTM"; m2.kind = "VTM"; m2.enabled = false;
            m2.pages.push_back({"General", {{giltui::McmKind::Toggle, 0, "General", "k", "Test", "", "1", "1"}}});
            mcm.open_with_mods({m1, m2});
            canvas.begin_frame(hvp);
            mcm.draw(canvas, 0.25f, 0.5f, 0.5f, false);
            canvas.end_frame();
            CHECK(mock.elements.count("mcm.m0.dot") == 1 && mock.elements.count("mcm.m0.k") == 0);
            CHECK(mock.elements.count("mcm.m1.dot") == 1 && mock.elements["mcm.m1.dot"].color != mock.elements["mcm.m0.dot"].color);
            CHECK(mcm.on_hud_click("mcm.m0", "MOUSE1", 0.2f, 0.2f));
            canvas.begin_frame(hvp);
            mcm.draw(canvas, 0.25f, 0.5f, 0.5f, false);
            canvas.end_frame();
            CHECK(mock.elements.count("mcm.cat.d") == 1 && mock.elements.count("mcm.cat.t") == 1 &&
                  mock.elements["mcm.cat.t"].text == "BLSE DLL");
        }
    }
}

void test_console_screen() {
    MockHostState mock;
    BLSE_HostAPI host = make_mock_host(mock);
    giltui::UiCanvas canvas;
    canvas.attach(&host);
    giltui::UiViewport vp;
    vp.update(1920, 1080);

    // Verify MCM schema exposes the Console Overhaul toggle
    {
        std::ifstream f("mod/giltui/mcm.json");
        std::stringstream ss;
        ss << f.rdbuf();
        giltui::McmMod mod;
        CHECK(giltui::mcm_parse_schema_json(ss.str(), "GiltUI", mod));
        bool found_console_toggle = false, found_drop = false;
        for (const auto& pg : mod.pages) {
            for (const auto& c : pg.controls) {
                if (c.section == "Console") CHECK(pg.name == "Experimental");
                if (c.key == "tab_closes_menus") CHECK(c.default_value == "0");
                if (c.key == "bStackableWeapons") CHECK(c.restart && c.ini_file == "vtmb-tweaks.ini" && pg.name == "Gameplay");
                if (c.key == "drop_forward") { CHECK(c.default_value == "1" && c.section == "Gameplay" && pg.name == "Gameplay"); found_drop = true; }
                if (c.section == "Console" && c.key == "enabled" && c.kind == giltui::McmKind::Toggle) {
                    found_console_toggle = true;
                }
            }
        }
        CHECK(found_console_toggle && found_drop);

        // A control with its own INI file reads it there, and is left out (with its heading) where the file is missing.
        const auto count_stack = [](const giltui::McmMod& m, std::string* value, int* headings) {
            int n = 0;
            for (const auto& pg : m.pages) for (const auto& c : pg.controls) {
                if (c.kind == giltui::McmKind::Header && c.label == "Weapons") ++*headings;
                if (c.key == "bStackableWeapons") { ++n; *value = c.value; }
            }
            return n;
        };
        std::string value;
        int headings = 0;
        giltui::McmMod missing = mod;
        giltui::mcm_resolve_control_inis(L"build\\no_such_folder\\", missing);
        CHECK(count_stack(missing, &value, &headings) == 0 && headings == 0);
        { std::ofstream ini("build/vtmb-tweaks.ini"); ini << "[MAIN]\nbStackableWeapons = 1\n"; }
        giltui::mcm_resolve_control_inis(L"build\\", mod);
        CHECK(count_stack(mod, &value, &headings) == 1 && headings == 1 && value == "1");
        std::remove("build/vtmb-tweaks.ini");
    }

    giltui::ConsoleScreen con;
    std::vector<std::string> executed;
    std::string last_prefix;
    bool state_flag = false;
    con.set_callbacks(
        [&](const std::string& cmd) { executed.push_back(cmd); },
        [&](const std::string& pfx) { last_prefix = pfx; },
        [&](bool open) { state_flag = open; });

    CHECK(!con.is_open() && !con.is_visible());
    con.push_line('0', "Bloodlines engine initialized");
    con.push_line('2', "Warning: test amber line");
    con.push_line('3', "Error: test crimson line");
    CHECK(con.line_count() == 3);

    con.open();
    CHECK(con.is_open() && state_flag);

    // Typing, editing, cursor movement, and submission
    con.on_char("no", 2);
    con.on_char("cl", 2);
    con.on_key("TAB", false, false, false);
    CHECK(last_prefix == "nocl");
    con.set_completions({{"noclip", false, "Toggle noclip"}, {"notarget", false, "Toggle notarget"}});
    CHECK(con.input_text() == "noclip" && con.suggestion_count() == 2 && con.selected_suggestion() == 0);
    con.on_key("TAB", false, false, false);
    CHECK(con.input_text() == "notarget" && con.selected_suggestion() == 1);
    con.on_key("TAB", false, true, false); // Shift+Tab cycles back
    CHECK(con.input_text() == "noclip" && con.selected_suggestion() == 0);

    // Render fully slid-in console and verify bottom-docked full-width SkyUI-style geometry + autocomplete bar
    giltui::ConsoleContextInfo ctx;
    ctx.in_level = true;
    ctx.map_name = "sm_hub_1";
    ctx.target_name = "Mercurio";
    ctx.target_class = "npc_VHuman";
    ctx.clan_name = "Tremere";
    ctx.health = 92;
    ctx.max_health = 100;
    ctx.blood = 8;
    ctx.max_blood = 10;
    ctx.humanity = 7;
    ctx.xp = 12;
    ctx.money = 240;

    for (int i = 0; i < 12; ++i) {
        canvas.begin_frame(vp);
        con.update_and_draw(canvas, ctx, 0.03f);
        canvas.end_frame();
    }
    CHECK(mock.elements.count("con.bg") == 1 && mock.elements.count("con.top") == 1 && mock.elements.count("con.in") == 1);
    CHECK(mock.elements.count("con.ac.bg") == 1 && mock.elements.count("con.ac.hl") == 1);
    CHECK(mock.elements.count("con.r.t") == 1 && mock.elements["con.r.t"].text == "Mercurio");
    CHECK(mock.elements["con.bg"].x == 0.0f && mock.elements["con.bg"].w == 1.0f && mock.elements["con.bg"].y > 0.55f);

    // Submit command -> echoes in log, saves to history, clears input
    con.on_key("ENTER", false, false, false);
    CHECK(executed.size() == 1 && executed[0] == "noclip");
    CHECK(con.input_text().empty() && con.history_count() == 1 && con.line_count() == 4);

    // Up/Down command history with draft preservation
    con.on_char("god", 3);
    con.on_key("UPARROW", false, false, false);
    CHECK(con.input_text() == "noclip");
    con.on_key("DOWNARROW", false, false, false);
    CHECK(con.input_text() == "god");

    // Scrolling with mousewheel / PgUp / Ctrl+End
    for (int i = 0; i < 30; ++i) con.push_line('0', "line " + std::to_string(i));
    con.on_key("MWHEELUP", false, false, false);
    CHECK(con.scroll_offset() == 3);
    con.on_key("PGUP", false, false, false);
    CHECK(con.scroll_offset() == 13);
    con.on_key("END", true, false, false);
    CHECK(con.scroll_offset() == 0);

    // Escape first clears non-empty input, second Escape closes console
    con.on_key("ESCAPE", false, false, false);
    CHECK(con.is_open() && con.input_text().empty());
    con.on_key("ESCAPE", false, false, false);
    CHECK(!con.is_open() && !state_flag);

    // Slide out cleanly to zero elements
    for (int i = 0; i < 10; ++i) {
        canvas.begin_frame(vp);
        con.update_and_draw(canvas, ctx, 0.03f);
        canvas.end_frame();
    }
    CHECK(!con.is_visible() && mock.elements.count("con.bg") == 0);
}

void test_layout_editor_and_config() {
    auto all_default = [](const giltui::LayoutConfig& c) {
        for (const auto& t : c.slots) {
            if (!t.is_default()) return false;
        }
        return true;
    };

    // 1. LayoutConfig serialization, parsing, clamping, and preset files
    giltui::LayoutConfig cfg;
    CHECK(all_default(cfg));
    cfg.active_preset = "Compact";
    cfg.get(giltui::LayoutSlot::Vitals) = {42.5f, -18.0f, 1.15f};
    cfg.get(giltui::LayoutSlot::InvList) = {-24.0f, 12.0f, 0.90f, 120.0f, -80.0f};
    cfg.get(giltui::LayoutSlot::QuickLoot) = {110.0f, -60.0f, 1.25f};
    CHECK(!all_default(cfg));

    const std::string ini_text = cfg.serialize_ini();
    giltui::LayoutConfig parsed;
    parsed.parse_ini(ini_text);
    CHECK(parsed.active_preset == "Compact");
    CHECK(std::fabs(parsed.get(giltui::LayoutSlot::Vitals).dx - 42.5f) < 0.05f);
    CHECK(std::fabs(parsed.get(giltui::LayoutSlot::Vitals).dy - (-18.0f)) < 0.05f);
    CHECK(std::fabs(parsed.get(giltui::LayoutSlot::Vitals).scale - 1.15f) < 0.01f);
    CHECK(std::fabs(parsed.get(giltui::LayoutSlot::QuickLoot).dx - 110.0f) < 0.05f);
    CHECK(std::fabs(parsed.get(giltui::LayoutSlot::QuickLoot).scale - 1.25f) < 0.01f);
    CHECK(std::fabs(parsed.get(giltui::LayoutSlot::InvList).dw - 120.0f) < 0.05f);
    CHECK(std::fabs(parsed.get(giltui::LayoutSlot::InvList).dh - (-80.0f)) < 0.05f);

    // Every slot comes back whole, whatever its key's length (long blocks used to be cut off).
    giltui::LayoutConfig full;
    for (size_t i = 0; i < giltui::kLayoutSlotCount; ++i) {
        auto& t = full.slots[i];
        t.dx = -100.5f - static_cast<float>(i);
        t.dy = -200.5f - static_cast<float>(i);
        t.scale = 1.10f;
        t.flip_x = t.flip_y = true;
    }
    full.get(giltui::LayoutSlot::InvList).dw = 120.0f;
    full.get(giltui::LayoutSlot::InvList).dh = -80.0f;
    giltui::LayoutConfig full_back;
    full_back.parse_ini(full.serialize_ini());
    for (size_t i = 0; i < giltui::kLayoutSlotCount; ++i) {
        const auto& want = full.slots[i];
        const auto& got = full_back.slots[i];
        CHECK(std::fabs(got.dx - want.dx) < 0.06f && std::fabs(got.dy - want.dy) < 0.06f &&
              std::fabs(got.scale - want.scale) < 0.01f && got.flip_x && got.flip_y &&
              std::fabs(got.dw - want.dw) < 0.06f && std::fabs(got.dh - want.dh) < 0.06f);
    }

    // A settings file that cannot be read (UTF-16 here) is left alone, a missing one is made.
    {
        const std::filesystem::path dir = std::filesystem::temp_directory_path() / "giltui_ini_test";
        std::error_code fec;
        std::filesystem::remove_all(dir, fec);
        std::filesystem::create_directories(dir, fec);
        const std::string utf16("\xFF\xFE[\0a\0]\0", 8);
        { std::ofstream f(dir / "wide.ini", std::ios::binary); f.write(utf16.data(), static_cast<std::streamsize>(utf16.size())); }
        CHECK(!giltui::mcm_write_ini_file((dir / "wide.ini").wstring(), "a", "k", "1"));
        CHECK(std::filesystem::file_size(dir / "wide.ini", fec) == utf16.size());
        CHECK(giltui::mcm_write_ini_file((dir / "new.ini").wstring(), "a", "k", "1"));
        CHECK(std::filesystem::file_size(dir / "new.ini", fec) > 0);
        std::filesystem::remove_all(dir, fec);
    }

    // Clamping extremes
    giltui::LayoutConfig clamped;
    clamped.parse_ini("[Layout]\nvitals=9999,-9999,9.5\n");
    CHECK(clamped.get(giltui::LayoutSlot::Vitals).dx <= 900.0f);
    CHECK(clamped.get(giltui::LayoutSlot::Vitals).dy >= -600.0f);
    CHECK(clamped.get(giltui::LayoutSlot::Vitals).scale <= 1.85f);

    // Preset save / list / load / Default roundtrip in temp dir
    const std::filesystem::path tmp_loader = std::filesystem::temp_directory_path() / "giltui_layout_test";
    std::error_code ec;
    std::filesystem::remove_all(tmp_loader, ec);
    CHECK(giltui::layout_save_preset(tmp_loader.wstring(), "Compact", cfg));
    const auto presets = giltui::layout_list_presets(tmp_loader.wstring());
    CHECK(std::find(presets.begin(), presets.end(), "Default") != presets.end());
    CHECK(std::find(presets.begin(), presets.end(), "Compact") != presets.end());

    giltui::LayoutConfig loaded;
    CHECK(giltui::layout_load_preset(tmp_loader.wstring(), "Compact", loaded));
    CHECK(loaded.active_preset == "Compact");
    CHECK(std::fabs(loaded.get(giltui::LayoutSlot::InvList).scale - 0.90f) < 0.01f);
    CHECK(giltui::layout_load_preset(tmp_loader.wstring(), "Default", loaded));
    CHECK(all_default(loaded));
    std::filesystem::remove_all(tmp_loader, ec);

    // 2. UiCanvas transform scope translates and scales primitives + ClipRect cleanly
    MockHostState mock;
    BLSE_HostAPI host = make_mock_host(mock);
    giltui::UiCanvas canvas;
    canvas.attach(&host);
    giltui::UiViewport vp;
    vp.update(1920, 1080);

    giltui::LayoutConfig tcfg;
    tcfg.get(giltui::LayoutSlot::QuickLoot) = {96.0f, -54.0f, 1.50f};
    canvas.begin_frame(vp);
    {
        giltui::LayoutTransformScope sc(canvas, giltui::LayoutSlot::QuickLoot, &tcfg);
        giltui::ClipRect clip{true, 0.50f, 0.50f, 0.20f, 0.20f};
        canvas.box("t.box", 0.50f, 0.50f, 0.20f, 0.10f, 0xFF112233u, 0,
                   giltui::theme::kZHudBase, 0.0f, 0, BLSE_GRADIENT_NONE, false, clip);
    }
    canvas.end_frame();
    CHECK(mock.elements.count("t.box") == 1);
    const auto& tb = mock.elements["t.box"];
    CHECK(std::fabs(tb.w - 0.30f) < 0.002f);
    CHECK(std::fabs(tb.h - 0.15f) < 0.002f);
    CHECK(tb.clip_on && std::fabs(tb.clip_w - 0.30f) < 0.002f);

    // 3. LayoutEditor interactive flow across all 3 modes (HUD, Inventory, QuickLoot)
    giltui::MenuCatalog cat;
    giltui::LayoutConfig ecfg;
    int save_count = 0;
    int close_count = 0;
    auto ed_p = std::make_unique<giltui::LayoutEditor>();
    auto& ed = *ed_p;
    ed.init(&host, &cat, &ecfg, [&]() { ++save_count; }, [&]() { ++close_count; });

    // HUD mode
    ed.open(giltui::LayoutMode::Hud, tmp_loader.wstring(), true);
    CHECK(ed.is_open() && ed.mode() == giltui::LayoutMode::Hud && ed.should_return_to_mcm());
    canvas.begin_frame(vp);
    ed.draw(canvas, 0.016f, 0.5f, 0.5f, false);
    canvas.end_frame();
    dump_in_language(mock, "editor");
    CHECK(mock.elements.count("le.tb.bg") == 1);
    CHECK(mock.elements.count("le.box.0") == 1); // Vitals handle
    CHECK(mock.elements.count("le.rsz.0") == 1); // Vitals resize grip

    // Drag Vitals right by 0.05 normalized (~96 ref px)
    ed.on_hud_click("le.box.0", "MOUSE1", 0.10f, 0.90f);
    canvas.begin_frame(vp);
    ed.draw(canvas, 0.016f, 0.15f, 0.85f, true);
    canvas.end_frame();
    CHECK(ecfg.get(giltui::LayoutSlot::Vitals).dx > 50.0f);
    CHECK(ecfg.get(giltui::LayoutSlot::Vitals).dy < -30.0f);
    // Release mouse commits save
    canvas.begin_frame(vp);
    ed.draw(canvas, 0.016f, 0.15f, 0.85f, false);
    canvas.end_frame();
    CHECK(save_count >= 1);

    // Wheel scales selected slot up via key_down & hud_click; corner resize drag scales; right-click resets
    const float sc_before = ecfg.get(giltui::LayoutSlot::Vitals).scale;
    ed.on_key("MWHEELUP");
    CHECK(ecfg.get(giltui::LayoutSlot::Vitals).scale > sc_before);
    const float sc_after_wheel = ecfg.get(giltui::LayoutSlot::Vitals).scale;
    ed.on_hud_click("le.rsz.0", "MOUSE1", 0.30f, 0.90f);
    canvas.begin_frame(vp);
    ed.draw(canvas, 0.016f, 0.38f, 0.95f, true);
    canvas.end_frame();
    CHECK(ecfg.get(giltui::LayoutSlot::Vitals).scale > sc_after_wheel);
    canvas.begin_frame(vp);
    ed.draw(canvas, 0.016f, 0.38f, 0.95f, false);
    canvas.end_frame();
    ed.on_hud_click("le.box.0", "MOUSE2", 0.15f, 0.85f);
    CHECK(ecfg.get(giltui::LayoutSlot::Vitals).is_default());

    // Inventory mode: test independent edge dragging for width (le.er.9) and height (le.eb.9)
    ed.open(giltui::LayoutMode::Inventory, tmp_loader.wstring(), true);
    canvas.begin_frame(vp);
    ed.draw(canvas, 0.016f, 0.5f, 0.5f, false);
    canvas.end_frame();
    CHECK(mock.elements.count("le.box.9") == 1);  // InvList
    CHECK(mock.elements.count("le.er.9") == 1);   // InvList right edge handle
    CHECK(mock.elements.count("le.el.9") == 1);   // InvList left edge handle
    CHECK(mock.elements.count("le.eb.9") == 1);   // InvList bottom edge handle
    CHECK(mock.elements.count("le.et.9") == 1);   // InvList top edge handle
    CHECK(mock.elements.count("le.box.10") == 1); // InvStage
    CHECK(mock.elements.count("le.box.11") == 1); // InvDetail

    ed.on_hud_click("le.er.9", "MOUSE1", 0.45f, 0.50f);
    canvas.begin_frame(vp);
    ed.draw(canvas, 0.016f, 0.52f, 0.50f, true);
    canvas.end_frame();
    CHECK(ecfg.get(giltui::LayoutSlot::InvList).dw > 60.0f);
    canvas.begin_frame(vp);
    ed.draw(canvas, 0.016f, 0.52f, 0.50f, false);
    canvas.end_frame();

    ed.on_hud_click("le.eb.9", "MOUSE1", 0.25f, 0.90f);
    canvas.begin_frame(vp);
    ed.draw(canvas, 0.016f, 0.25f, 0.80f, true);
    canvas.end_frame();
    CHECK(ecfg.get(giltui::LayoutSlot::InvList).dh < -60.0f);
    canvas.begin_frame(vp);
    ed.draw(canvas, 0.016f, 0.25f, 0.80f, false);
    canvas.end_frame();

    // QuickLoot mode + ESC closes cleanly
    ed.open(giltui::LayoutMode::QuickLoot, tmp_loader.wstring(), true);
    canvas.begin_frame(vp);
    ed.draw(canvas, 0.016f, 0.5f, 0.5f, false);
    canvas.end_frame();
    CHECK(mock.elements.count("le.box.12") == 1); // QuickLoot
    CHECK(ed.on_key("ESCAPE"));
    CHECK(!ed.is_open() && close_count >= 1);

    // 4. Verify status-effect notices route top-left and obey independent hide_status_notices toggle
    {
        giltui::HudScreen hud;
        giltui::HudSnapshot hs{};
        hs.in_level = 1;
        hs.health = 100; hs.max_health = 100; hs.blood = 10; hs.max_blood = 10;
        giltui::SubtitleView sv{};
        sv.count = 2;
        std::snprintf(sv.lines[0].text, sizeof(sv.lines[0].text), "Lurking: Obfuscate Timer Paused");
        sv.lines[0].alpha = 1.0f;
        std::snprintf(sv.lines[1].text, sizeof(sv.lines[1].text), "Game Saved");
        sv.lines[1].alpha = 1.0f;
        hud.set_subtitles(sv);
        hud.set_hide_status_notices(false);
        canvas.begin_frame(vp);
        hud.update_and_draw(canvas, hs, 0.016f, false, false);
        canvas.end_frame();
        CHECK(mock.elements.count("hud.sys0.t") == 1 && mock.elements["hud.sys0.t"].text == "Lurking: Obfuscate Timer Paused");
        CHECK(mock.elements.count("hud.sys1.t") == 1 && mock.elements["hud.sys1.t"].text == "Game Saved");
        CHECK(mock.elements.count("hud.sub0.t") == 0);

        hud.set_hide_status_notices(true);
        canvas.begin_frame(vp);
        hud.update_and_draw(canvas, hs, 0.016f, false, false);
        canvas.end_frame();
        CHECK(mock.elements.count("hud.sys0.t") == 1 && mock.elements["hud.sys0.t"].text == "Game Saved");
        CHECK(mock.elements.count("hud.sys1.t") == 0);
    }

    // 5. Verify horizontal & vertical flip in LayoutConfig, LayoutEditor, and flipped Vitals rendering
    {
        giltui::LayoutConfig fcfg;
        fcfg.get(giltui::LayoutSlot::Vitals).flip_x = true;
        fcfg.get(giltui::LayoutSlot::Vitals).flip_y = true;
        const std::string fini = fcfg.serialize_ini();
        giltui::LayoutConfig fparsed;
        CHECK(fparsed.parse_ini(fini));
        CHECK(fparsed.get(giltui::LayoutSlot::Vitals).flip_x && fparsed.get(giltui::LayoutSlot::Vitals).flip_y);
        CHECK(!fparsed.get(giltui::LayoutSlot::Vitals).is_default());

        ed.open(giltui::LayoutMode::Hud, tmp_loader.wstring(), true);
        canvas.begin_frame(vp);
        ed.draw(canvas, 0.016f, 0.5f, 0.5f, false);
        canvas.end_frame();
        CHECK(mock.elements.count("le.fliph") == 1 && mock.elements.count("le.flipv") == 1);
        CHECK(!ecfg.get(giltui::LayoutSlot::Vitals).flip_x);
        CHECK(ed.on_hud_click("le.fliph", "MOUSE1", 0.5f, 0.95f));
        CHECK(ecfg.get(giltui::LayoutSlot::Vitals).flip_x);
        CHECK(ed.on_key("v"));
        CHECK(ecfg.get(giltui::LayoutSlot::Vitals).flip_y);
        canvas.begin_frame(vp);
        ed.draw(canvas, 0.016f, 0.5f, 0.5f, false);
        canvas.end_frame();
        CHECK(mock.elements.count("hud.hp.hs") == 1 && mock.elements.count("hud.bp.hs") == 1);
        // When Vitals is flipped vertically, Blood sits above Health (smaller y).
        CHECK(mock.elements["hud.bp.hs"].y < mock.elements["hud.hp.hs"].y);
        // When Vitals is flipped horizontally, shorter Blood vial right-aligns with Health vial.
        CHECK(mock.elements["hud.bp.hs"].x > mock.elements["hud.hp.hs"].x);

        // Verify right-side elements (Toasts) can be dragged all the way to the very left edge (x == 0)
        ed.on_hud_click("le.box.3", "MOUSE1", 0.90f, 0.08f);
        canvas.begin_frame(vp);
        ed.draw(canvas, 0.016f, 0.02f, 0.08f, true);
        canvas.end_frame();
        const auto tr_left = giltui::layout_slot_rect(giltui::LayoutSlot::Toasts, vp, ecfg);
        CHECK(tr_left.x >= -0.002f && tr_left.x <= 0.01f);
        canvas.begin_frame(vp);
        ed.draw(canvas, 0.016f, 0.02f, 0.08f, false);
        canvas.end_frame();
        CHECK(ed.on_key("ESCAPE"));
    }

    // 6. Verify MenuSuite show_item_descriptions toggle hides detail card description cleanly
    {
        giltui::MenuSuite ms_ui;
        ms_ui.init(&host, nullptr, nullptr);
        auto msnap = std::make_unique<giltui::MenuSnapshot>();
        msnap->health = 100; msnap->max_health = 100; msnap->blood = 10; msnap->max_blood = 10;
        msnap->item_count = 1;
        std::snprintf(msnap->items[0].classname, sizeof(msnap->items[0].classname), "item_w_tire_iron");
        msnap->items[0].count = 1;
        ms_ui.apply_snapshot(*msnap);
        ms_ui.set_open_for_preview(giltui::MenuTab::Inventory);

        ms_ui.set_show_item_descriptions(true);
        canvas.begin_frame(vp);
        ms_ui.update_and_draw(canvas, 0.016f);
        canvas.end_frame();
        CHECK(mock.elements.count("ms.ins.ds") == 1);

        ms_ui.set_show_item_descriptions(false);
        canvas.begin_frame(vp);
        ms_ui.update_and_draw(canvas, 0.016f);
        canvas.end_frame();
        CHECK(mock.elements.count("ms.ins.ds") == 0);
    }

    // 7. Verify Dynamic HUD hides vitals & weapon/discipline when sheathed out of combat (keeping toasts)
    //    and "EXECUTE" prompt appears below target underline during stealth kill opportunity
    {
        giltui::HudScreen dhud;
        dhud.set_dynamic_hud(true);
        giltui::HudSnapshot hs{};
        hs.in_level = 1;
        hs.health = 100; hs.max_health = 100; hs.blood = 10; hs.max_blood = 10;
        std::snprintf(hs.weapon_class, sizeof(hs.weapon_class), "item_w_unarmed");
        std::snprintf(hs.selected_disc, sizeof(hs.selected_disc), "potence");
        hs.selected_disc_level = 2;
        hs.combat_state = static_cast<int32_t>(giltui::CombatState::Normal);
        std::snprintf(hs.look_target, sizeof(hs.look_target), "Male Asylum Patron");

        giltui::HudToastMsg tm{};
        tm.kind = static_cast<int32_t>(giltui::ToastKind::Item);
        std::snprintf(tm.title, sizeof(tm.title), "Acquired");
        std::snprintf(tm.detail, sizeof(tm.detail), "Lockpick");
        dhud.push_toast(tm);

        dhud.set_interactable(true, true);
        for (int i = 0; i < 60; ++i) {
            canvas.begin_frame(vp);
            dhud.update_and_draw(canvas, hs, 0.05f, false, false);
            canvas.end_frame();
        }
        // Sheathed & out of combat: Health, Blood, Weapon, Discipline hidden; toast & EXECUTE visible.
        CHECK(dhud.dynamic_hud_alpha() <= 0.005f);
        CHECK(mock.elements.count("hud.hp.hs") == 0 && mock.elements.count("hud.bp.hs") == 0);
        CHECK(mock.elements.count("hud.disc.bk") == 0);
        CHECK(mock.elements.count("hud.ts0.t") == 1);
        CHECK(mock.elements.count("hud.tgt.ex") == 1 && mock.elements["hud.tgt.ex"].text == "EXECUTE");
        CHECK(mock.elements.count("hud.tgt.nm") == 1 && mock.elements["hud.tgt.ex"].y > mock.elements["hud.tgt.nm"].y);

        // Draw weapon -> Dynamic HUD fades back in; clear stealth_kill -> EXECUTE fades away
        std::snprintf(hs.weapon_class, sizeof(hs.weapon_class), "item_w_thirtyeight");
        dhud.set_interactable(false, false);
        for (int i = 0; i < 40; ++i) {
            canvas.begin_frame(vp);
            dhud.update_and_draw(canvas, hs, 0.05f, false, false);
            canvas.end_frame();
        }
        CHECK(dhud.dynamic_hud_alpha() > 0.95f);
        CHECK(mock.elements.count("hud.hp.hs") == 1 && mock.elements.count("hud.bp.hs") == 1);
        CHECK(mock.elements.count("hud.disc.bk") == 1);
        CHECK(mock.elements.count("hud.tgt.ex") == 0);

        // Dynamic HUD crosshair: hidden when sheathed/un-crouched/no target; visible on interactable, NPC, or stealth
        std::snprintf(hs.weapon_class, sizeof(hs.weapon_class), "item_w_unarmed");
        hs.look_target[0] = '\0';
        hs.crouched = 0;
        dhud.set_interactable(false, false, false);
        for (int i = 0; i < 60; ++i) {
            canvas.begin_frame(vp);
            dhud.update_and_draw(canvas, hs, 0.05f, false, false);
            canvas.end_frame();
        }
        CHECK(dhud.crosshair_alpha() <= 0.005f && mock.elements.count("hud.xh") == 0);

        // Pointing at interactable -> crosshair appears
        dhud.set_interactable(true, false, false);
        for (int i = 0; i < 20; ++i) {
            canvas.begin_frame(vp);
            dhud.update_and_draw(canvas, hs, 0.05f, false, false);
            canvas.end_frame();
        }
        CHECK(dhud.crosshair_alpha() > 0.9f && mock.elements.count("hud.xh") == 1);

        // Pointing at NPC (talk target) -> crosshair stays visible
        dhud.set_interactable(false, false, true);
        canvas.begin_frame(vp); dhud.update_and_draw(canvas, hs, 0.05f, false, false); canvas.end_frame();
        CHECK(dhud.crosshair_alpha() > 0.9f && mock.elements.count("hud.xh") == 1);

        // Crouched in stealth -> crosshair stays visible
        dhud.set_interactable(false, false, false);
        hs.crouched = 1;
        canvas.begin_frame(vp); dhud.update_and_draw(canvas, hs, 0.05f, false, false); canvas.end_frame();
        CHECK(dhud.crosshair_alpha() > 0.9f && mock.elements.count("hud.xh") == 1);

        // Granular Dynamic HUD toggles: hide bars ON, hide combat OFF, hide crosshair ON with xh_stealth OFF
        giltui::DynamicHudConfig gcfg{};
        gcfg.enabled = true;
        gcfg.hide_bars = true;
        gcfg.hide_combat = false;
        gcfg.hide_crosshair = true;
        gcfg.xh_stealth = false;
        dhud.set_dynamic_hud_config(gcfg);
        for (int i = 0; i < 60; ++i) {
            canvas.begin_frame(vp);
            dhud.update_and_draw(canvas, hs, 0.05f, false, false);
            canvas.end_frame();
        }
        CHECK(dhud.dynamic_bars_alpha() <= 0.005f && mock.elements.count("hud.hp.hs") == 0);
        CHECK(dhud.dynamic_combat_alpha() > 0.95f && mock.elements.count("hud.disc.bk") == 1);
        CHECK(dhud.crosshair_alpha() <= 0.005f && mock.elements.count("hud.xh") == 0);
    }

    // 8. Verify mod/giltui/mcm.json exposes organized Dynamic HUD tab, Pickup Info tab (with granular toggles), Layout Editor, etc.
    {
        std::ifstream f("mod/giltui/mcm.json");
        std::stringstream ss;
        ss << f.rdbuf();
        giltui::McmMod mod;
        CHECK(giltui::mcm_parse_schema_json(ss.str(), "", mod));
        bool has_page = false, has_hud = false, has_inv = false, has_ql = false, has_preset = false,
             has_hide_status = false, has_item_desc = false, has_dyn_page = false, has_dyn_master = false,
             has_pickup_page = false, has_pickup_master = false;
        int dyn_sub_on = 0, pickup_sub_on = 0, pickup_sub_off = 0, pickup_headers = 0;
        bool has_pickup_interact_off = false, has_pickup_grab_off = false;
        for (const auto& pg : mod.pages) {
            if (pg.name == "Dynamic HUD") {
                has_dyn_page = true;
                for (const auto& c : pg.controls) {
                    if (c.section == "HUD" && c.key == "dynamic_hud" && c.default_value == "0") has_dyn_master = true;
                    if (c.section == "HUD" && c.key.rfind("dynamic_", 0) == 0 && c.key != "dynamic_hud" && c.default_value == "1") {
                        ++dyn_sub_on;
                    }
                }
            }
            if (pg.name == "Pickup Info") {
                has_pickup_page = true;
                for (const auto& c : pg.controls) {
                    if (c.kind == giltui::McmKind::Header) ++pickup_headers;
                    if (c.section == "HUD" && c.key == "pickup_info" && c.default_value == "1") has_pickup_master = true;
                    if (c.section == "HUD" && c.key == "pickup_show_interact" && c.default_value == "0") has_pickup_interact_off = true;
                    if (c.section == "HUD" && c.key == "pickup_show_grab" && c.default_value == "0") has_pickup_grab_off = true;
                    if (c.section == "HUD" && c.key.rfind("pickup_show_", 0) == 0) {
                        if (c.default_value == "1") ++pickup_sub_on;
                        else if (c.default_value == "0") ++pickup_sub_off;
                    }
                }
            }
            if (pg.name == "Layout Editor") {
                has_page = true;
                for (const auto& c : pg.controls) {
                    if (c.command == "giltui_layout hud") has_hud = true;
                    if (c.command == "giltui_layout inventory") has_inv = true;
                    if (c.command == "giltui_layout quickloot") has_ql = true;
                    if (c.section == "Layout" && c.key == "preset") has_preset = true;
                }
            }
            for (const auto& c : pg.controls) {
                if (c.section == "HUD" && c.key == "hide_status_notices") has_hide_status = true;
                if (c.section == "Menu" && c.key == "show_item_descriptions") has_item_desc = true;
            }
        }
        CHECK(has_page && has_hud && has_inv && has_ql && has_preset && has_hide_status && has_item_desc);
        CHECK(has_dyn_page && has_dyn_master && dyn_sub_on == 6);
        CHECK(has_pickup_page && has_pickup_master && has_pickup_interact_off && has_pickup_grab_off &&
              pickup_sub_on == 6 && pickup_sub_off == 2 && pickup_headers >= 3);
    }

    // 9. World Pickup & Interactable Info: skill book / occult metadata parsing + granular HUD prompt toggles
    {
        giltui::MenuCatalog pcat;
        giltui::ItemCatalogMeta book;
        book.classname = "item_p_research_hg_firearms";
        pcat.parse_item_vdata(
            "WeaponData {\n"
            "  \"printname\" \"Art of the Quick-Draw\"\n"
            "  \"item_worth\" \"70\"\n"
            "  \"knowledge_min\" \"9\"\n"
            "  \"upgrade_ability\" \"firearms\"\n"
            "}\n", book);
        CHECK(book.upgrade_ability == "firearms" && book.knowledge_min == 9 && book.worth == 70);

        giltui::ItemCatalogMeta occ;
        occ.classname = "item_p_occult_dexterity";
        pcat.parse_item_vdata(
            "WeaponData {\n"
            "  \"printname\" \"Fae Charm\"\n"
            "  \"item_worth\" \"300\"\n"
            "  \"occult_power\" \"Dexterity\"\n"
            "}\n", occ);
        CHECK(occ.occult_power == "Dexterity" && occ.worth == 300);

        giltui::HudScreen phud;
        phud.reset();
        giltui::HudSnapshot hs{};
        hs.in_level = 1;
        hs.health = 100; hs.max_health = 100;
        hs.blood = 10; hs.max_blood = 15;
        giltui::PickupPromptView pkv;
        pkv.active = true;
        pkv.is_item = true;
        pkv.key_label = "E";
        pkv.action_verb = "Take";
        pkv.name = "Art of the Quick-Draw";
        pkv.worth = 70;
        pkv.stat2_label = "RESEARCH";
        pkv.stat2_value = "9";
        pkv.skill_book = "FIREARMS";
        pkv.category = "SKILL BOOK";
        pkv.is_read = true;
        phud.set_pickup_prompt(pkv);

        for (int i = 0; i < 20; ++i) {
            canvas.begin_frame(vp);
            phud.update_and_draw(canvas, hs, 0.05f, false, false);
            canvas.end_frame();
        }
        CHECK(phud.pickup_prompt_alpha() > 0.9f);
        CHECK(mock.elements.count("hud.pk.kc") == 1 && mock.elements.count("hud.pk.nm") == 1);
        CHECK(mock.elements.count("hud.pk.rl.d") == 1 && mock.elements.count("hud.pk.d1") == 1);
        CHECK(mock.elements["hud.pk.nm"].text == "Art of the Quick-Draw");
        // Verify read eye icon polygon + iris + pupil are drawn when show_status is on
        bool found_eye = false;
        for (const auto& kv : mock.elements) {
            if (kv.first.find("hud.pk.s") == 0 && kv.first.find(".eo") != std::string::npos) found_eye = true;
        }
        CHECK(found_eye);

        // Verify OWNED status renders as a distinct framed pill badge (.bg)
        pkv.is_owned = true;
        phud.set_pickup_prompt(pkv);
        canvas.begin_frame(vp);
        phud.update_and_draw(canvas, hs, 0.05f, false, false);
        canvas.end_frame();
        bool found_pill = false;
        for (const auto& kv : mock.elements) {
            if (kv.first.find("hud.pk.s") == 0 && kv.first.find(".bg") != std::string::npos) found_pill = true;
        }
        CHECK(found_pill);

        // Granular name-only mode: disable action, rule, value, stats, category, status -> only name remains
        giltui::PickupPromptConfig pcfg{};
        pcfg.enabled = true;
        pcfg.show_action = false;
        pcfg.show_rule = false;
        pcfg.show_value = false;
        pcfg.show_stats = false;
        pcfg.show_category = false;
        pcfg.show_status = false;
        phud.set_pickup_prompt_config(pcfg);
        canvas.begin_frame(vp);
        phud.update_and_draw(canvas, hs, 0.05f, false, false);
        canvas.end_frame();
        CHECK(mock.elements.count("hud.pk.nm") == 1);
        CHECK(mock.elements.count("hud.pk.kc") == 0 && mock.elements.count("hud.pk.rl.d") == 0);
        CHECK(mock.elements.count("hud.pk.s0.l") == 0 && mock.elements.count("hud.pk.s0.t") == 0);

        // Master toggle OFF hides prompt completely
        pcfg.enabled = false;
        phud.set_pickup_prompt_config(pcfg);
        for (int i = 0; i < 40; ++i) {
            canvas.begin_frame(vp);
            phud.update_and_draw(canvas, hs, 0.05f, false, false);
            canvas.end_frame();
        }
        CHECK(phud.pickup_prompt_alpha() <= 0.005f && mock.elements.count("hud.pk.nm") == 0);

        // Action-only world interactables & separate grabbable props toggle (both default OFF; no "Object"/"Door" line)
        giltui::PickupPromptConfig wcfg{};
        CHECK(!wcfg.show_interact && !wcfg.show_grab);
        phud.set_pickup_prompt_config(wcfg);

        giltui::PickupPromptView grabv;
        grabv.active = true;
        grabv.is_item = false;
        grabv.is_grab = true;
        grabv.key_label = "E";
        grabv.action_verb = "Grab";
        grabv.name.clear();
        phud.set_pickup_prompt(grabv);
        for (int i = 0; i < 12; ++i) {
            canvas.begin_frame(vp); phud.update_and_draw(canvas, hs, 0.05f, false, false); canvas.end_frame();
        }
        CHECK(phud.pickup_prompt_alpha() <= 0.005f); // hidden by default

        // Enabling show_interact does NOT enable grabbable props (independent toggle)
        wcfg.show_interact = true;
        wcfg.show_grab = false;
        phud.set_pickup_prompt_config(wcfg);
        for (int i = 0; i < 12; ++i) {
            canvas.begin_frame(vp); phud.update_and_draw(canvas, hs, 0.05f, false, false); canvas.end_frame();
        }
        CHECK(phud.pickup_prompt_alpha() <= 0.005f);

        // Enabling show_grab shows ONLY "[E] Grab" with zero "Object" second line or divider
        wcfg.show_grab = true;
        phud.set_pickup_prompt_config(wcfg);
        for (int i = 0; i < 20; ++i) {
            canvas.begin_frame(vp); phud.update_and_draw(canvas, hs, 0.05f, false, false); canvas.end_frame();
        }
        CHECK(phud.pickup_prompt_alpha() > 0.9f);
        CHECK(mock.elements.count("hud.pk.kc") == 1 && mock.elements.count("hud.pk.v") == 1 && mock.elements["hud.pk.v"].text == "Grab");
        CHECK(mock.elements.count("hud.pk.nm") == 0 && mock.elements.count("hud.pk.rl.d") == 0);
    }

    // 10. Stylized Dialogue Fonts: default OFF, hides discipline text labels (keeping diamonds), deep matching colors
    {
        std::ifstream f("mod/giltui/mcm.json");
        std::stringstream ss;
        ss << f.rdbuf();
        giltui::McmMod mod;
        CHECK(giltui::mcm_parse_schema_json(ss.str(), "", mod));
        bool found_stylized = false;
        for (const auto& pg : mod.pages) {
            for (const auto& c : pg.controls) {
                if (c.section == "Dialogue" && c.key == "stylized_fonts" && c.default_value == "0") {
                    found_stylized = true;
                }
            }
        }
        CHECK(found_stylized);

        giltui::DialogPanel dp;
        CHECK(!dp.stylized_fonts());
        giltui::DialogView dv;
        dv.active = true;
        dv.replies_shown = true;
        dv.npc_text = "Now who the hell are you?";
        dv.reply_count = 4;
        dv.replies[0] = "With me at your side you may have a chance.";
        dv.reply_kind[0] = BLSE_DIALOG_REPLY_PRESENCE;
        dv.reply_level[0] = 1;
        dv.replies[1] = "No, but if SWAT comes, they'll drive the gunmen down here.";
        dv.reply_kind[1] = BLSE_DIALOG_REPLY_PERSUASION;
        dv.replies[2] = "Most men don't fear me until it's far too late.";
        dv.reply_kind[2] = BLSE_DIALOG_REPLY_SEDUCTION;
        dv.replies[3] = "Maybe I am. And maybe my fun isn't over just yet....";
        dv.reply_kind[3] = BLSE_DIALOG_REPLY_INTIMIDATION;

        dp.set_stylized_fonts(true);
        for (int i = 0; i < 12; ++i) {
            canvas.begin_frame(vp);
            dp.update_and_draw(canvas, dv, 0.05f);
            canvas.end_frame();
        }
        CHECK(mock.elements["dlg.r0.t"].face == giltui::theme::kFontDlgPresence);
        CHECK(mock.elements["dlg.r1.t"].face == giltui::theme::kFontTextPrimary &&
              (mock.elements["dlg.r1.t"].flags & BLSE_FONT_ITALIC) != 0);
        CHECK(mock.elements["dlg.r2.t"].face == giltui::theme::kFontDlgSeduction);
        CHECK(mock.elements["dlg.r3.t"].face == giltui::theme::kFontDlgIntimidation);
        // Discipline/skill text labels hidden when stylized fonts are ON; specialty diamond sits on the RIGHT
        // and all reply lines stay flush-left aligned.
        CHECK(mock.elements.count("dlg.r0.tg") == 0 && mock.elements.count("dlg.r1.tg") == 0 &&
              mock.elements.count("dlg.r2.tg") == 0 && mock.elements.count("dlg.r3.tg") == 0);
        CHECK(mock.elements.count("dlg.r0.p0") == 1 && !mock.elements["dlg.r0.p0"].pts.empty());
        CHECK(std::fabs(mock.elements["dlg.r0.t"].x - mock.elements["dlg.r1.t"].x) < 0.0005f);
        CHECK(mock.elements["dlg.r0.p0"].pts[0] > mock.elements["dlg.r0.t"].x);
        // Deep reply color matches the diamond's deep color exactly (no bone washout)
        CHECK(mock.elements["dlg.r0.t"].color == mock.elements["dlg.r0.p0"].color);

        // Dominate & Malkavian replies use GiltUI Dominate / GiltUI Madness
        dv.malkavian = true;
        dv.reply_kind[0] = BLSE_DIALOG_REPLY_DOMINATE;
        dv.reply_kind[1] = BLSE_DIALOG_REPLY_DEMENTATION;
        dv.reply_kind[2] = BLSE_DIALOG_REPLY_NORMAL;
        for (int i = 0; i < 12; ++i) {
            canvas.begin_frame(vp);
            dp.update_and_draw(canvas, dv, 0.05f);
            canvas.end_frame();
        }
        CHECK(mock.elements["dlg.r0.t"].face == giltui::theme::kFontDlgDominate);
        CHECK(mock.elements["dlg.r1.t"].face == giltui::theme::kFontDlgMadness);
        CHECK(mock.elements["dlg.r2.t"].face == giltui::theme::kFontDlgMadness);

        // Toggle OFF -> uniform GiltUI Text (italic for Malkavian) & discipline tags return
        dp.set_stylized_fonts(false);
        for (int i = 0; i < 4; ++i) {
            canvas.begin_frame(vp);
            dp.update_and_draw(canvas, dv, 0.05f);
            canvas.end_frame();
        }
        CHECK(mock.elements["dlg.r0.t"].face == giltui::theme::kFontTextPrimary);
        CHECK(mock.elements["dlg.r1.t"].face == giltui::theme::kFontTextPrimary);
        CHECK(mock.elements["dlg.r2.t"].face == giltui::theme::kFontTextPrimary &&
              (mock.elements["dlg.r2.t"].flags & BLSE_FONT_ITALIC) != 0);
        CHECK(mock.elements["dlg.r3.t"].face == giltui::theme::kFontTextPrimary);
        CHECK(mock.elements.count("dlg.r0.tg") == 1 && mock.elements.count("dlg.r1.tg") == 1);
    }

    // 11. NPC look-target nameplate distance cap (~180 units) with live frame re-evaluation
    {
        struct PosMock {
            float player[3] = {0.0f, 0.0f, 0.0f};
            float npc[3] = {300.0f, 0.0f, 0.0f};
        } pm;
        BLSE_HostAPI dhost{};
        dhost.struct_size = sizeof(dhost);
        dhost.context = &pm;
        dhost.entity_position = [](void* ctx, uint32_t ent, float* out) -> int {
            auto* p = static_cast<PosMock*>(ctx);
            if (!out) return 0;
            const float* src = (ent == 1u) ? p->player : (ent == 42u ? p->npc : nullptr);
            if (!src) return 0;
            out[0] = src[0]; out[1] = src[1]; out[2] = src[2];
            return 1;
        };
        giltui::WorldStateBridge wb;
        wb.init(&dhost, BLSE_SPLIT_NONE, nullptr);
        const char lvl[] = "sp_tutorial_1";
        wb.handle_level_init(lvl, sizeof(lvl));

        // Jack at 300 units down a hallway -> hidden.
        const char tgt[] = "npc_VVampire\0Jack\0" "42";
        wb.handle_look_target_changed(tgt, sizeof(tgt));
        CHECK(wb.snapshot().look_target[0] == '\0');

        // Walk closer to 140 units -> nameplate appears.
        pm.npc[0] = 140.0f;
        wb.on_world_frame(0.016f);
        CHECK(std::strcmp(wb.snapshot().look_target, "Jack") == 0);

        // Back away to 220 units -> nameplate disappears.
        pm.npc[0] = 220.0f;
        wb.on_world_frame(0.016f);
        CHECK(wb.snapshot().look_target[0] == '\0');
    }
}

void test_performance_optimizations() {
    // 0. A box BLSE refused at first gets its layer and corners once BLSE takes it
    {
        MockHostState mock;
        BLSE_HostAPI host = make_mock_host(mock);
        giltui::UiCanvas canvas;
        canvas.attach(&host);
        giltui::UiViewport vp{1920, 1080};
        mock.refuse_boxes = true;
        canvas.begin_frame(vp);
        canvas.box("perf.rf", 0.2f, 0.2f, 0.1f, 0.1f, 0x111111FFu, 0, 77, 0.005f);
        canvas.end_frame();
        CHECK(mock.elements.count("perf.rf") == 0);
        mock.refuse_boxes = false;
        canvas.begin_frame(vp);
        canvas.box("perf.rf", 0.3f, 0.2f, 0.1f, 0.1f, 0x111111FFu, 0, 77, 0.005f);
        canvas.end_frame();
        CHECK(mock.elements.count("perf.rf") == 1 && mock.elements["perf.rf"].z == 77);
    }
    // 0b. Subtitles stay right while many different lines pass through (the cache of cleaned lines is trimmed)
    {
        MockHostState mock;
        BLSE_HostAPI host = make_mock_host(mock);
        giltui::UiCanvas canvas;
        canvas.attach(&host);
        giltui::HudScreen hud;
        giltui::HudSnapshot snap{};
        snap.in_level = 1; snap.health = 100; snap.max_health = 100; snap.blood = 10; snap.max_blood = 10;
        giltui::UiViewport vp{1920, 1080};
        int wrong = 0;
        for (int k = 2; k < 80; ++k) {
            giltui::SubtitleView sv{};
            sv.count = 3;
            for (int i = 0; i < 3; ++i) {
                std::snprintf(sv.lines[i].text, sizeof(sv.lines[i].text), "Voice%d: line number %d", k - 2 + i, k - 2 + i);
                sv.lines[i].alpha = 1.0f;
            }
            hud.set_subtitles(sv);
            canvas.begin_frame(vp);
            hud.update_and_draw(canvas, snap, 0.016f);
            canvas.end_frame();
            for (int i = 0; i < 3; ++i) {
                const std::string id = "hud.sub" + std::to_string(i) + ".t";
                bool found = false;
                for (int j = 0; j < 3; ++j) {
                    const std::string other = "hud.sub" + std::to_string(j) + ".t";
                    if (mock.elements.count(other) && mock.elements[other].text == sv.lines[i].text) found = true;
                }
                if (!found) ++wrong;
            }
        }
        CHECK(wrong == 0);
    }

    // 1. Binary search lookup tables (first, middle, tricky ASCII '_' vs letters/digits, last, missing)
    CHECK(giltui::find_weapon_meta("item_w_avamp_blade") != nullptr);
    CHECK(giltui::find_weapon_meta("item_w_rem_m_700_bach") != nullptr);
    CHECK(giltui::find_weapon_meta("item_w_remington_m_700") != nullptr);
    CHECK(giltui::find_weapon_meta("item_w_tzimisce2_claw") != nullptr);
    CHECK(giltui::find_weapon_meta("item_w_tzimisce_melee") != nullptr);
    CHECK(giltui::find_weapon_meta("item_w_zombie_fists") != nullptr);
    CHECK(giltui::find_weapon_meta("item_w_nonexistent") == nullptr);
    CHECK(giltui::find_discipline_meta("animalism") != nullptr);
    CHECK(giltui::find_discipline_meta("celerity") != nullptr);
    CHECK(giltui::find_discipline_meta("thaumaturgy") != nullptr);
    CHECK(giltui::find_discipline_meta("unknown_disc") == nullptr);
    CHECK(giltui::find_weapon_bounds("item_w_avamp_blade") != nullptr);
    CHECK(giltui::find_weapon_bounds("item_w_rem_m_700_bach") != nullptr);
    CHECK(giltui::find_weapon_bounds("item_w_remington_m_700") != nullptr);
    CHECK(giltui::find_weapon_bounds("item_w_zombie_fists") != nullptr);
    CHECK(giltui::find_weapon_bounds("item_w_nonexistent") == nullptr);

    // 2. UiCanvas secondary property diffing, UV-only sprite fast path, and measure_text cache
    {
        MockHostState mock;
        BLSE_HostAPI host = make_mock_host(mock);
        giltui::UiCanvas canvas;
        canvas.attach(&host);
        giltui::UiViewport vp{1920, 1080};

        canvas.begin_frame(vp);
        canvas.sprite("perf.sp", "materials/giltui/hud/vial_rim.png", 0.1f, 0.2f, 0.3f, 0.05f, 0xFFFFFFFFu, 15, 0.0f, false, 0.0f, 0.0f, 0.5f, 1.0f);
        canvas.text("perf.tx", "BLOODLINES", 0.5f, 0.5f, 0xEAE0CCFFu, 24, "Cinzel", 700, 0, 1, 1, 20);
        canvas.box("perf.bx", 0.2f, 0.2f, 0.1f, 0.1f, 0x111111FFu, 0xC9A35CFFu, 10, 0.005f);
        canvas.end_frame();
        CHECK(mock.sprite_calls == 1);
        CHECK(mock.set_calls == 1);
        CHECK(mock.box_calls == 1);

        // Steady-state frame: zero BLSE calls
        const int sp0 = mock.sprite_calls, tx0 = mock.set_calls, bx0 = mock.box_calls;
        const int z0 = mock.z_calls, f0 = mock.font_calls, c0 = mock.clip_calls, u0 = mock.uv_calls;
        canvas.begin_frame(vp);
        canvas.sprite("perf.sp", "materials/giltui/hud/vial_rim.png", 0.1f, 0.2f, 0.3f, 0.05f, 0xFFFFFFFFu, 15, 0.0f, false, 0.0f, 0.0f, 0.5f, 1.0f);
        canvas.text("perf.tx", "BLOODLINES", 0.5f, 0.5f, 0xEAE0CCFFu, 24, "Cinzel", 700, 0, 1, 1, 20);
        canvas.box("perf.bx", 0.2f, 0.2f, 0.1f, 0.1f, 0x111111FFu, 0xC9A35CFFu, 10, 0.005f);
        canvas.end_frame();
        CHECK(mock.sprite_calls == sp0 && mock.set_calls == tx0 && mock.box_calls == bx0);
        CHECK(mock.z_calls == z0 && mock.font_calls == f0 && mock.clip_calls == c0 && mock.uv_calls == u0);

        // UV-only sprite change: calls hud_sprite_uv ONLY (skips hud_sprite, hud_z, hud_clip)
        canvas.begin_frame(vp);
        canvas.sprite("perf.sp", "materials/giltui/hud/vial_rim.png", 0.1f, 0.2f, 0.3f, 0.05f, 0xFFFFFFFFu, 15, 0.0f, false, 0.1f, 0.0f, 0.6f, 1.0f);
        canvas.text("perf.tx", "BLOODLINES", 0.5f, 0.5f, 0xEAE0CCFFu, 24, "Cinzel", 700, 0, 1, 1, 20);
        canvas.box("perf.bx", 0.2f, 0.2f, 0.1f, 0.1f, 0x111111FFu, 0xC9A35CFFu, 10, 0.005f);
        canvas.end_frame();
        CHECK(mock.sprite_calls == sp0);
        CHECK(mock.z_calls == z0);
        CHECK(mock.clip_calls == c0);
        CHECK(mock.uv_calls == u0 + 1);
        CHECK(std::fabs(mock.elements["perf.sp"].u0 - 0.1f) < 0.0001f);

        // measure_text cache hit + viewport resize invalidation
        mock.measure_calls = 0;
        float mw = 0.0f, mh = 0.0f;
        CHECK(canvas.measure_text("BLOODLINES", 24, "Cinzel", 700, 0, mw, mh));
        CHECK(mock.measure_calls == 1);
        for (int i = 0; i < 64; ++i) {
            float w2 = 0.0f, h2 = 0.0f;
            CHECK(canvas.measure_text("BLOODLINES", 24, "Cinzel", 700, 0, w2, h2));
            CHECK(w2 == mw && h2 == mh);
        }
        CHECK(mock.measure_calls == 1);
        canvas.begin_frame(giltui::UiViewport{1280, 720});
        CHECK(canvas.measure_text("BLOODLINES", 24, "Cinzel", 700, 0, mw, mh));
        canvas.end_frame();
        CHECK(mock.measure_calls == 2);
    }

    // 3. Steady-state HUD: zero vial scissor clips, zero bubble hud_remove churn across 180 frames, fast frame time
    {
        MockHostState mock;
        BLSE_HostAPI host = make_mock_host(mock);
        giltui::UiCanvas canvas;
        canvas.attach(&host);
        giltui::HudScreen hud;
        giltui::HudSnapshot snap{};
        snap.in_level = 1;
        snap.health = 100; snap.max_health = 100;
        snap.blood = 10; snap.max_blood = 15;
        snap.humanity = 7;
        std::snprintf(snap.weapon_class, sizeof(snap.weapon_class), "item_w_ithaca_m_37");
        std::snprintf(snap.weapon_name, sizeof(snap.weapon_name), "Ithaca M37");
        snap.ammo_clip = 5; snap.ammo_mag_size = 5; snap.ammo_reserve = 20;
        std::snprintf(snap.selected_disc, sizeof(snap.selected_disc), "celerity");
        snap.selected_disc_level = 2;
        giltui::UiViewport vp{1920, 1080};

        // Warm into calm state
        for (int i = 0; i < 400; ++i) {
            canvas.begin_frame(vp);
            hud.update_and_draw(canvas, snap, 0.02f);
            canvas.end_frame();
        }
        // Verify zero clip rects on vial sprites (UV-cropped instead of SetScissorRect)
        int vial_clips = 0;
        for (const auto& kv : mock.elements) {
            if ((kv.first.rfind("hud.hp.", 0) == 0 || kv.first.rfind("hud.bp.", 0) == 0) && kv.second.clip_on) {
                ++vial_clips;
            }
        }
        CHECK(vial_clips == 0);

        // Measure 300 steady-state calm HUD frames (5 seconds at 60 Hz)
        const int rem_before = mock.remove_calls;
        const int meas_before = mock.measure_calls;
        const int z_before = mock.z_calls;
        const auto t0 = std::chrono::steady_clock::now();
        for (int i = 0; i < 300; ++i) {
            canvas.begin_frame(vp);
            hud.update_and_draw(canvas, snap, 1.0f / 60.0f);
            canvas.end_frame();
        }
        const auto t1 = std::chrono::steady_clock::now();
        const double hud_us = std::chrono::duration<double, std::micro>(t1 - t0).count() / 300.0;
        CHECK(mock.remove_calls == rem_before);
        CHECK(mock.measure_calls == meas_before);
        CHECK(mock.z_calls == z_before);

        // 4. Steady-state MenuSuite Inventory benchmark (100 items, 200 frames)
        giltui::MenuSuite menu;
        menu.init(&host, nullptr, nullptr);
        giltui::MenuSnapshot msnap{};
        msnap.health = 85; msnap.max_health = 100; msnap.blood = 10; msnap.max_blood = 15;
        msnap.money = 500; msnap.xp = 12; msnap.item_count = 100;
        for (int i = 0; i < 100; ++i) {
            std::snprintf(msnap.items[i].classname, sizeof(msnap.items[i].classname), "item_perf_%03d", i);
            msnap.items[i].count = (i % 5) + 1;
            giltui::ItemCatalogMeta m;
            m.classname = msnap.items[i].classname;
            m.display_name = "Gothic Artifact " + std::to_string(i);
            m.type_label = (i % 3 == 0) ? "Firearm" : ((i % 3 == 1) ? "Melee" : "Occult");
            m.category = (i % 3 == 0) ? giltui::ItemCategory::Firearms : ((i % 3 == 1) ? giltui::ItemCategory::Melee : giltui::ItemCategory::Occult);
            m.worth = 25 + i * 7;
            m.dmg_num = (i % 3 != 2) ? (2 + i % 6) : 0;
            menu.catalog().register_item_meta(m);
        }
        menu.apply_snapshot(msnap);
        menu.set_open_for_preview(giltui::MenuTab::Inventory);

        // Warm 2 frames so layout & measure caches populate
        for (int i = 0; i < 2; ++i) {
            canvas.begin_frame(vp);
            menu.update_and_draw(canvas, 1.0f / 60.0f);
            canvas.end_frame();
        }
        const int inv_meas0 = mock.measure_calls;
        const int inv_upd0 = mock.box_calls + mock.set_calls + mock.sprite_calls + mock.line_calls;
        const auto mt0 = std::chrono::steady_clock::now();
        for (int i = 0; i < 200; ++i) {
            canvas.begin_frame(vp);
            menu.update_and_draw(canvas, 1.0f / 60.0f);
            canvas.end_frame();
        }
        const auto mt1 = std::chrono::steady_clock::now();
        const double inv_us = std::chrono::duration<double, std::micro>(mt1 - mt0).count() / 200.0;
        const int inv_upd_delta = (mock.box_calls + mock.set_calls + mock.sprite_calls + mock.line_calls) - inv_upd0;
        CHECK(mock.measure_calls == inv_meas0);
        CHECK(inv_upd_delta == 0);

        // 5. BarterScreen steady-state sync_state + draw benchmark (60 merchant items, 200 frames)
        giltui::BarterScreen barter;
        barter.init(&host, &menu.catalog(), nullptr);
        BLSE_BarterState bst{};
        bst.struct_size = sizeof(bst);
        bst.active = 1;
        bst.mode = BLSE_BARTER_MODE_SHOP;
        bst.target_entity = 77;
        std::snprintf(bst.merchant_name, sizeof(bst.merchant_name), "Trip");
        bst.player_money = 1200;
        bst.merchant_count = 60;
        for (int i = 0; i < 60; ++i) {
            bst.merchant_items[i].entity_index = 100 + i;
            std::snprintf(bst.merchant_items[i].classname, sizeof(bst.merchant_items[i].classname), "item_perf_%03d", i);
            bst.merchant_items[i].price = 30 + i * 5;
            bst.merchant_items[i].count = 1;
            bst.merchant_items[i].flags = BLSE_BARTER_ITEM_CAN_TRADE;
        }
        barter.sync_state(bst);
        // Warm open animation to 1.0
        for (int i = 0; i < 60; ++i) {
            barter.sync_state(bst);
            canvas.begin_frame(vp);
            barter.update_and_draw(canvas, 1.0f / 60.0f);
            canvas.end_frame();
        }
        const int br_meas0 = mock.measure_calls;
        const int br_upd0 = mock.box_calls + mock.set_calls + mock.sprite_calls + mock.line_calls;
        const auto bt0 = std::chrono::steady_clock::now();
        for (int i = 0; i < 200; ++i) {
            barter.sync_state(bst);
            canvas.begin_frame(vp);
            barter.update_and_draw(canvas, 1.0f / 60.0f);
            canvas.end_frame();
        }
        const auto bt1 = std::chrono::steady_clock::now();
        const double br_us = std::chrono::duration<double, std::micro>(bt1 - bt0).count() / 200.0;
        const int br_upd_delta = (mock.box_calls + mock.set_calls + mock.sprite_calls + mock.line_calls) - br_upd0;
        CHECK(mock.measure_calls == br_meas0);
        CHECK(br_upd_delta == 0);

        std::printf("Perf steady-state: HUD=%.1f us/f (0 remove, 0 measure, 0 z), Inv(100)=%.1f us/f (0 host calls), Barter(60)=%.1f us/f (0 host calls)\n",
                    hud_us, inv_us, br_us);
    }
}

// The elements as text, without the order they were made in.
std::string describe(const MockHostState& m) {
    dump_elements_json(m, "build\\kept_groups.tmp");
    std::ifstream f("build\\kept_groups.tmp");
    std::stringstream all;
    all << f.rdbuf();
    std::string t = all.str();
    for (size_t at; (at = t.find("\"order\":")) != std::string::npos;) t.erase(at, t.find(',', at) - at);
    return t;
}

// Composites with unchanged inputs are kept without drawing them again. Whatever happens in between
// (values, resolutions, transforms, elements that come and go), the screen must show what a canvas that
// draws everything from nothing would show.
void test_kept_groups() {
    MockHostState mock;
    BLSE_HostAPI host = make_mock_host(mock);
    giltui::UiCanvas canvas;
    canvas.attach(&host);
    uint32_t seed = 12345;
    auto roll = [&](uint32_t n) { seed = seed * 1664525u + 1013904223u; return (seed >> 8) % n; };
    giltui::VialBarSpec hp, bp;
    hp.housing = &giltui::kHealthHousing;
    bp.housing = &giltui::kBloodHousing;
    hp.x = bp.x = 0.03f; hp.cy = 0.90f; bp.cy = 0.95f; bp.wave_speed = 0.6f; bp.bubbles = 3;
    float sx = 0.1f, sw = 0.3f, shadow_alpha = 1.0f, time = 0.0f, tx = 0.0f;
    bool show_hp = true, show_shadow = true, show_extra = false, moved = false, in_menus = false;
    int width = 1920, height = 1080, kept_frames = 0;
    auto draw = [&](giltui::UiCanvas& c) {
        giltui::UiViewport vp;
        vp.update(width, height);
        c.set_force_in_menus(in_menus);
        c.begin_frame(vp);
        if (moved) c.set_transform(true, 0.0f, 1.0f, tx, 0.0f, 1.2f);
        if (show_hp) c.vial_bar("t.hp", hp);
        if (show_extra) c.box("t.extra", 0.5f, 0.5f, 0.1f, 0.1f, 0xFFFFFFFFu);
        c.vial_bar("t.bp", bp);
        c.set_transform(false, 0, 0, 0, 0, 1.0f);
        if (show_shadow) c.soft_shadow("t.sh", sx, 0.8f, sw, 0.1f, 0.06f, 0.46f, shadow_alpha);
        c.end_frame();
    };
    int compared = 0;
    for (int frame = 0; frame < 1500; ++frame) {
        time += 1.0f / 150.0f;
        hp.time = time;
        bp.time = time + 17.0f;
        switch (roll(40)) {
            case 0: hp.value = hp.trail = static_cast<float>(roll(101)) / 100.0f; break;
            case 1: bp.value = static_cast<float>(roll(101)) / 100.0f; bp.trail = 1.0f; break;
            case 2: show_hp = !show_hp; break;
            case 3: show_shadow = !show_shadow; break;
            case 4: show_extra = !show_extra; break;
            case 5: moved = !moved; break;
            case 6: tx = static_cast<float>(roll(10)) * 0.01f; break;
            case 7: width = roll(2) ? 1920 : 1280; height = width == 1920 ? 1080 : 720; break;
            case 8: hp.pulse = static_cast<float>(roll(3)) * 0.5f; break;
            case 9: hp.flip_x = !hp.flip_x; break;
            case 10: bp.alpha = roll(2) ? 1.0f : 0.7f; break;
            case 11: sw = static_cast<float>(roll(10)) * 0.05f; break;
            case 12: canvas.clear_all(); break;
            case 13: in_menus = !in_menus; break;
            case 14: hp.slosh = static_cast<float>(roll(3)) * 0.5f; break;
            case 15: bp.flip_y = !bp.flip_y; break;
            default: break;
        }
        mock.touched.clear();
        draw(canvas);
        if (canvas.last_frame_updates() == 0) ++kept_frames;
        MockHostState fresh_mock;
        BLSE_HostAPI fresh_host = make_mock_host(fresh_mock);
        giltui::UiCanvas fresh;
        fresh.attach(&fresh_host);
        draw(fresh);
        if (describe(mock) == describe(fresh_mock)) ++compared;
    }
    CHECK(compared == 1500);
    CHECK(kept_frames > 300);  // the fluid moves 60 times a second, the frames come 150 times
    std::printf("Kept groups: %d of 1500 frames compared equal, %d needed no update\n", compared, kept_frames);
    std::remove("build\\kept_groups.tmp");
}

} // namespace

// Texts in other languages: what is found, what stays, and that every file fits the others.
void test_languages() {
    namespace lang = giltui::lang;
    const char kTexts[] =
        "// a comment \"Quest\" \"wrong\"\r\n"
        "Language\r\n{\r\n\t\"name\" \"Deutsch\"\r\n}\r\n"
        "Interface\r\n{\r\n"
        "\t\"Quest\"  \"Auftrag\"\r\n"
        "\t\"Raise to %d: %d XP\"  \"Auf %d steigern: %d EP\"\r\n"
        "\t\"Preset %d\"  \"Vorlage %d\"\r\n"
        "\t\"Sold %s (%s)\"  \"Verkauft: %s (%s)\"\r\n"
        "\t\"SWAT\"  \"Spezialeinheit\"\r\n"
        "\t\"Close\"  \"Schlie\xC3\x9F" "en\"\r\n"
        "\t\"Said\"  \"Er sagte \\\"Ja\\\"\"\r\n"
        "\t\"%d left\"  \"zu wenig\"\r\n"
        "\t\"Untranslated\"  \"\"\r\n"
        "}\r\n"
        "Objectives\r\n{\r\n\t\"Surf | 2\"  \"Finde ihn\"\r\n}\r\n"
        "Items { \"item_g_stake\" \"Ein Pflock\" }\r\n";
    const char kEnglish[] = "Interface\n{\n\"Quest\" \"Quest\"\n\"Loot\" \"Plunder\"\n}\nObjectives\n{\n\"surf|2\" \"Find him\"\n\"surf | 3\" \"Leave\"\n}\n";
    lang::load_texts("german", kEnglish, kTexts);
    const auto tr = [](const char* t) { return lang::tr(std::string(t)); };
    CHECK(tr("Quest") == "Auftrag" && tr("QUEST") == "AUFTRAG" && tr("quest") == "Auftrag");
    CHECK(tr("Raise to 3: 12 XP") == "Auf 3 steigern: 12 EP");
    CHECK(tr("RAISE TO 3:  12 XP") == "AUF 3 STEIGERN: 12 EP");
    CHECK(tr("Preset 2") == "Vorlage 2" && tr("PRESET 2") == "VORLAGE 2");
    CHECK(tr("Quest  \xC2\xB7  Nobody  \xC2\xB7  Preset 1") == "Auftrag  \xC2\xB7  Nobody  \xC2\xB7  Vorlage 1");
    CHECK(tr("SWAT") == "Spezialeinheit"); // the key's own capitals
    CHECK(tr("CLOSE") == "SCHLIESSEN" && tr("Close") == "Schlie\xC3\x9F" "en");
    CHECK(tr("Said") == "Er sagte \"Ja\"");
    CHECK(tr("5 left") == "5 left"); // a translation without its number is not used
    CHECK(tr("Untranslated") == "Untranslated" && tr("Nobody knows") == "Nobody knows" && tr("") == "");
    CHECK(tr("Loot") == "Plunder"); // from the English file
    CHECK(lang::fill("Sold %s (%s)", {"A %s knife", "$5"}) == "Verkauft: A %s knife ($5)");
    CHECK(lang::fill("Not in the file: %s", {"x"}) == "Not in the file: x");
    CHECK(lang::objective("SURF", 2) && *lang::objective("SURF", 2) == "Finde ihn");
    CHECK(lang::objective("surf", 3) && *lang::objective("surf", 3) == "Leave" && !lang::objective("surf", 4));
    CHECK(lang::item("ITEM_G_STAKE") && *lang::item("ITEM_G_STAKE") == "Ein Pflock" && !lang::item("item_x"));
    CHECK(lang::name_in(kTexts) == "Deutsch" && lang::name_in("nothing").empty());
    const uint32_t before = lang::generation();
    lang::load_texts("german", kEnglish, kTexts, false);
    CHECK(lang::generation() != before && !lang::objective("surf", 3)); // a translated game's own text beats English

    // Capitals and spaced letters
    CHECK(lang::upper("Gr\xC3\xBC\xC3\x9F" "e") == "GR\xC3\x9CSSE" && lang::tracked("Quest") == "A U F T R A G");
    CHECK(lang::tracked("\xC3\x84r ab") == "\xC3\x84 R  A B");
    CHECK(lang::lower("\xD0\x9A\xD0\x9E\xD0\xA2") == "\xD0\xBA\xD0\xBE\xD1\x82");
    lang::load_texts("turkish", "", "Interface\n{\n\"Quit\" \"\xC3\x87\xC4\xB1k\xC4\xB1\xC5\x9F i\xC3\xA7in\"\n}\n");
    CHECK(tr("QUIT") == "\xC3\x87IKI\xC5\x9E \xC4\xB0\xC3\x87\xC4\xB0N"); // the small letters i with and without a dot
    lang::load_texts("chinese", "", "Interface\n{\n\"Quest\" \"\xE4\xBB\xBB\xE5\x8A\xA1\"\n}\n");
    CHECK(lang::tracked("Quest") == "\xE4\xBB\xBB\xE5\x8A\xA1");
    CHECK(std::string(lang::face_for(tr("Quest").c_str(), "Cinzel")) == "GiltUI Han");
    lang::set_chinese_font_loader([]() { return false; });
    CHECK(std::string(lang::face_for(tr("Quest").c_str(), "Cinzel")) == "Microsoft YaHei");
    lang::set_chinese_font_loader(nullptr);
    CHECK(std::string(lang::face_for("\xD0\x9A", "Cinzel")) == "GiltUI Titles" && std::string(lang::face_for("\xD0\x9A", "GiltUI Madness")) == "GiltUI Text");
    CHECK(std::string(lang::face_for("Quest \xE2\x80\x94", "Cinzel")) == "Cinzel");

    // Cut-off characters and bytes that are no UTF-8
    CHECK(lang::cut("a\xC3\xBC", 2) == "a" && lang::cut("abc", 2) == "ab" && lang::cut("ab", 5) == "ab");
    CHECK(lang::from_game("Gr\xC3\xBC\xC3") == "Gr\xC3\xBC" && lang::from_game("M\xFCnze") == "M\xC3\xBCnze");

    // The game's language, from its texts
    CHECK(lang::detect("You have to find the man and bring him to the Prince of the city") == "english");
    CHECK(lang::detect("Du musst den Mann finden und zu dem Prinzen der Stadt bringen, die ist nicht weit") == "german");
    CHECK(lang::detect("\xCD\xE0\xE9\xE4\xE8\xF2\xE5 \xF7\xE5\xEB\xEE\xE2\xE5\xEA\xE0") == "russian");
    CHECK(lang::detect("\xD5\xD2\xB5\xBD\xC4\xC7\xB8\xF6\xC8\xCB") == "chinese"); // code page 936
    CHECK(lang::detect("\xE6\x89\xBE\xE5\x88\xB0\xE4\xBA\xBA") == "chinese" && lang::detect("") == "english");

    // What a translated game calls things
    lang::read_game_names(
        "ClanStrs // the clans\n{\n\"Name0\" \"-\"\n\"Name1\" \"Br\xC3\xBCjah \"\n\"Name2\" \"Gangrel\"\n}\n"
        "Infobar_Strings\n{\n\"Name27\" \"Verdunkelung aktiv\"\n\"Name3\" \"Inventar voll\"\n}\n",
        "\"Name\" \"Geschwindigkeit\"\n\"InternalName\" \"celerity\"\n");
    CHECK(lang::english_clan("BR\xC3\x9CJAH") == "Brujah" && lang::english_clan("Tremere ") == "Tremere");
    CHECK(lang::game_stat("Celerity") == "Geschwindigkeit" && lang::game_stat("strength").empty());
    CHECK(lang::notice_kind("Verdunkelung aktiv: 5") == 1 && lang::notice_kind("INVENTAR VOLL!") == 2 && lang::notice_kind("Hallo") == 0);
    lang::read_game_names("", "");

    // Every language file has every text, with its numbers and names
    const std::string english = language_file("english");
    const auto keys = [](const std::string& text) {
        std::map<std::string, std::string> out;
        std::istringstream in(text);
        std::string row;
        while (std::getline(in, row)) {
            const size_t a = row.find('"');
            if (a != 1 || row[0] != '\t') continue;
            size_t b = a + 1;
            while (b < row.size() && (row[b] != '"' || row[b - 1] == '\\')) ++b;
            const size_t c = row.find('"', b + 1), d = row.rfind('"');
            if (c == std::string::npos || d <= c) { out["? " + row] = ""; continue; }
            out[row.substr(a + 1, b - a - 1)] = row.substr(c + 1, d - c - 1);
        }
        return out;
    };
    const auto count = [](const std::string& t, const char* what) { int n = 0; for (size_t i = 0; (i = t.find(what, i)) != std::string::npos; i += 2) ++n; return n; };
    const auto want = keys(english);
    CHECK(want.size() > 1000);
    for (const char* name : {"german", "russian", "chinese", "turkish"}) {
        const std::string text = language_file(name);
        const auto have = keys(text);
        CHECK(have.size() == want.size() && !lang::name_in(text).empty());
        CHECK(MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), static_cast<int>(text.size()), nullptr, 0) > 0);
        for (const auto& kv : want) {
            const auto it = have.find(kv.first);
            const bool ok = it != have.end() && !it->second.empty() && count(kv.first, "%d") == count(it->second, "%d") && count(kv.first, "%s") == count(it->second, "%s");
            if (!ok) std::fprintf(stderr, "%s.txt: %s\n", name, kv.first.c_str());
            CHECK(ok);
        }
    }
    // Turkish: I and i are two letters each, but not for a search
    lang::load_texts("turkish", english, language_file("turkish"));
    CHECK(lang::lower("\xC4\xB0SMET I\xC5\x9EIK") == "ismet \xC4\xB1\xC5\x9F\xC4\xB1k");
    CHECK(lang::search_key("\xC4\xB0\xC4\x9Fne") == "i\xC4\x9Fne" && lang::search_key("I\xC5\x9F\xC4\xB1k") == lang::search_key("\xC4\xB1\xC5\x9FIK"));
    CHECK(lang::search_key("ITEM") == "item");
    CHECK(lang::name_in("// \"name\" \"Example\"\nLanguage\n{\n\t\"name\"  \"Dansk\"\n}\n") == "Dansk");
    lang::load_texts("english", english, "");
    CHECK(lang::tr("Quest") == std::string("Quest"));
}

// What the settings menu finds in mod folders: added languages, and scripts that want to hear of changes.
void test_mcm_mod_folders() {
    namespace fs = std::filesystem;
    const fs::path root = "build/mcm_folders";
    fs::remove_all(root);
    const auto write = [&](const char* rel, const std::string& text) {
        const fs::path p = root / rel;
        fs::create_directories(p.parent_path());
        std::ofstream(p, std::ios::binary) << text;
    };
    std::string own;
    CHECK(giltui::mcm_read_text_file(L"mod\\giltui\\mcm.json", own));
    write("blse/mods/giltui/mcm.json", own);
    write("blse/mods/giltui/vdata/giltui/languages/german.txt", language_file("german"));
    write("blse/mods/more/vdata/giltui/languages/french.txt", "Language\n{\n\t\"name\"  \"Fran\xC3\xA7" "ais\"\n}\n");
    write("blse/mods/more/vdata/giltui/languages/german.txt", "Language { \"name\" \"Other\" }\n");
    write("blse/mods/off/vdata/giltui/languages/klingon.txt", "");
    write("blse/mods/loadorder.txt", "giltui\n-off\n");
    write("blse/mods/runner/mcm.json",
          "{ \"name\": \"Runner\", \"live\": true, \"ini\": \"runner.ini\", \"pages\": [ { \"name\": \"General\", \"controls\": ["
          "{ \"type\": \"toggle\", \"section\": \"Main\", \"key\": \"a\" }, { \"type\": \"toggle\", \"section\": \"Main\", \"key\": \"b\", \"python_var\": \"runner.B\" },"
          "{ \"type\": \"toggle\", \"section\": \"Main\", \"key\": \"c\", \"live\": false },"
          "{ \"type\": \"toggle\", \"section\": \"Main\", \"key\": \"d\", \"python_var\": \"G.D\" } ] } ] }");
    write("blse/scripts/single.py", "SPEED = 2\n");
    write("blse/scripts/single.mcm.json", "{ \"name\": \"Single\", \"pages\": [ { \"name\": \"General\", \"controls\": ["
          "{ \"type\": \"slider\", \"section\": \"Main\", \"key\": \"speed\", \"min\": 1, \"max\": 9, \"python_var\": \"single.SPEED\" } ] } ] }");
    write("blse/config/mcm_python_overrides.ini", "[single]\nSPEED = 4\n");
    write("blse/mods/more/vdata/giltui/languages/my notes.txt", "Language\n{\n\t\"name\"  \"Notes\"\n}\n");
    write("blse/mods/more/vdata/giltui/languages/readme.txt", "How to install.\n");
    write("blse/mods/runner/runner.ini", "[Main]\na = 0\n");
    write("blse/mods/runner/blse/scripts/runner.py", "def on_mcm_change(key, value):\n    pass\n");
    const auto mods = giltui::mcm_scan_loader_dir(root.wstring(), nullptr);
    int found = 0;
    for (const auto& m : mods) {
        if (m.id == "giltui") {
            for (const auto& p : m.pages) for (const auto& c : p.controls) {
                if (c.key != "language") continue;
                ++found;
                CHECK(c.choices.size() == 7 && c.choice_labels.size() == 7 && c.choices.back() == "french" && c.choice_labels.back() == "Fran\xC3\xA7" "ais");
                CHECK(c.value == "auto");
            }
        } else if (m.id == "runner") {
            ++found;
            const auto& c = m.pages.at(0).controls;
            CHECK(c.size() == 4 && c[0].value == "0" && c[0].live && c[0].python_code.find("on_mcm_change('{key}', {py_value})") != std::string::npos);
            CHECK(c[1].python_code.empty() && c[1].live); // its python_var calls the function already
            CHECK(!c[2].live && c[2].python_code.empty()); // waits for a restart
            CHECK(c[3].live && !c[3].python_code.empty()); // a variable of G calls no function by itself
        } else if (m.id == "single") {
            ++found;
            const auto& c = m.pages.at(0).controls.at(0);
            CHECK(c.value == "4"); // kept under the variable's name, not the page's
            giltui::McmControl changed = c;
            changed.value = "7";
            CHECK(giltui::mcm_save_control(m, changed));
            std::string kept;
            CHECK(giltui::mcm_read_text_file((root / "blse/config/mcm_python_overrides.ini").wstring(), kept));
            CHECK(kept.find("[Main]") == std::string::npos);
            const std::string script = giltui::mcm_build_python_overrides_script(kept);
            CHECK(script.find("'single'") != std::string::npos && script.find("'SPEED', 7") != std::string::npos);
        }
    }
    CHECK(found == 3);
    fs::remove_all(root);

    // The example in the README is a page as described there.
    std::string readme;
    if (!giltui::mcm_read_text_file(L"README.md", readme) && !giltui::mcm_read_text_file(L"../Clean/README.md", readme)) return;
    const size_t from = readme.find("```json"), to = readme.find("```", from + 7);
    CHECK(from != std::string::npos && to != std::string::npos);
    giltui::McmMod m;
    m.id = "night_runner";
    CHECK(giltui::mcm_parse_schema_json(readme.substr(from + 7, to - from - 7), "[Main]\nenabled = 0\nspeed = 2.5\n", m));
    CHECK(m.name == "Night Runner" && m.pages.size() == 1 && m.pages[0].controls.size() == 6);
    const auto& c = m.pages[0].controls;
    using K = giltui::McmKind;
    CHECK(c[0].kind == K::Header && c[1].kind == K::Toggle && c[2].kind == K::Slider && c[3].kind == K::Choice && c[4].kind == K::Hotkey && c[5].kind == K::Action);
    CHECK(c[1].value == "0" && c[2].value == "2.5" && c[2].decimals == 1 && c[3].value == "night" && c[3].choice_labels.size() == 2);
    CHECK(c[4].value == "SHIFT" && c[5].button_label == "RELOAD" && c[5].command == "night_runner_reload" && !c[1].live);
}

// What other mods change: limits and prices of traits, item prices, feats, the blood pool (issue 4) and a camera mod
// (issue 3).
int g_trait_max = 9;       // as with the Generation mod on a strong generation
bool g_traits_known = true;
int BLSE_CALL mock_player_trait(void*, const char* trait, int rank, BLSE_PlayerTrait* out) {
    if (!g_traits_known) return 0;
    const std::string name = trait;
    out->base = out->value = name == "strength" ? 5 : name == "brawl" ? 4 : name == "bloodpool" ? 7 : name == "auspex" ? -1 : 1;
    out->max = name == "bloodpool" ? 50 : g_trait_max;
    out->buy_max = name == "appearance" ? 0 : name == "auspex" ? 3 : g_trait_max;
    const int from = rank < 0 ? out->base : rank;
    if (name == "wits" && from == 3) { out->cost = -1; return 1; } // not for sale from there on
    out->cost = from >= out->buy_max ? -1 : from <= 0 ? 7 : from * 8;
    return 1;
}
int g_item_price = 120;
int BLSE_CALL mock_item_info(void*, const char* classname, BLSE_ItemInfo* out) {
    if (std::strcmp(classname, "item_w_colt_anaconda") != 0) return 0;
    out->price = g_item_price;
    out->sell_price = g_item_price / 2;
    out->weight = 3;
    return 1;
}

void test_values_of_other_mods() {
    MockHostState mock;
    BLSE_HostAPI host = make_mock_host(mock);
    host.player_trait = mock_player_trait;
    host.item_info = mock_item_info;

    auto snap_p = std::make_unique<giltui::MenuSnapshot>();
    auto& snap = *snap_p;
    snap.clan_id = 2;
    snap.xp = 200;
    snap.humanity = 7;
    snap.attributes[0] = 5;
    snap.abilities[0] = 4;

    // The game's answers, and its own table where it does not answer
    snap.disc_owned = (1u << 1) | (1u << 2); // Auspex without a point yet, Celerity
    giltui::TraitRules rules;
    rules.refresh(&host, snap);
    CHECK(rules.max_rank(0, 0) == 9 && rules.cost(0, 0, 5) == 40 && rules.cost(0, 0, 8) == 64 && rules.cost(0, 0, 9) == 0);
    CHECK(rules.max_rank(0, 5) == 0 && rules.cost(0, 5, 1) == 0);
    int auspex = -1;
    for (int i = 0; i < giltui::kNumDisciplines; ++i)
        if (std::strcmp(giltui::kDisciplineDefs[i].internal_name, "auspex") == 0) auspex = i;
    CHECK(auspex >= 0 && rules.cost(2, auspex, 0) == 7 && rules.cost(2, auspex, 2) == 16 && rules.cost(2, auspex, 3) == 0);
    CHECK(rules.max_rank(0, 8) == 3 && rules.cost(0, 8, 2) == 16 && rules.cost(0, 8, 3) == 0);
    CHECK(rules.cost(0, 0, 4) == 0); // below both the game's and the snapshot's points
    snap.attributes[0] = 4;          // the snapshot is a moment behind the game's sheet
    rules.refresh(&host, snap);
    CHECK(rules.cost(0, 0, 4) == 32 && rules.cost(0, 0, 5) == 40);
    snap.attributes[0] = 5;
    CHECK(rules.cost(0, 0, -1) == 0 && rules.cost(0, 99, 1) == 0 && rules.max_rank(5, 0) == 0);
    CHECK(giltui::player_blood_max(&host, 15) == 50);
    g_traits_known = false;
    rules.refresh(&host, snap);
    CHECK(rules.max_rank(0, 0) == 5 && rules.cost(0, 0, 4) == 16 && rules.cost(0, 0, 5) == 0 && rules.max_rank(3, 0) == 10);
    CHECK(giltui::player_blood_max(&host, 15) == 15);
    g_traits_known = true;
    BLSE_HostAPI old_host = host; // a BLSE from before player_trait
    old_host.struct_size = static_cast<uint32_t>(offsetof(BLSE_HostAPI, player_trait));
    rules.refresh(&old_host, snap);
    CHECK(rules.max_rank(1, 0) == 5 && giltui::player_blood_max(&old_host, 12) == 12);

    // The upgrade page stages above five, pays the game's prices and shows the extra points
    giltui::UiCanvas canvas;
    canvas.attach(&host);
    auto menu_p = std::make_unique<giltui::MenuSuite>();
    auto& menu = *menu_p;
    menu.init(&host, [](const giltui::MenuRequestMsg&) {}, nullptr);
    menu.apply_snapshot(snap);
    menu.set_open_for_preview(giltui::MenuTab::Upgrades);
    CHECK(menu.stage_upgrade(0, 0, +1) && menu.staged_xp_spent() == 40);
    CHECK(menu.stage_upgrade(1, 0, +1) && menu.stage_upgrade(1, 0, +1) && menu.staged_xp_spent() == 40 + 32 + 40);
    CHECK(!menu.stage_upgrade(0, 5, +1));
    giltui::UiViewport vp;
    vp.update(1920, 1080);
    canvas.begin_frame(vp);
    menu.update_and_draw(canvas, 0.016f);
    canvas.end_frame();
    check_all_elements_in_bounds(mock, "upgrades above five");
    int gold = 0, gold_pending = 0;
    for (const auto& kv : mock.elements) {
        const std::string& id = kv.first;
        if (id.size() > 3 && id.compare(id.size() - 3, 3, ".po") == 0) ++gold;
        if (id.size() > 3 && id.compare(id.size() - 3, 3, ".pq") == 0) ++gold_pending;
    }
    CHECK(gold == 0 && gold_pending == 2); // Strength 5 -> 6, Brawl 4 -> 6
    CHECK(canvas.active_element_count() < 400);

    // A price changed while the game runs
    giltui::MenuCatalog cat;
    cat.init(&host);
    CHECK(cat.item_meta("item_w_colt_anaconda").worth == 120);
    g_item_price = 300;
    auto carried_p = std::make_unique<giltui::MenuSnapshot>();
    cat.refresh_prices(*carried_p); // not carried: not looked up again
    CHECK(cat.item_meta("item_w_colt_anaconda").worth == 120);
    carried_p->item_count = 1;
    std::strncpy(carried_p->items[0].classname, "item_w_colt_anaconda", sizeof(carried_p->items[0].classname) - 1);
    cat.refresh_prices(*carried_p);
    CHECK(cat.item_meta("item_w_colt_anaconda").worth == 300 && cat.item_meta("item_w_colt_anaconda").sell_price == 150);
    g_item_price = 120;

    // Feats as feats.txt has them
    CHECK(cat.feat_rule(0).attributes == std::vector<int>{0} && cat.feat_rule(0).max == 20 && cat.feat_rule(4).armor);
    cat.parse_feats("Feats\n{\n\"Feat\"\n{\n\"InternalName\" \"Sneaking\"\n\"MaxValue\" \"12\"\n\"Base1\" \"Wits\"\n\"Base2\" \"Stealth\"\n"
                    "\"Base3\" \"Dexterity\"\n}\n\"Feat\"\n{\n\"InternalName\" \"Something_New\"\n\"MaxValue\" \"3\"\n}\n}\n");
    CHECK(cat.feat_rule(6).max == 12 && cat.feat_rule(6).attributes == (std::vector<int>{8, 1}) &&
          cat.feat_rule(6).abilities == std::vector<int>{7});
    CHECK(cat.feat_rule(5).max == 10);
    cat.parse_feats("\"InternalName\" \"Hacking\"\n\"Base0\" \"Computer\"\n\"Base10\" \"Auspex\"\n\"Base_Note\" \"Wits\"\n");
    CHECK(cat.feat_rule(7).max == 10 && cat.feat_rule(7).abilities == std::vector<int>{8} && // 10: the game's own default
          cat.feat_rule(7).disciplines == std::vector<int>{1} && cat.feat_rule(7).attributes.empty());

    // The disciplines a character has, and those of a clan
    snap.disc_owned = 0;
    CHECK(giltui::character_disciplines(snap) == (std::vector<int>{2, 7, 8})); // Brujah
    snap.disc_owned = (1u << 1) | (1u << 9);
    snap.disciplines[4] = 2;
    CHECK(giltui::character_disciplines(snap) == (std::vector<int>{1, 4, 9}));
    snap.disc_owned = 0x7FF; // all there at 0 points: that says nothing
    CHECK(giltui::character_disciplines(snap) == (std::vector<int>{2, 4, 7, 8}));
    snap.disc_owned = 0;
    snap.disciplines[4] = 0;
    cat.parse_clan_docs("\"Name\" \"Brujah \"\n\"Description\" \"x\"\nDisciplines\n{\n\"Celerity\" \"1\"\n\"Auspex\" \"1\"\n}\n"
                        "\"Name\" \"Brujah\"\n\"Description\" \"y\"\n\"Potence\" \"1\"\n");
    CHECK(cat.clan_disciplines("Brujah") == (std::vector<int>{2, 1}) && cat.clan_disciplines("Nobody").empty());
    for (int i = 0; i < giltui::kNumDisciplines; ++i) CHECK(std::strcmp(giltui::kDisciplineDefs[i].display_name, giltui::kDisciplineLabels[i]) == 0);

    // The stained-glass sheet: nine gems and "/ 9", each its own element; the feats by the rules
    {
        giltui::RoseSheet rose;
        giltui::TraitRules nine;
        nine.refresh(&host, snap);
        giltui::RoseSheet::Page page;
        page.snap = &snap;
        page.catalog = &cat;
        page.rules = &nine;
        page.clan = "Brujah";
        page.font_display = page.font_text = page.font_caps = "Tahoma";
        page.still = true;
        rose.move(snap, 'd'); // the first attribute
        CHECK(rose.selected().kind == giltui::RoseSheet::Kind::Attribute && rose.selected().index == 0);
        MockHostState glass;
        BLSE_HostAPI glass_host = make_mock_host(glass);
        giltui::UiCanvas sheet;
        sheet.attach(&glass_host);
        for (int i = 0; i < 40; ++i) {
            sheet.begin_frame(vp);
            rose.draw(sheet, page, 1.0f, 0.05f);
            sheet.end_frame();
        }
        int gems = 0;
        for (int i = 0; i < 12; ++i) {
            const auto it = glass.elements.find("ms.rs.dg" + std::to_string(i));
            if (it != glass.elements.end() && it->second.kind != "text") ++gems;
        }
        CHECK(gems == 9 && glass.elements["ms.rs.dgo"].text == "/ 9");
        CHECK(glass.elements["ms.rs.hu2"].text == "/ 9"); // Humanity's limit in this test
    }

    // One process: each purchase is answered by a snapshot before the next one is sent
    {
        auto live_p = std::make_unique<giltui::MenuSnapshot>(snap);
        live_p->xp = 80;
        auto shop_p = std::make_unique<giltui::MenuSuite>();
        std::vector<std::string> bought;
        shop_p->init(&host, [&](const giltui::MenuRequestMsg& req) {
            bought.push_back(req.classname);
            live_p->xp -= 40;
            shop_p->apply_snapshot(*live_p);
        }, nullptr);
        shop_p->apply_snapshot(*live_p);
        shop_p->set_open_for_preview(giltui::MenuTab::Upgrades);
        CHECK(shop_p->stage_upgrade(0, 0, +1) && shop_p->stage_upgrade(1, 0, +1));
        CHECK(shop_p->staged_xp_spent() == 40 + 32);
        shop_p->apply_staged_upgrades();
        CHECK(bought == (std::vector<std::string>{"strength", "brawl"}) && shop_p->staged_xp_spent() == 0);
        // A limit that sank below what is staged takes only those points away
        live_p->xp = 80;
        shop_p->apply_snapshot(*live_p);
        CHECK(shop_p->stage_upgrade(0, 0, +1) && shop_p->stage_upgrade(1, 0, +1));
        g_trait_max = 5;
        shop_p->apply_snapshot(*live_p);
        CHECK(shop_p->staged_xp_spent() == 32); // Strength is at 5 already, Brawl may go to 5
        g_trait_max = 9;
    }

    // Seen from outside, the dot is there only if asked for, if the game has a crosshair itself, or as the eye's pupil
    giltui::HudScreen hud;
    hud.reset();
    giltui::HudSnapshot hs{};
    hs.in_level = 1;
    hs.health = hs.max_health = 100;
    hs.blood = 40;
    hs.max_blood = 50;
    auto dot = [&](bool third, bool game_xh, bool on, bool in_third) {
        hud.set_view(third, game_xh);
        hud.set_crosshair_config(on, in_third);
        for (int i = 0; i < 90; ++i) {
            canvas.begin_frame(vp);
            hud.update_and_draw(canvas, hs, 0.016f, false, false);
            canvas.end_frame();
        }
        return mock.elements.count("hud.xh") == 1;
    };
    CHECK(dot(false, false, true, false));
    CHECK(!dot(true, false, true, false));
    CHECK(dot(true, true, true, false));
    CHECK(dot(true, false, true, true));
    CHECK(!dot(false, false, false, true));
    check_all_elements_in_bounds(mock, "hud with a blood pool of 50");
}

int main(int argc, char** argv) {
    if (argc == 3 && std::strcmp(argv[1], "--lang") == 0) {
        g_preview_lang = argv[2];
        std::filesystem::create_directories("build/lang/" + g_preview_lang);
        giltui::lang::load_texts(g_preview_lang, language_file("english"), language_file(g_preview_lang));
        test_hud_states_and_dump_previews();
        test_menu_suite_and_dump_previews();
        test_dialog_box_and_dump_previews();
        test_front_end_and_dump_previews();
        test_creation_and_dump_previews();
        test_audit_regressions();
        test_layout_editor_and_config();
        return 0; // the checks are about English
    }
    test_languages();
    test_mcm_mod_folders();
    test_head_bob();
    test_theme_and_icons();
    test_parsers_and_split();
    test_discipline_aliases();
    test_hud_states_and_dump_previews();
    test_menu_suite_and_dump_previews();
    test_dialog_box_and_dump_previews();
    test_front_end_and_dump_previews();
    test_creation_and_dump_previews();
    test_mcm();
    test_console_screen();
    test_layout_editor_and_config();
    test_audit_regressions();
    test_kept_groups();
    test_performance_optimizations();
    test_values_of_other_mods();

    if (g_failures == 0) {
        std::printf("ALL GILTUI TESTS PASSED\n");
        return 0;
    }
    std::fprintf(stderr, "%d GILTUI TEST(S) FAILED\n", g_failures);
    return 1;
}
