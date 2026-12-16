// See theme.h.
// Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE).
#include "theme.h"

#include "labels.h"
#include "imgui_internal.h" // BeginTooltipEx: one tooltip, placed under its item

#include <SDL.h>

#include <algorithm>
#include <cmath>
#include <cfloat>
#include <cstring>
#include <string>
#include <vector>

extern "C" {
// The font files, built into the program by cmake/embed.cmake.
extern const unsigned char font_barlow_regular[], font_barlow_medium[], font_barlow_semibold[],
    font_barlow_sc_semibold[], font_barlow_sc_bold[], font_inter_regular[], font_inter_semibold[], font_mono[],
    font_lucide[];
extern const unsigned int font_barlow_regular_size, font_barlow_medium_size, font_barlow_semibold_size,
    font_barlow_sc_semibold_size, font_barlow_sc_bold_size, font_inter_regular_size, font_inter_semibold_size,
    font_mono_size, font_lucide_size;
}

namespace theme {

static constexpr ImU32 hex(unsigned rgb, unsigned a = 255) {
    return ((ImU32)a << 24) | ((rgb & 0xff) << 16) | (rgb & 0xff00) | ((rgb >> 16) & 0xff);
}

const ImU32 BG = hex(0xf3f4f7), PANE = hex(0xffffff), LINE = hex(0xe3e5ea), LINE2 = hex(0xeef0f3),
            INK = hex(0x15171c), INK2 = hex(0x3d424c), MUTE = hex(0x5f6571), FAINT = hex(0x8a909b),
            HEAD_BG = hex(0xfbfbfc), HOVER = hex(0xf6f7f9), SEG_BG = hex(0xeef0f3), CHIP_BG = hex(0xf2f3f5),
            TRACK = hex(0xeceef2), CHECK_LINE = hex(0xc6cad2), TIP_BG = hex(0x1d2027), TIP_INK = hex(0xf3f4f6),
            RED = hex(0xc42b2b), RED_SOFT = hex(0xfdecec), GREEN = hex(0x23803a), GREEN_SOFT = hex(0xe9f6ec);
const ImU32 DEFAULT_CLUB = hex(0x3a5bd9);
ImU32 CLUB = DEFAULT_CLUB, CLUB_INK = hex(0xffffff), ACC = DEFAULT_CLUB, ACC_SOFT = hex(0xeef1fd), SEL = hex(0xe8edfc);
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
                                      0xE19F, 0xE19F, 0xE1AB, 0xE1AC, 0xE1B2, 0xE1B2, 0xE1D0, 0xE1D0, 0xE1F9, 0xE1F9, 0xE226, 0xE226, 0xE247, 0xE247,
                                      0xE24A, 0xE24A, 0xE465, 0xE465, 0xE58F, 0xE58F, 0};

// Dear ImGui sizes a font by its ascent less its descent; CSS sizes it by its em. This is ascent less descent in ems,
// from the font's head and hhea tables (Barlow 1.2, JetBrains Mono 1.32, Lucide 1.0), so that 14 means 14 px as in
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

static ImFont *add(const unsigned char *data, unsigned size, float points, float scale, bool icons, bool bold = false) {
    ImGuiIO &io = ImGui::GetIO();
    ImFontConfig cfg;
    cfg.FontDataOwnedByAtlas = false;
    cfg.OversampleH = 2;
    cfg.OversampleV = 1;
    float text_px = points * em_height(data, size) * scale;
    ImFont *font = io.Fonts->AddFontFromMemoryTTF((void *)data, (int)size, text_px, &cfg, TEXT_RANGES);
    if (data != font_mono) {
        // Inter fills in what Barlow lacks (the arrows of the changes, the signs of the filters, Latin Extended-B):
        // a merged font adds only the letters the font before it does not have.
        const unsigned char *fill = bold ? font_inter_semibold : font_inter_regular;
        unsigned fill_size = bold ? font_inter_semibold_size : font_inter_regular_size;
        ImFontConfig fc;
        fc.FontDataOwnedByAtlas = false;
        fc.MergeMode = true;
        fc.OversampleH = 2;
        fc.OversampleV = 1;
        float px = points * 0.93f * em_height(fill, fill_size) * scale; // Inter is a little larger than Barlow
        io.Fonts->AddFontFromMemoryTTF((void *)fill, (int)fill_size, px, &fc, TEXT_RANGES);
    }
    if (icons) {
        // Icons 1.5 px larger than the text, as the mockup's (15 px beside 14 px text).
        ImFontConfig ic;
        ic.FontDataOwnedByAtlas = false;
        ic.MergeMode = true;
        ic.PixelSnapH = true;
        float px = (points + 1.5f) * em_height(font_lucide, font_lucide_size) * scale;
        ic.GlyphMinAdvanceX = px;
        ic.GlyphOffset = ImVec2(0.0f, px * 0.18f);
        io.Fonts->AddFontFromMemoryTTF((void *)font_lucide, (int)font_lucide_size, px, &ic, ICON_RANGES);
    }
    return font;
}

