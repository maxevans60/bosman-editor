// See theme.h.
// Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE).
#include "theme.h"

#include "labels.h"
#include "imgui_internal.h" // BeginTooltipEx: one tooltip, placed under its item

#include <algorithm>
#include <cmath>
#include <cfloat>
#include <cstring>
#include <string>

extern "C" {
// The font files, built into the program by cmake/embed.cmake.
extern const unsigned char font_inter_regular[], font_inter_medium[], font_inter_semibold[], font_mono[],
    font_lucide[];
extern const unsigned int font_inter_regular_size, font_inter_medium_size, font_inter_semibold_size, font_mono_size,
    font_lucide_size;
}

namespace theme {

static constexpr ImU32 hex(unsigned rgb, unsigned a = 255) {
    return ((ImU32)a << 24) | ((rgb & 0xff) << 16) | (rgb & 0xff00) | ((rgb >> 16) & 0xff);
}

const ImU32 BG = hex(0xf5f6f8), PANE = hex(0xffffff), LINE = hex(0xe3e5ea), LINE2 = hex(0xeceef2),
            INK = hex(0x15171c), INK2 = hex(0x3d424c), MUTE = hex(0x6b717c), FAINT = hex(0x9ba1ab),
            ACC = hex(0x3a5bd9), ACC_SOFT = hex(0xeef1fd), SEL = hex(0xe8edfc), HEAD_BG = hex(0xfbfbfc),
            HOVER = hex(0xf6f7f9), SEG_BG = hex(0xf0f1f4), CHIP_BG = hex(0xf2f3f5), TRACK = hex(0xeceef2),
            CHECK_LINE = hex(0xc6cad2), TIP_BG = hex(0x1d2027), TIP_INK = hex(0xf3f4f6), RED = hex(0xc42b2b),
            RED_SOFT = hex(0xfdecec), GREEN = hex(0x23803a), GREEN_SOFT = hex(0xe9f6ec);
const ImU32 ABILITY[4] = {hex(0xe5484d), hex(0xf5a524), hex(0x30a46c), hex(0x3a5bd9)};
const ImU32 BAND_INK[4] = {hex(0xc42b2b), hex(0xb26a00), hex(0x23803a), hex(0x2a4fc9)};
const ImU32 BAND_BG[4] = {hex(0xfdecec), hex(0xfdf3e2), hex(0xe9f6ec), hex(0xe7eefc)};

ImVec4 v4(ImU32 c) { return ImGui::ColorConvertU32ToFloat4(c); }

Fonts fonts;

// The letters of the names in a save (Latin with accents and the letters of Central Europe), punctuation, the
// arrows and the signs of the filters.
static const ImWchar TEXT_RANGES[] = {0x0020, 0x024F, 0x2000, 0x206F, 0x20AC, 0x20AC, 0x2190, 0x2193,
                                      0x2212, 0x2212, 0x2260, 0x2265, 0};
// Only the icons the screens use, so that the font texture stays small.
static const ImWchar ICON_RANGES[] = {0xE046, 0xE046, 0xE04E, 0xE04E, 0xE064, 0xE064, 0xE066, 0xE066, 0xE070, 0xE072,
                                      0xE07B, 0xE07B, 0xE09D, 0xE09D, 0xE0B6, 0xE0B6, 0xE0BF, 0xE0BF, 0xE0C4, 0xE0C4,
                                      0xE0D5, 0xE0D5, 0xE0DC, 0xE0DC, 0xE0F0, 0xE0F0, 0xE0F8, 0xE0F8, 0xE10F, 0xE10F,
                                      0xE141, 0xE141, 0xE155, 0xE155, 0xE15C, 0xE15C, 0xE181, 0xE181, 0xE18E, 0xE18E,
                                      0xE19F, 0xE19F, 0xE1B2, 0xE1B2, 0xE1D0, 0xE1D0, 0xE1F9, 0xE1F9, 0xE226, 0xE226, 0xE247, 0xE247,
                                      0xE24A, 0xE24A, 0xE465, 0xE465, 0xE58F, 0xE58F, 0};

// Dear ImGui sizes a font by its ascent less its descent; CSS sizes it by its em. This is ascent less descent in ems,
// from the font's head and hhea tables (Inter 1.21, JetBrains Mono 1.32, Lucide 1.0), so that 13 means 13 px as in
// the mockup.
static float em_height(const unsigned char *d, unsigned size) {
    if (size < 12)
        return 1.0f;
    unsigned tables = (unsigned)(d[4] << 8 | d[5]), head = 0, hhea = 0;
    for (unsigned i = 0; i < tables && 12 + 16 * (i + 1) <= size; i++) {
        const unsigned char *t = d + 12 + 16 * i;
        unsigned off = (unsigned)t[8] << 24 | (unsigned)t[9] << 16 | (unsigned)t[10] << 8 | t[11];
        if (std::memcmp(t, "head", 4) == 0)
            head = off;
        if (std::memcmp(t, "hhea", 4) == 0)
            hhea = off;
    }
    if (!head || !hhea || head + 20 > size || hhea + 8 > size)
        return 1.0f;
    int upm = d[head + 18] << 8 | d[head + 19];
    int ascent = (short)(d[hhea + 4] << 8 | d[hhea + 5]), descent = (short)(d[hhea + 6] << 8 | d[hhea + 7]);
    return upm > 0 && ascent > descent ? (float)(ascent - descent) / (float)upm : 1.0f;
}

static ImFont *add(const unsigned char *data, unsigned size, float points, float scale, bool icons) {
    ImGuiIO &io = ImGui::GetIO();
    ImFontConfig cfg;
    cfg.FontDataOwnedByAtlas = false;
    cfg.OversampleH = 2;
    cfg.OversampleV = 1;
    float text_px = points * em_height(data, size) * scale;
    ImFont *font = io.Fonts->AddFontFromMemoryTTF((void *)data, (int)size, text_px, &cfg, TEXT_RANGES);
    if (icons) {
        // Icons 2.5 px larger than the text, as the mockup's (15 px beside 13 px text).
        ImFontConfig ic;
        ic.FontDataOwnedByAtlas = false;
        ic.MergeMode = true;
        ic.PixelSnapH = true;
        float px = (points + 2.5f) * em_height(font_lucide, font_lucide_size) * scale;
        ic.GlyphMinAdvanceX = px;
        ic.GlyphOffset = ImVec2(0.0f, px * 0.18f);
        io.Fonts->AddFontFromMemoryTTF((void *)font_lucide, (int)font_lucide_size, px, &ic, ICON_RANGES);
    }
    return font;
}

void load_fonts(float scale) {
    ImGuiIO &io = ImGui::GetIO();
    io.Fonts->Clear();
    const unsigned char *R = font_inter_regular, *M = font_inter_medium, *S = font_inter_semibold;
    unsigned rs = font_inter_regular_size, ms = font_inter_medium_size, ss = font_inter_semibold_size;
    fonts.body = add(R, rs, 13.0f, scale, true); // the first font is the default
    fonts.medium = add(M, ms, 13.0f, scale, true);
    fonts.small = add(R, rs, 12.0f, scale, true);
    fonts.small_medium = add(M, ms, 12.0f, scale, true);
    fonts.chip = add(S, ss, 12.0f, scale, false);
    fonts.label = add(S, ss, 11.5f, scale, true);
    fonts.count = add(S, ss, 14.0f, scale, false);
    fonts.card = add(S, ss, 16.0f, scale, false);
    fonts.title = add(S, ss, 17.0f, scale, false);
    fonts.kpi = add(S, ss, 20.0f, scale, false);
    fonts.mono = add(font_mono, font_mono_size, 11.5f, scale, false);
    io.FontGlobalScale = 1.0f / scale;
}

void apply_style() {
    ImGuiStyle &st = ImGui::GetStyle();
    st = ImGuiStyle();
    st.WindowPadding = ImVec2(12, 12);
    st.FramePadding = ImVec2(8, 5);
    st.ItemSpacing = ImVec2(8, 6);
    st.ItemInnerSpacing = ImVec2(6, 4);
    st.CellPadding = ImVec2(8, 7);
    st.IndentSpacing = 14;
    st.ScrollbarSize = 8;
    st.WindowRounding = 10;
    st.ChildRounding = 0;
    st.FrameRounding = 6;
    st.PopupRounding = 8;
    st.ScrollbarRounding = 6;
    st.GrabRounding = 6;
    st.TabRounding = 6;
    st.WindowBorderSize = 1;
    st.ChildBorderSize = 1;
    st.PopupBorderSize = 1;
    st.FrameBorderSize = 1;
    st.SeparatorTextBorderSize = 1;
    st.WindowTitleAlign = ImVec2(0.0f, 0.5f);
    st.SelectableTextAlign = ImVec2(0.0f, 0.5f);
    // Tooltips after the mouse rests for a short time.
    st.HoverDelayNormal = 0.35f;
    st.HoverStationaryDelay = 0.12f;
    st.HoverFlagsForTooltipMouse = ImGuiHoveredFlags_Stationary | ImGuiHoveredFlags_DelayNormal |
                                   ImGuiHoveredFlags_AllowWhenDisabled;

    ImVec4 *c = st.Colors;
    c[ImGuiCol_Text] = v4(INK);
    c[ImGuiCol_TextDisabled] = v4(FAINT);
    c[ImGuiCol_WindowBg] = v4(BG);
    c[ImGuiCol_ChildBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_PopupBg] = v4(PANE);
    c[ImGuiCol_Border] = v4(LINE);
    c[ImGuiCol_BorderShadow] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_FrameBg] = v4(PANE);
    c[ImGuiCol_FrameBgHovered] = v4(PANE);
    c[ImGuiCol_FrameBgActive] = v4(PANE);
    c[ImGuiCol_TitleBg] = v4(PANE);
    c[ImGuiCol_TitleBgActive] = v4(PANE);
    c[ImGuiCol_TitleBgCollapsed] = v4(PANE);
    c[ImGuiCol_MenuBarBg] = v4(PANE);
    c[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ScrollbarGrab] = v4(hex(0xdfe1e6));
    c[ImGuiCol_ScrollbarGrabHovered] = v4(CHECK_LINE);
    c[ImGuiCol_ScrollbarGrabActive] = v4(FAINT);
    c[ImGuiCol_CheckMark] = v4(ACC);
    c[ImGuiCol_SliderGrab] = v4(ACC);
    c[ImGuiCol_SliderGrabActive] = v4(ACC);
    c[ImGuiCol_Button] = v4(PANE);
    c[ImGuiCol_ButtonHovered] = v4(HOVER);
    c[ImGuiCol_ButtonActive] = v4(SEG_BG);
    c[ImGuiCol_Header] = v4(SEL);
    c[ImGuiCol_HeaderHovered] = v4(HOVER);
    c[ImGuiCol_HeaderActive] = v4(SEL);
    c[ImGuiCol_Separator] = v4(LINE2);
    c[ImGuiCol_SeparatorHovered] = v4(ACC);
    c[ImGuiCol_SeparatorActive] = v4(ACC);
    c[ImGuiCol_ResizeGrip] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ResizeGripHovered] = v4(LINE);
    c[ImGuiCol_ResizeGripActive] = v4(ACC);
    c[ImGuiCol_Tab] = v4(PANE);
    c[ImGuiCol_TabHovered] = v4(HOVER);
    c[ImGuiCol_TabSelected] = v4(PANE);
    c[ImGuiCol_TableHeaderBg] = v4(HEAD_BG);
    c[ImGuiCol_TableBorderStrong] = v4(LINE);
    c[ImGuiCol_TableBorderLight] = v4(LINE2);
    c[ImGuiCol_TableRowBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_TableRowBgAlt] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_TextSelectedBg] = v4(hex(0xd6defa));
    c[ImGuiCol_DragDropTarget] = v4(ACC);
    c[ImGuiCol_NavCursor] = v4(ACC);
    c[ImGuiCol_ModalWindowDimBg] = v4(hex(0x101828, 64));
}

