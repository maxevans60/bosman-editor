// The small drawn pieces that the Scout and Edit screens share: text in a font, panes, field boxes, list rows, tabs
// and modals, in look A (theme.h).
// Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE).
#pragma once

#include <cfloat>
#include <cmath>
#include <cstring>
#include <string>
#include <vector>

#include "imgui.h"
#include "imgui_internal.h"
#include "theme.h"

namespace draw {
using namespace theme;

static const float TOP = 44.0f, SIDE = 268.0f, DRAWER = 384.0f, BAR = 48.0f, STATUS = 28.0f;

// Text drawn with a font of its own, as theme.cpp does.
static inline float fsize(ImFont *f) { return f->FontSize * ImGui::GetIO().FontGlobalScale; }
static inline ImVec2 measure(ImFont *f, const char *s) { return f->CalcTextSizeA(fsize(f), FLT_MAX, 0.0f, s); }
static inline void put(ImFont *f, ImVec2 at, ImU32 col, const char *s) {
    ImGui::GetWindowDrawList()->AddText(f, fsize(f), ImVec2(std::floor(at.x), std::floor(at.y)), col, s);
}

// Text that ends in "..." where it does not fit, from the cursor to max_x.
static inline void clipped(ImFont *f, ImU32 col, const char *s, float max_x, bool right = false) {
    ImGui::PushFont(f);
    ImVec2 at = ImGui::GetCursorScreenPos(), m = ImGui::CalcTextSize(s);
    float line = ImGui::GetTextLineHeight();
    if (right && m.x < max_x - at.x)
        at.x = max_x - m.x;
    if (m.x <= max_x - at.x + 1.0f) {
        put(f, at, col, s);
    } else {
        ImGui::PushStyleColor(ImGuiCol_Text, v4(col));
        ImGui::RenderTextEllipsis(ImGui::GetWindowDrawList(), at, ImVec2(max_x, at.y + line), max_x, max_x, s,
                                  nullptr, &m);
        ImGui::PopStyleColor();
    }
    ImGui::Dummy(ImVec2(std::min(m.x, std::max(0.0f, max_x - at.x)), line));
    ImGui::PopFont();
}

// A pane: a child window with a white back and its own padding.
static inline bool begin_pane(const char *id, ImVec2 size, ImVec2 pad, ImU32 back = PANE, ImGuiWindowFlags flags = 0) {
    ImGui::PushStyleColor(ImGuiCol_ChildBg, v4(back));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, pad);
    bool open = ImGui::BeginChild(id, size, ImGuiChildFlags_AlwaysUseWindowPadding, flags);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    return open;
}

// A line along an edge of the last pane drawn (for borders between panes).
static inline void edge_right() {
    ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    ImGui::GetWindowDrawList()->AddLine(ImVec2(b.x - 0.5f, a.y), ImVec2(b.x - 0.5f, b.y), LINE);
}

// A field of the sidebar's filter rows: a framed box with a text and, for a menu, a chevron. Returns a click.
static inline bool field_box(const char *id, const char *s, float w, bool chevron, bool centre, ImU32 ink = INK) {
    ImVec2 at = ImGui::GetCursorScreenPos();
    bool pressed = ImGui::InvisibleButton(id, ImVec2(w, 26.0f));
    float t = anim(ImGui::GetItemID(), ImGui::IsItemHovered());
    ImDrawList *dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(at, ImVec2(at.x + w, at.y + 26.0f), PANE, 6.0f);
    dl->AddRect(at, ImVec2(at.x + w, at.y + 26.0f), mix(LINE, CHECK_LINE, t), 6.0f);
    float room = w - 14.0f - (chevron ? 16.0f : 0.0f);
    ImVec2 m = measure(fonts.body, s);
    float x = centre ? at.x + (w - m.x) * 0.5f : at.x + 7.0f;
    ImGui::SetCursorScreenPos(ImVec2(x, at.y + (26.0f - fsize(fonts.body)) * 0.5f));
    clipped(fonts.body, ink, s, at.x + 7.0f + room);
    ImGui::SetCursorScreenPos(at);
    ImGui::Dummy(ImVec2(w, 26.0f));
    if (chevron)
        put(fonts.small, ImVec2(at.x + w - 20.0f, at.y + (26.0f - fsize(fonts.small)) * 0.5f), FAINT,
            ICON_CHEVRON_DOWN);
    return pressed;
}