void load_fonts(float scale) {
    ImGuiIO &io = ImGui::GetIO();
    io.Fonts->Clear();
    const unsigned char *R = font_barlow_regular, *M = font_barlow_medium, *S = font_barlow_semibold;
    const unsigned char *H = font_barlow_sc_semibold, *B = font_barlow_sc_bold;
    unsigned rs = font_barlow_regular_size, ms = font_barlow_medium_size, ss = font_barlow_semibold_size;
    unsigned hs = font_barlow_sc_semibold_size, bs = font_barlow_sc_bold_size;
    fonts.body = add(R, rs, 14.0f, scale, true); // the first font is the default
    fonts.medium = add(M, ms, 14.0f, scale, true);
    fonts.small = add(R, rs, 12.5f, scale, true);
    fonts.small_medium = add(M, ms, 12.5f, scale, true);
    fonts.chip = add(S, ss, 12.5f, scale, false, true);
    fonts.label = add(S, ss, 11.5f, scale, true, true);
    fonts.count = add(H, hs, 16.0f, scale, false, true);
    fonts.name = add(H, hs, 15.0f, scale, false, true);
    fonts.card = add(H, hs, 17.0f, scale, false, true);
    fonts.title = add(H, hs, 23.0f, scale, false, true);
    fonts.box = add(H, hs, 21.0f, scale, false, true);
    fonts.kpi = add(H, hs, 22.0f, scale, false, true);
    fonts.mark = add(B, bs, 13.0f, scale, false, true);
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
    st.FrameRounding = 8;
    st.PopupRounding = 12;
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
    c[ImGuiCol_ModalWindowDimBg] = v4(hex(0x101828, 72));
}

bool instant = false, reduced = false, muted = false;

float ease(float t, Curve curve) {
    t = std::min(1.0f, std::max(0.0f, t));
    if (curve == OUT) // close to cubic-bezier(.2,.8,.2,1)
        return 1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t);
    if (curve == POP) { // a back-out curve: a few per cent past the end, then back
        const float k = 1.4f;
        float u = t - 1.0f;
        return 1.0f + (k + 1.0f) * u * u * u + k * u * u;
    }
    return t * t * (3.0f - 2.0f * t);
}

float anim(ImGuiID id, bool on, float seconds, Curve curve) {
    static ImGuiStorage store;
    // Nothing is kept for an id that is off and at rest, so that the rows of a long table add no entries.
    if (!on && store.GetFloat(id, 0.0f) <= 0.0f)
        return 0.0f;
    // A new id starts at 0, so that a thing that comes in (a card, a bar, a box) moves in the first time too.
    float *v = store.GetFloatRef(id, 0.0f);
    float target = on ? 1.0f : 0.0f;
    if (still() || seconds <= 0.0f) {
        *v = target;
    } else {
        float step = ImGui::GetIO().DeltaTime / seconds;
        *v = *v < target ? std::min(target, *v + step) : std::max(target, *v - step);
    }
    return ease(*v, curve);
}

float glide(ImGuiID id, float target, float seconds) {
    static ImGuiStorage store, seen;
    float *v = store.GetFloatRef(id, target);
    if (!seen.GetBool(id, false)) {
        seen.SetBool(id, true);
        *v = target;
    }
    if (still() || seconds <= 0.0f || std::fabs(target - *v) < 0.25f) {
        *v = target;
    } else {
        // An ease out that ends in about seconds: most of the way in the first third.
        float k = 1.0f - std::exp(-ImGui::GetIO().DeltaTime * 5.0f / seconds);
        *v += (target - *v) * k;
    }
    return *v;
}