bool instant = false;

float ease(float t) {
    t = std::min(1.0f, std::max(0.0f, t));
    return t * t * (3.0f - 2.0f * t);
}

float anim(ImGuiID id, bool on, float seconds) {
    static ImGuiStorage store;
    // Nothing is kept for an id that is off and at rest, so that the rows of a long table add no entries.
    if (!on && store.GetFloat(id, 0.0f) <= 0.0f)
        return 0.0f;
    float *v = store.GetFloatRef(id, on ? 1.0f : 0.0f);
    float target = on ? 1.0f : 0.0f;
    if (instant || seconds <= 0.0f) {
        *v = target;
    } else {
        float step = ImGui::GetIO().DeltaTime / seconds;
        *v = *v < target ? std::min(target, *v + step) : std::max(target, *v - step);
    }
    return ease(*v);
}

ImU32 mix(ImU32 a, ImU32 b, float t) {
    ImVec4 x = v4(a), y = v4(b);
    return ImGui::GetColorU32(ImVec4(x.x + (y.x - x.x) * t, x.y + (y.y - x.y) * t, x.z + (y.z - x.z) * t,
                                     x.w + (y.w - x.w) * t));
}

void window_shadow(float rounding) {
    ImDrawList *dl = ImGui::GetWindowDrawList();
    ImVec2 a = ImGui::GetWindowPos(), s = ImGui::GetWindowSize();
    dl->PushClipRectFullScreen();
    // Rings outside the window, lighter as they go out, a little lower than the window: 0 6px 18px rgba(16,24,40,.12).
    for (int i = 1; i <= 12; i++) {
        float r = (float)i;
        int alpha = (int)(16.0f * (1.0f - r / 13.0f) * (1.0f - r / 13.0f));
        dl->AddRect(ImVec2(a.x - r, a.y - r + 4.0f), ImVec2(a.x + s.x + r, a.y + s.y + r + 4.0f),
                    IM_COL32(16, 24, 40, alpha), rounding + r, 0, 1.6f);
    }
    dl->PopClipRect();
}