// A row of a list in the sidebar: an icon, a name and a count at the right. Returns a click.
static inline bool list_row(const char *id, const char *icon, const char *name, const char *count, bool on, float h,
                     ImFont *font, bool *hovered = nullptr) {
    ImVec2 at = ImGui::GetCursorScreenPos();
    float w = ImGui::GetContentRegionAvail().x;
    bool pressed = ImGui::InvisibleButton(id, ImVec2(w, h));
    bool hover = ImGui::IsItemHovered();
    if (hovered)
        *hovered = hover;
    float t = anim(ImGui::GetItemID(), hover);
    ImDrawList *dl = ImGui::GetWindowDrawList();
    if (on)
        dl->AddRectFilled(at, ImVec2(at.x + w, at.y + h), SEL, 6.0f);
    else if (t > 0.0f)
        dl->AddRectFilled(at, ImVec2(at.x + w, at.y + h), mix(IM_COL32(0xf6, 0xf7, 0xf9, 0), HOVER, t), 6.0f);
    float y = at.y + (h - fsize(font)) * 0.5f;
    put(font, ImVec2(at.x + 8.0f, y), on ? ACC : icon == std::string(ICON_BOOKMARK) ? FAINT : MUTE, icon);
    put(font, ImVec2(at.x + 34.0f, y), on ? ACC : INK2, name);
    if (count && *count) {
        ImVec2 m = measure(fonts.small, count);
        put(fonts.small, ImVec2(at.x + w - 8.0f - m.x, at.y + (h - fsize(fonts.small)) * 0.5f),
            on ? theme::ACC : FAINT, count);
    }
    return pressed;
}

// A text box with an icon inside at the left, such as "Find by name".
static inline bool search_box(const char *id, const char *hint, char *buf, size_t size, float w) {
    ImVec2 at = ImGui::GetCursorScreenPos();
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(30.0f, 6.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 7.0f);
    ImGui::SetNextItemWidth(w);
    bool changed = ImGui::InputTextWithHint(id, hint, buf, size);
    ImGui::PopStyleVar(2);
    float h = ImGui::GetItemRectSize().y;
    put(fonts.small, ImVec2(at.x + 10.0f, at.y + (h - fsize(fonts.small)) * 0.5f), FAINT, ICON_SEARCH);
    return changed;
}

// A segmented control: the tabs of a pane, or Scout and Edit.
static inline int segmented(const char *id, const char *const *names, const char *const *icons, int count, int on,
                     const bool *enabled = nullptr, const char *const *tips = nullptr) {
    ImGui::PushID(id);
    ImVec2 at = ImGui::GetCursorScreenPos();
    ImFont *f = fonts.medium;
    float w = 4.0f;
    std::vector<float> widths;
    for (int i = 0; i < count; i++) {
        float iw = icons && icons[i] ? measure(f, icons[i]).x + 6.0f : 0.0f;
        widths.push_back(22.0f + iw + measure(f, names[i]).x);
        w += widths.back();
    }
    ImDrawList *dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(at, ImVec2(at.x + w, at.y + 28.0f), SEG_BG, 7.0f);
    float x = at.x + 2.0f;
    int clicked = -1;
    for (int i = 0; i < count; i++) {
        bool can = !enabled || enabled[i];
        ImGui::SetCursorScreenPos(ImVec2(x, at.y + 2.0f));
        ImGui::PushID(i);
        if (ImGui::InvisibleButton("##seg", ImVec2(widths[i], 24.0f)) && can)
            clicked = i;
        ImGui::PopID();
        if (tips && tips[i])
            tip(tips[i]);
        ImVec2 a(x, at.y + 2.0f), b(x + widths[i], at.y + 26.0f);
        if (i == on) {
            dl->AddRectFilled(ImVec2(a.x, a.y + 1.0f), ImVec2(b.x, b.y + 1.0f), IM_COL32(16, 24, 40, 20), 5.0f);
            dl->AddRectFilled(a, b, PANE, 5.0f);
            dl->AddRect(a, b, IM_COL32(16, 24, 40, 16), 5.0f);
        }
        ImU32 ink = i == on ? INK : can ? MUTE : CHECK_LINE;
        float tx = x + 11.0f, ty = at.y + (28.0f - fsize(f)) * 0.5f;
        if (icons && icons[i]) {
            put(f, ImVec2(tx, ty), ink, icons[i]);
            tx += measure(f, icons[i]).x + 6.0f;
        }
        put(f, ImVec2(tx, ty), ink, names[i]);
        x += widths[i];
    }
    ImGui::SetCursorScreenPos(at);
    ImGui::Dummy(ImVec2(w, 28.0f));
    ImGui::PopID();
    return clicked;
}