ImU32 mix(ImU32 a, ImU32 b, float t) {
    ImVec4 x = v4(a), y = v4(b);
    // ColorConvertFloat4ToU32, not GetColorU32: that one multiplies by the style's alpha (lower in a disabled block).
    return ImGui::ColorConvertFloat4ToU32(ImVec4(x.x + (y.x - x.x) * t, x.y + (y.y - x.y) * t, x.z + (y.z - x.z) * t,
                                                 x.w + (y.w - x.w) * t));
}

ImU32 fade(ImU32 c, float a) {
    return (c & 0x00ffffffu) | ((ImU32)((float)(c >> 24) * std::min(1.0f, std::max(0.0f, a))) << 24);
}

// The club's colour

static float luminance(ImU32 c) {
    auto lin = [](float v) { return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f); };
    ImVec4 x = v4(c);
    return 0.2126f * lin(x.x) + 0.7152f * lin(x.y) + 0.0722f * lin(x.z);
}

float contrast(ImU32 a, ImU32 b) {
    float la = luminance(a), lb = luminance(b);
    return (std::max(la, lb) + 0.05f) / (std::min(la, lb) + 0.05f);
}

ImU32 ink_on(ImU32 back) { return contrast(back, PANE) >= contrast(back, INK) ? PANE : INK; }

void club_colour(bool has, unsigned rgb) {
    static float now[3] = {0x3a / 255.0f, 0x5b / 255.0f, 0xd9 / 255.0f};
    ImU32 want = has ? hex(rgb) : DEFAULT_CLUB;
    ImVec4 w = v4(want);
    float target[3] = {w.x, w.y, w.z};
    // The new colour fades in over about 0.24 s.
    float k = still() ? 1.0f : 1.0f - std::exp(-ImGui::GetIO().DeltaTime * 5.0f / 0.24f);
    for (int i = 0; i < 3; i++) {
        now[i] += (target[i] - now[i]) * k;
        if (std::fabs(target[i] - now[i]) < 0.002f)
            now[i] = target[i];
    }
    CLUB = ImGui::ColorConvertFloat4ToU32(ImVec4(now[0], now[1], now[2], 1.0f));
    CLUB_INK = ink_on(CLUB);
    // The accent is text and lines on white and on the selected row's wash too: darken a light colour (yellow, sky
    // blue) until it reads at 4.5:1 on both.
    ACC = CLUB;
    for (int i = 0; i < 24; i++) {
        SEL = mix(PANE, ACC, 0.10f);
        if (contrast(ACC, PANE) >= 4.5f && contrast(ACC, SEL) >= 4.5f)
            break;
        ACC = mix(ACC, INK, 0.12f);
    }
    ACC_SOFT = mix(PANE, ACC, 0.09f);
    SEL = mix(PANE, ACC, 0.10f);
}

// Click sounds: short tones made here, as the mockup's Web Audio kit (theme.h).

static SDL_AudioDeviceID audio = 0;
static bool audio_failed = false;
static int audio_rate = 44100;