bool begin_popup(const char *id, ImGuiWindowFlags flags) {
    if (!ImGui::BeginPopup(id, flags))
        return false;
    window_shadow(ImGui::GetStyle().PopupRounding);
    return true;
}

void tabular_digits() {
    ImGuiIO &io = ImGui::GetIO();
    for (ImFont *f : io.Fonts->Fonts) {
        float widest = 0.0f;
        for (ImWchar c = '0'; c <= '9'; c++)
            if (const ImFontGlyph *g = f->FindGlyphNoFallback(c))
                widest = std::max(widest, g->AdvanceX);
        for (ImWchar c = '0'; c <= '9'; c++) {
            ImFontGlyph *g = const_cast<ImFontGlyph *>(f->FindGlyphNoFallback(c));
            if (!g || g->AdvanceX >= widest)
                continue;
            float shift = std::floor((widest - g->AdvanceX) * 0.5f);
            g->X0 += shift;
            g->X1 += shift;
            g->AdvanceX = widest;
            if ((int)c < f->IndexAdvanceX.Size)
                f->IndexAdvanceX[c] = widest;
        }
    }
}

void smooth_scroll(float wheel) {
    ImGuiContext &g = *ImGui::GetCurrentContext();
    static ImGuiStorage targets; // the scroll each window moves to
    static ImVector<ImGuiID> moving;
    if (wheel != 0.0f) {
        ImGuiWindow *w = g.HoveredWindow;
        while (w && (w->ScrollMax.y <= 0.0f || (w->Flags & ImGuiWindowFlags_NoScrollWithMouse)) &&
               (w->Flags & ImGuiWindowFlags_ChildWindow))
            w = w->ParentWindow;
        if (w && w->ScrollMax.y > 0.0f && !(w->Flags & ImGuiWindowFlags_NoScrollWithMouse)) {
            float *t = targets.GetFloatRef(w->ID, w->Scroll.y);
            if (!moving.contains(w->ID)) {
                *t = w->Scroll.y;
                moving.push_back(w->ID);
            }
            // Dear ImGui's own step for one unit of the wheel, so that a trackpad step read as a wheel step moves
            // as far as it would without this.
            float step = std::floor(std::min(5.0f * w->FontRefSize,
                                             w->InnerRect.GetHeight() * 0.67f));
            *t = std::min(w->ScrollMax.y, std::max(0.0f, *t - wheel * step));
        }
    }
    for (int i = 0; i < moving.Size;) {
        ImGuiWindow *w = ImGui::FindWindowByID(moving[i]);
        float *t = targets.GetFloatRef(moving[i], 0.0f);
        if (!w || w->Hidden || !w->WasActive) {
            moving.erase(moving.Data + i);
            continue;
        }
        *t = std::min(*t, w->ScrollMax.y); // the content can get shorter while it moves
        float now = w->Scroll.y, k = instant ? 1.0f : 1.0f - std::exp(-ImGui::GetIO().DeltaTime * 18.0f);
        float next = now + (*t - now) * k;
        if (std::fabs(*t - next) < 0.5f) {
            next = *t;
            moving.erase(moving.Data + i);
        } else {
            i++;
        }
        ImGui::SetScrollY(w, next);
    }
}