// Underlined tabs, as the drawer's Attributes and All values.
static inline int tabs(const char *id, const char *const *names, const char *const *counts, int count, int on) {
    ImGui::PushID(id);
    ImVec2 at = ImGui::GetCursorScreenPos();
    ImDrawList *dl = ImGui::GetWindowDrawList();
    float x = at.x;
    int clicked = -1;
    for (int i = 0; i < count; i++) {
        float w = measure(fonts.medium, names[i]).x;
        float cw = counts && counts[i] ? measure(fonts.small, counts[i]).x + 10.0f : 0.0f;
        ImGui::SetCursorScreenPos(ImVec2(x, at.y));
        ImGui::PushID(i);
        if (ImGui::InvisibleButton("##tab", ImVec2(w + (cw ? cw + 6.0f : 0.0f), 32.0f)))
            clicked = i;
        ImGui::PopID();
        float ty = at.y + (32.0f - fsize(fonts.medium)) * 0.5f;
        put(fonts.medium, ImVec2(x, ty), i == on ? INK : MUTE, names[i]);
        if (cw) {
            float cx = x + w + 6.0f;
            dl->AddRectFilled(ImVec2(cx, at.y + 9.0f), ImVec2(cx + cw, at.y + 23.0f), CHIP_BG, 4.0f);
            put(fonts.small, ImVec2(cx + 5.0f, at.y + (32.0f - fsize(fonts.small)) * 0.5f), FAINT, counts[i]);
        }
        if (i == on)
            dl->AddRectFilled(ImVec2(x, at.y + 30.0f), ImVec2(x + w + (cw ? cw + 6.0f : 0.0f), at.y + 32.0f), INK);
        x += w + (cw ? cw + 6.0f : 0.0f) + 16.0f;
    }
    ImGui::SetCursorScreenPos(at);
    ImGui::Dummy(ImVec2(x - at.x, 32.0f));
    ImGui::PopID();
    return clicked;
}

// The words of a modal's question and its two buttons. Returns 1 for the first button, 2 for the second, else 0.
static inline int modal_buttons(const char *yes, const char *no) {
    ImGui::Spacing();
    ImGui::Spacing();
    int answer = 0;
    if (button(nullptr, yes, true, true))
        answer = 1;
    ImGui::SameLine(0.0f, 8.0f);
    if (button(nullptr, no) || ImGui::IsKeyPressed(ImGuiKey_Escape))
        answer = 2;
    return answer;
}

static inline bool begin_modal(const char *name) {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(20, 18));
    ImGui::PushStyleColor(ImGuiCol_PopupBg, v4(PANE));
    const ImGuiViewport *vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x * 0.5f, vp->WorkPos.y + vp->WorkSize.y * 0.4f),
                            ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    bool open = ImGui::BeginPopupModal(name, nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoTitleBar);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
    if (open) {
        window_shadow(ImGui::GetStyle().PopupRounding);
        // The name up to "##" is the title.
        const char *end = std::strstr(name, "##");
        std::string title(name, end ? (size_t)(end - name) : std::strlen(name));
        text(fonts.count, INK, title.c_str());
        ImGui::Spacing();
    }
    return open;
}

} // namespace draw