void sound(Cue cue) {
    if (still() || muted || audio_failed)
        return;
    if (!audio) {
        if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
            audio_failed = true;
            return;
        }
        SDL_AudioSpec want{}, have{};
        want.freq = 44100;
        want.format = AUDIO_F32SYS;
        want.channels = 1;
        want.samples = 512;
        audio = SDL_OpenAudioDevice(nullptr, 0, &want, &have, SDL_AUDIO_ALLOW_FREQUENCY_CHANGE);
        if (!audio) {
            audio_failed = true;
            return;
        }
        audio_rate = have.freq;
        SDL_PauseAudioDevice(audio, 0);
    }
    // Hz, seconds, peak gain, wave (0 sine, 1 square, 2 triangle), as the mockup's table.
    struct Tone {
        float hz, length, gain;
        int wave;
    };
    static const Tone TONES[] = {{1800, 0.025f, 0.04f, 1}, {1200, 0.04f, 0.05f, 2}, {420, 0.12f, 0.05f, 0},
                                 {660, 0.10f, 0.07f, 0},   {880, 0.20f, 0.06f, 0}};
    const Tone &t = TONES[cue];
    bool rises = cue == OK || cue == ALERT; // a second note a fifth higher half way
    int n = (int)((t.length + 0.02f) * (float)audio_rate);
    std::vector<float> buf((size_t)n, 0.0f);
    double phase = 0.0;
    const double PI2 = 6.283185307179586;
    for (int i = 0; i < n; i++) {
        float sec = (float)i / (float)audio_rate;
        float hz = rises && sec >= t.length * 0.5f ? t.hz * 1.5f : t.hz;
        phase += PI2 * hz / audio_rate;
        if (phase > PI2)
            phase -= PI2;
        float x = t.wave == 1 ? (phase < PI2 * 0.5 ? 1.0f : -1.0f)
                  : t.wave == 2 ? (float)(2.0 * std::fabs(2.0 * (phase / PI2) - 1.0) - 1.0)
                                : (float)std::sin(phase);
        // Up to the peak in 8 ms, then down to nothing at the end, as exponential ramps.
        float g = sec < 0.008f ? 0.0001f * std::pow(t.gain / 0.0001f, sec / 0.008f)
                  : sec < t.length ? t.gain * std::pow(0.0001f / t.gain, (sec - 0.008f) / (t.length - 0.008f))
                                   : 0.0f;
        buf[(size_t)i] = x * g;
    }
    SDL_ClearQueuedAudio(audio);
    SDL_QueueAudio(audio, buf.data(), (Uint32)(buf.size() * sizeof(float)));
}

void sound_quit() {
    if (audio)
        SDL_CloseAudioDevice(audio);
    audio = 0;
}

void shadow(ImDrawList *dl, ImVec2 a, ImVec2 b, float rounding, float blur, float dy, float alpha, ImU32 colour) {
    // Rings outside the rectangle, lighter as they go out: a box-shadow of 0 dy blur.
    int rings = std::max(2, (int)blur);
    float step = blur / (float)rings;
    ImU32 rgb = colour & 0x00ffffffu;
    for (int i = 1; i <= rings; i++) {
        float r = step * (float)i, k = 1.0f - (float)i / (float)(rings + 1);
        int al = (int)(255.0f * alpha * k * k / (float)rings * 3.0f);
        if (al <= 0)
            continue;
        dl->AddRect(ImVec2(a.x - r, a.y - r + dy), ImVec2(b.x + r, b.y + r + dy), rgb | ((ImU32)std::min(al, 255) << 24),
                    rounding + r, 0, step + 0.6f);
    }
}