// Text drawn with a font of its own: the size in points on the screen.
static float size_of(ImFont *f) { return f->FontSize * ImGui::GetIO().FontGlobalScale; }
static ImVec2 measure(ImFont *f, const char *s) { return f->CalcTextSizeA(size_of(f), FLT_MAX, 0.0f, s); }
static void put(ImDrawList *dl, ImFont *f, ImVec2 at, ImU32 col, const char *s) {
    dl->AddText(f, size_of(f), ImVec2((float)(int)at.x, (float)(int)at.y), col, s);
}

bool button(const char *icon, const char *label, bool enabled, bool primary, float width) {
    ImFont *f = fonts.medium;
    const char *shown = label ? label : "";
    const char *end = std::strstr(shown, "##");
    std::string text(shown, end ? (size_t)(end - shown) : std::strlen(shown));
    float tw = text.empty() ? 0.0f : measure(f, text.c_str()).x, iw = icon ? measure(f, icon).x : 0.0f;
    float w = width > 0.0f ? width : 10.0f + iw + (icon && !text.empty() ? 6.0f : 0.0f) + tw + 10.0f;
    ImVec2 at = ImGui::GetCursorScreenPos();
    ImGui::PushID(label ? label : icon);
    bool pressed = ImGui::InvisibleButton("##b", ImVec2(w, 28.0f)) && enabled;
    bool hover = enabled && ImGui::IsItemHovered(), held = enabled && ImGui::IsItemActive();
    float h = anim(ImGui::GetItemID(), hover);
    ImGui::PopID();
    ImDrawList *dl = ImGui::GetWindowDrawList();
    ImU32 pale = hex(0xb4c1ef);
    ImU32 fill = primary ? (enabled ? mix(ACC, hex(0x3250c8), h) : pale) : held ? SEG_BG : mix(PANE, HOVER, h);
    dl->AddRectFilled(at, ImVec2(at.x + w, at.y + 28.0f), fill, 7.0f);
    dl->AddRect(at, ImVec2(at.x + w, at.y + 28.0f), primary ? fill : LINE, 7.0f);
    float x = at.x + (w - (iw + (icon && !text.empty() ? 6.0f : 0.0f) + tw)) * 0.5f;
    float y = at.y + (28.0f - size_of(f)) * 0.5f;
    ImU32 ink = primary ? PANE : !enabled ? FAINT : INK2, icol = primary ? PANE : !enabled ? FAINT : MUTE;
    if (icon) {
        put(dl, f, ImVec2(x, y), icol, icon);
        x += iw + (text.empty() ? 0.0f : 6.0f);
    }
    if (!text.empty())
        put(dl, f, ImVec2(x, y), ink, text.c_str());
    return pressed;
}

bool icon_button(const char *id, const char *icon, bool enabled, float size) {
    ImVec2 at = ImGui::GetCursorScreenPos();
    bool pressed = ImGui::InvisibleButton(id, ImVec2(size, size)) && enabled;
    float h = anim(ImGui::GetItemID(), enabled && ImGui::IsItemHovered());
    ImDrawList *dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(at, ImVec2(at.x + size, at.y + size), mix(PANE, HOVER, h), 7.0f);
    dl->AddRect(at, ImVec2(at.x + size, at.y + size), LINE, 7.0f);
    ImVec2 m = measure(fonts.body, icon);
    put(dl, fonts.body, ImVec2(at.x + (size - m.x) * 0.5f, at.y + (size - size_of(fonts.body)) * 0.5f),
        enabled ? MUTE : FAINT, icon);
    return pressed;
}

bool bare_icon(const char *id, const char *icon, ImU32 colour, float size) {
    ImVec2 at = ImGui::GetCursorScreenPos();
    bool pressed = ImGui::InvisibleButton(id, ImVec2(size, size));
    float h = anim(ImGui::GetItemID(), ImGui::IsItemHovered());
    ImDrawList *dl = ImGui::GetWindowDrawList();
    if (h > 0.0f)
        dl->AddRectFilled(at, ImVec2(at.x + size, at.y + size), mix(IM_COL32(0xf0, 0xf1, 0xf4, 0), SEG_BG, h), 5.0f);
    ImVec2 m = measure(fonts.body, icon);
    put(dl, fonts.body, ImVec2(at.x + (size - m.x) * 0.5f, at.y + (size - size_of(fonts.body)) * 0.5f),
        mix(colour, INK2, h), icon);
    return pressed;
}