void window_shadow(float rounding, bool big) {
    ImDrawList *dl = ImGui::GetWindowDrawList();
    ImVec2 a = ImGui::GetWindowPos(), s = ImGui::GetWindowSize(), b(a.x + s.x, a.y + s.y);
    dl->PushClipRectFullScreen();
    if (big) { // 0 2px 6px rgba(16,24,40,.08), 0 24px 60px rgba(16,24,40,.22)
        shadow(dl, a, b, rounding, 40.0f, 18.0f, 0.10f);
        shadow(dl, a, b, rounding, 6.0f, 2.0f, 0.06f);
    } else { // 0 6px 18px rgba(16,24,40,.12)
        shadow(dl, a, b, rounding, 12.0f, 4.0f, 0.08f);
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
        float now = w->Scroll.y, k = still() ? 1.0f : 1.0f - std::exp(-ImGui::GetIO().DeltaTime * 18.0f);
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
    float w = width > 0.0f ? width : 11.0f + iw + (icon && !text.empty() ? 6.0f : 0.0f) + tw + 11.0f;
    ImVec2 at = ImGui::GetCursorScreenPos();
    ImGui::PushID(label ? label : icon);
    bool pressed = ImGui::InvisibleButton("##b", ImVec2(w, 28.0f)) && enabled;
    bool hover = enabled && ImGui::IsItemHovered(), held = enabled && ImGui::IsItemActive();
    float h = anim(ImGui::GetItemID(), hover);
    ImGui::PopID();
    if (pressed)
        sound(TICK);
    ImDrawList *dl = ImGui::GetWindowDrawList();
    // The main button lifts 1 px under the mouse; any button goes down 1 px while pressed.
    float dy = held ? 1.0f : primary && enabled ? -h : 0.0f;
    ImVec2 a(at.x, at.y + dy), b(at.x + w, at.y + 28.0f + dy);
    ImU32 fill, ink, icol;
    if (primary) {
        // The club's colour, a little lighter under the mouse, with a soft shadow in the colour (0 6px 16px 30%).
        fill = enabled ? mix(CLUB, PANE, 0.08f * h) : mix(CLUB, PANE, 0.55f);
        ink = icol = ink_on(fill);
        if (enabled)
            shadow(dl, ImVec2(a.x + 3.0f, a.y + 4.0f), ImVec2(b.x - 3.0f, b.y - 2.0f), 9.0f, 10.0f, 2.0f,
                   0.10f + 0.04f * h, CLUB);
    } else {
        fill = held ? SEG_BG : mix(PANE, HOVER, h);
        ink = !enabled ? FAINT : INK2;
        icol = !enabled ? FAINT : MUTE;
    }
    dl->AddRectFilled(a, b, fill, 9.0f);
    dl->AddRect(a, b, primary ? fill : mix(LINE, hex(0xcfd3da), h), 9.0f);
    float x = a.x + (w - (iw + (icon && !text.empty() ? 6.0f : 0.0f) + tw)) * 0.5f;
    float y = a.y + (28.0f - size_of(f)) * 0.5f;
    if (icon) {
        put(dl, f, ImVec2(x, y), icol, icon);
        x += iw + (text.empty() ? 0.0f : 6.0f);
    }
    if (!text.empty())
        put(dl, f, ImVec2(x, y), ink, text.c_str());
    return pressed;
}

bool icon_button(const char *id, const char *icon, bool enabled, float size, bool on_band) {
    ImVec2 at = ImGui::GetCursorScreenPos();
    bool pressed = ImGui::InvisibleButton(id, ImVec2(size, size)) && enabled;
    float h = anim(ImGui::GetItemID(), enabled && ImGui::IsItemHovered());
    if (pressed)
        sound(TICK);
    ImDrawList *dl = ImGui::GetWindowDrawList();
    ImVec2 b(at.x + size, at.y + size);
    ImU32 ink = enabled ? MUTE : FAINT;
    if (on_band) {
        // Glass on the band: white over a dark colour, a dark wash over a light one.
        bool light = CLUB_INK != PANE;
        ImU32 glass = light ? IM_COL32(0, 0, 0, 255) : IM_COL32(255, 255, 255, 255);
        dl->AddRectFilled(at, b, fade(glass, light ? 0.06f + 0.05f * h : 0.14f + 0.10f * h), 9.0f);
        dl->AddRect(at, b, fade(glass, light ? 0.18f : 0.30f), 9.0f);
        ink = CLUB_INK;
    } else {
        dl->AddRectFilled(at, b, mix(PANE, HOVER, h), 9.0f);
        dl->AddRect(at, b, mix(LINE, hex(0xcfd3da), h), 9.0f);
    }
    ImVec2 m = measure(fonts.body, icon);
    put(dl, fonts.body, ImVec2(at.x + (size - m.x) * 0.5f, at.y + (size - size_of(fonts.body)) * 0.5f), ink, icon);
    return pressed;
}

void header_band(ImDrawList *dl, ImVec2 a, ImVec2 b) {
    const float r = 14.0f;
    // 0 14px 34px in the club's colour at 30%.
    shadow(dl, ImVec2(a.x + 6.0f, a.y + 8.0f), ImVec2(b.x - 6.0f, b.y), r, 18.0f, 6.0f, 0.16f, CLUB);
    dl->AddRectFilled(a, b, CLUB, r);
    // Stripes at 115 degrees, 2 px wide every 14 px, white at 7 %, inside the band's rounded corners.
    dl->PushClipRect(a, b, true);
    ImU32 stripe = IM_COL32(255, 255, 255, 18);
    float h = b.y - a.y, run = h * 0.4663f; // tan(25 degrees): the stripe leans right as it goes up
    for (float x = a.x - run; x < b.x + run; x += 14.0f)
        dl->AddQuadFilled(ImVec2(x, b.y), ImVec2(x + 2.0f, b.y), ImVec2(x + 2.0f + run, a.y), ImVec2(x + run, a.y),
                          stripe);
    // The gloss: white at 14 % at the top, to nothing at 60 % of the height.
    float g = a.y + h * 0.6f;
    dl->AddRectFilledMultiColor(ImVec2(a.x, a.y + r * 0.5f), ImVec2(b.x, g), IM_COL32(255, 255, 255, 30),
                                IM_COL32(255, 255, 255, 30), IM_COL32(255, 255, 255, 0), IM_COL32(255, 255, 255, 0));
    dl->AddRectFilled(a, ImVec2(b.x, a.y + r * 0.5f + 0.5f), IM_COL32(255, 255, 255, 36), r,
                      ImDrawFlags_RoundCornersTop);
    dl->PopClipRect();
    // The corners again over the stripes: the clip is square.
    dl->AddRect(ImVec2(a.x - 0.5f, a.y - 0.5f), ImVec2(b.x + 0.5f, b.y + 0.5f), CLUB, r + 0.5f, 0, 1.0f);
}

bool bare_icon(const char *id, const char *icon, ImU32 colour, float size) {
    ImVec2 at = ImGui::GetCursorScreenPos();
    bool pressed = ImGui::InvisibleButton(id, ImVec2(size, size));
    if (pressed)
        sound(TICK);
    float h = anim(ImGui::GetItemID(), ImGui::IsItemHovered());
    ImDrawList *dl = ImGui::GetWindowDrawList();
    if (h > 0.0f)
        dl->AddRectFilled(at, ImVec2(at.x + size, at.y + size), mix(IM_COL32(0xec, 0xee, 0xf2, 0), hex(0xeceef2), h),
                          7.0f);
    ImVec2 m = measure(fonts.body, icon);
    put(dl, fonts.body, ImVec2(at.x + (size - m.x) * 0.5f, at.y + (size - size_of(fonts.body)) * 0.5f),
        mix(colour, INK2, h), icon);
    return pressed;
}

bool toggle(const char *id, bool *on) {
    ImVec2 at = ImGui::GetCursorScreenPos();
    bool pressed = ImGui::InvisibleButton(id, ImVec2(26.0f, 16.0f));
    if (pressed) {
        *on = !*on;
        sound(TICK);
    }
    ImDrawList *dl = ImGui::GetWindowDrawList();
    float t = anim(ImGui::GetItemID(), *on, 0.14f);
    dl->AddRectFilled(at, ImVec2(at.x + 26.0f, at.y + 16.0f), mix(hex(0xd5d8df), ACC, t), 8.0f);
    float x = at.x + 8.0f + 10.0f * t;
    dl->AddCircleFilled(ImVec2(x, at.y + 8.5f), 6.5f, IM_COL32(16, 24, 40, 24));
    dl->AddCircleFilled(ImVec2(x, at.y + 8.0f), 6.0f, PANE);
    return pressed;
}

bool tick(const char *id, bool *on, float shown) {
    ImVec2 at = ImGui::GetCursorScreenPos();
    bool pressed = ImGui::InvisibleButton(id, ImVec2(14.0f, 14.0f));
    if (pressed) {
        *on = !*on;
        sound(TICK);
    }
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
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 12.0f);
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


// The boxes to scale this frame: the root window's id and its scale.
static std::vector<std::pair<ImGuiID, float>> scaled;

void scale_window(float s) {
    ImGuiWindow *w = ImGui::GetCurrentWindow();
    if (w && s < 1.0f)
        scaled.emplace_back(w->ID, s);
}

void scale_windows() {
    ImGuiContext &g = *GImGui;
    for (const auto &k : scaled) {
        ImGuiWindow *root = ImGui::FindWindowByID(k.first);
        if (!root)
            continue;
        ImVec2 c(root->Pos.x + root->Size.x * 0.5f, root->Pos.y + root->Size.y * 0.5f);
        float s = k.second;
        auto at = [&](float x, float y) { return ImVec2(c.x + (x - c.x) * s, c.y + (y - c.y) * s); };
        for (ImGuiWindow *w : g.Windows) {
            if (w->RootWindow != root || !w->Active || !w->DrawList)
                continue;
            for (ImDrawVert &v : w->DrawList->VtxBuffer)
                v.pos = at(v.pos.x, v.pos.y);
            for (ImDrawCmd &cmd : w->DrawList->CmdBuffer) {
                ImVec2 a = at(cmd.ClipRect.x, cmd.ClipRect.y), b = at(cmd.ClipRect.z, cmd.ClipRect.w);
                cmd.ClipRect = ImVec4(a.x, a.y, b.x, b.y);
            }
        }
    }
    scaled.clear();
}

} // namespace theme