bool toggle(const char *id, bool *on) {
    ImVec2 at = ImGui::GetCursorScreenPos();
    bool pressed = ImGui::InvisibleButton(id, ImVec2(26.0f, 16.0f));
    if (pressed)
        *on = !*on;
    ImDrawList *dl = ImGui::GetWindowDrawList();
    float t = anim(ImGui::GetItemID(), *on, 0.14f);
    dl->AddRectFilled(at, ImVec2(at.x + 26.0f, at.y + 16.0f), mix(hex(0xd5d8df), ACC, t), 8.0f);
    float x = at.x + 8.0f + 10.0f * t;
    dl->AddCircleFilled(ImVec2(x, at.y + 8.0f), 6.0f, PANE);
    return pressed;
}

static ImU32 fade(ImU32 c, float a) {
    return (c & 0x00ffffffu) | ((ImU32)((float)(c >> 24) * std::min(1.0f, std::max(0.0f, a))) << 24);
}

bool tick(const char *id, bool *on, float shown) {
    ImVec2 at = ImGui::GetCursorScreenPos();
    bool pressed = ImGui::InvisibleButton(id, ImVec2(14.0f, 14.0f));
    if (pressed)
        *on = !*on;
    float t = anim(ImGui::GetItemID(), *on, 0.10f);
    if (shown <= 0.0f && t <= 0.0f)
        return pressed;
    shown = std::max(shown, t);
    ImDrawList *dl = ImGui::GetWindowDrawList();
    ImVec2 end(at.x + 14.0f, at.y + 14.0f);
    dl->AddRectFilled(at, end, fade(PANE, shown), 4.0f);
    dl->AddRect(at, end, fade(ImGui::IsItemHovered() ? FAINT : CHECK_LINE, shown * (1.0f - t)), 4.0f, 0, 1.5f);
    if (t > 0.0f) {
        dl->AddRectFilled(at, end, fade(ACC, t), 4.0f);
        // The tick: two strokes, as Lucide's check at this size.
        dl->AddLine(ImVec2(at.x + 3.5f, at.y + 7.2f), ImVec2(at.x + 6.0f, at.y + 9.8f), fade(PANE, t), 1.8f);
        dl->AddLine(ImVec2(at.x + 6.0f, at.y + 9.8f), ImVec2(at.x + 10.8f, at.y + 4.3f), fade(PANE, t), 1.8f);
    }
    return pressed;
}

std::string forced_tip;

// The mockup's tooltip: dark, 12 px text, under the item with a small pointer to it, after a short rest of the mouse.
// A second line, after a line break, is a hint in grey.
void tip(const char *s) {
    if (!s || !*s)
        return;
    bool forced = !forced_tip.empty() && std::strncmp(s, forced_tip.c_str(), forced_tip.size()) == 0;
    if (!forced && !ImGui::IsItemHovered(ImGuiHoveredFlags_ForTooltip))
        return;
    ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    float cx = (a.x + b.x) * 0.5f;
    // Under the item, inside the window: the size is last frame's (a tooltip is the same size each frame).
    static ImVec2 last(160.0f, 30.0f);
    const ImGuiViewport *vp = ImGui::GetMainViewport();
    float left = vp->WorkPos.x + 4.0f, right = vp->WorkPos.x + vp->WorkSize.x - 4.0f;
    float x = std::max(left, std::min(right - last.x, cx - last.x * 0.5f));
    bool above = b.y + 8.0f + last.y > vp->WorkPos.y + vp->WorkSize.y - 4.0f;
    float y = above ? a.y - 8.0f - last.y : b.y + 8.0f;
    ImGui::SetNextWindowPos(ImVec2(x, y), ImGuiCond_Always);
    ImGui::PushStyleColor(ImGuiCol_PopupBg, v4(TIP_BG));
    ImGui::PushStyleColor(ImGuiCol_Border, v4(TIP_BG));
    ImGui::PushStyleColor(ImGuiCol_Text, v4(TIP_INK));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(9, 6));
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 6.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 6.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 2));
    if (ImGui::BeginTooltipEx(ImGuiTooltipFlags_OverridePrevious, ImGuiWindowFlags_None)) {
        ImGui::PushFont(fonts.small);
        const char *nl = std::strchr(s, '\n');
        ImGui::TextUnformatted(s, nl);
        if (nl) {
            ImGui::PushStyleColor(ImGuiCol_Text, v4(hex(0xa9aeb8)));
            ImGui::TextUnformatted(nl + 1);
            ImGui::PopStyleColor();
        }
        ImGui::PopFont();
        window_shadow(6.0f);
        // The pointer: a small triangle at the item's middle, on the edge towards the item.
        ImVec2 wp = ImGui::GetWindowPos(), ws = ImGui::GetWindowSize();
        last = ws;
        float px = std::max(wp.x + 10.0f, std::min(wp.x + ws.x - 10.0f, cx));
        ImDrawList *fg = ImGui::GetForegroundDrawList();
        if (above)
            fg->AddTriangleFilled(ImVec2(px - 5.0f, wp.y + ws.y - 0.5f), ImVec2(px, wp.y + ws.y + 4.5f),
                                  ImVec2(px + 5.0f, wp.y + ws.y - 0.5f), TIP_BG);
        else
            fg->AddTriangleFilled(ImVec2(px - 5.0f, wp.y + 0.5f), ImVec2(px + 5.0f, wp.y + 0.5f),
                                  ImVec2(px, wp.y - 4.5f), TIP_BG);
        ImGui::EndTooltip();
    }
    ImGui::PopStyleVar(4);
    ImGui::PopStyleColor(3);
}

void band_chip(double value, const char *s) {
    int b = attr_band(value);
    ImVec2 m = measure(fonts.chip, s);
    float w = std::max(24.0f, m.x + 8.0f), h = 17.0f;
    ImVec2 at = ImGui::GetCursorScreenPos();
    float line = ImGui::GetTextLineHeight();
    at.y += (line - h) * 0.5f;
    ImDrawList *dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(at, ImVec2(at.x + w, at.y + h), BAND_BG[b], 4.0f);
    put(dl, fonts.chip, ImVec2(at.x + (w - m.x) * 0.5f, at.y + (h - size_of(fonts.chip)) * 0.5f), BAND_INK[b], s);
    ImGui::Dummy(ImVec2(w, line));
}

void ability_bar(double value, const char *s, float bar_width, float number_width) {
    int b = ability_band(value);
    ImVec2 at = ImGui::GetCursorScreenPos();
    float line = ImGui::GetTextLineHeight();
    ImDrawList *dl = ImGui::GetWindowDrawList();
    float y = at.y + line * 0.5f - 2.0f;
    dl->AddRectFilled(ImVec2(at.x, y), ImVec2(at.x + bar_width, y + 4.0f), TRACK, 2.0f);
    float fill = (float)std::min(1.0, std::max(0.0, value / 200.0)) * bar_width;
    if (fill > 0.5f)
        dl->AddRectFilled(ImVec2(at.x, y), ImVec2(at.x + fill, y + 4.0f), ABILITY[b], 2.0f);
    ImVec2 m = measure(fonts.medium, s);
    put(dl, fonts.medium, ImVec2(at.x + bar_width + 8.0f + number_width - m.x, at.y + (line - size_of(fonts.medium)) *
                                                                                        0.5f),
        INK, s);
    ImGui::Dummy(ImVec2(bar_width + 8.0f + number_width, line));
}

void rule(ImU32 colour) {
    ImVec2 at = ImGui::GetCursorScreenPos();
    float x0 = ImGui::GetWindowPos().x, x1 = x0 + ImGui::GetWindowWidth();
    ImGui::GetWindowDrawList()->AddLine(ImVec2(x0, at.y), ImVec2(x1, at.y), colour ? colour : LINE2, 1.0f);
    ImGui::Dummy(ImVec2(0.0f, 1.0f));
}

void text(ImFont *font, ImU32 colour, const char *s) {
    if (font)
        ImGui::PushFont(font);
    ImGui::PushStyleColor(ImGuiCol_Text, v4(colour));
    ImGui::TextUnformatted(s);
    ImGui::PopStyleColor();
    if (font)
        ImGui::PopFont();
}

void icon_text(const char *icon, ImU32 icon_colour, ImFont *font, ImU32 colour, const char *s) {
    text(font, icon_colour, icon);
    ImGui::SameLine(0.0f, 8.0f);
    text(font, colour, s);
}

void heading(const char *s, const char *icon) {
    if (icon) {
        text(fonts.label, MUTE, icon);
        ImGui::SameLine(0.0f, 5.0f);
    }
    text(fonts.label, MUTE, s);
}

void callout(bool error, const char *title, const char *body) {
    ImGui::PushStyleColor(ImGuiCol_ChildBg, v4(error ? RED_SOFT : GREEN_SOFT));
    ImGui::PushStyleColor(ImGuiCol_Border, v4(error ? hex(0xf6caca) : hex(0xbfe3c8)));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 8.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12, 10));
    ImGui::BeginChild(title, ImVec2(0, 0), ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY |
                                               ImGuiChildFlags_AlwaysUseWindowPadding);
    icon_text(error ? ICON_ALERT : ICON_CIRCLE_CHECK, error ? RED : GREEN, fonts.medium, error ? RED : GREEN, title);
    if (body && *body) {
        ImGui::PushStyleColor(ImGuiCol_Text, v4(INK2));
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextUnformatted(body);
        ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();
    }
    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(2);
}

} // namespace theme
