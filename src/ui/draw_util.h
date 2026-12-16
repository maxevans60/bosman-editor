// The small drawn pieces that the Scout and Edit screens share: text in a font, panes, field boxes, list rows, tabs
// and modals, in the look of theme.h.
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

static const float TOP = 48.0f, SIDE = 268.0f, DRAWER = 384.0f, BAR = 48.0f, STATUS = 28.0f, TABS_H = 36.0f;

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
    dl->AddRectFilled(at, ImVec2(at.x + w, at.y + 26.0f), PANE, 8.0f);
    dl->AddRect(at, ImVec2(at.x + w, at.y + 26.0f), mix(LINE, CHECK_LINE, t), 8.0f);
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
    if (pressed)
        sound(TICK);
    float t = anim(ImGui::GetItemID(), hover);
    float o = anim(ImGui::GetItemID() + 1, on, 0.15f);
    ImDrawList *dl = ImGui::GetWindowDrawList();
    ImU32 hover_back = IM_COL32(0xe9, 0xeb, 0xef, 255);
    if (o > 0.0f || t > 0.0f)
        dl->AddRectFilled(at, ImVec2(at.x + w, at.y + h), mix(fade(hover_back, t), SEL, o), 9.0f);
    float y = at.y + (h - fsize(font)) * 0.5f;
    ImU32 rest = icon == std::string(ICON_BOOKMARK) ? FAINT : MUTE;
    put(font, ImVec2(at.x + 8.0f, y), mix(rest, ACC, o), icon);
    put(font, ImVec2(at.x + 34.0f, y), mix(INK2, ACC, o), name);
    if (count && *count) {
        ImVec2 m = measure(fonts.small, count);
        put(fonts.small, ImVec2(at.x + w - 8.0f - m.x, at.y + (h - fsize(fonts.small)) * 0.5f), mix(FAINT, ACC, o),
            count);
    }
    return pressed;
}

// A text box with an icon inside at the left, such as "Find by name".
static inline bool search_box(const char *id, const char *hint, char *buf, size_t size, float w) {
    ImVec2 at = ImGui::GetCursorScreenPos();
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(30.0f, 6.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 9.0f);
    ImGui::SetNextItemWidth(w);
    bool changed = ImGui::InputTextWithHint(id, hint, buf, size);
    ImGui::PopStyleVar(2);
    float h = ImGui::GetItemRectSize().y;
    put(fonts.small, ImVec2(at.x + 10.0f, at.y + (h - fsize(fonts.small)) * 0.5f), FAINT, ICON_SEARCH);
    return changed;
}

// A segmented control: Scout and Edit, save or database. The white marker slides to the chosen part in 0.24 s.
static inline int segmented(const char *id, const char *const *names, const char *const *icons, int count, int on,
                     const bool *enabled = nullptr, const char *const *tips = nullptr) {
    ImGui::PushID(id);
    ImVec2 at = ImGui::GetCursorScreenPos();
    ImFont *f = fonts.medium;
    float w = 6.0f;
    std::vector<float> widths;
    for (int i = 0; i < count; i++) {
        float iw = icons && icons[i] ? measure(f, icons[i]).x + 6.0f : 0.0f;
        widths.push_back(26.0f + iw + measure(f, names[i]).x);
        w += widths.back();
    }
    ImDrawList *dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(at, ImVec2(at.x + w, at.y + 30.0f), SEG_BG, 10.0f);
    // The marker: under the chosen part, gliding from the last one.
    float x = at.x + 3.0f, mx = x;
    for (int i = 0; i < on && i < count; i++)
        mx += widths[i];
    if (on >= 0 && on < count) {
        float gx = glide(ImGui::GetID("##marker x"), mx - at.x) + at.x;
        float gw = glide(ImGui::GetID("##marker w"), widths[on]);
        ImVec2 a(gx, at.y + 3.0f), b(gx + gw, at.y + 27.0f);
        shadow(dl, a, b, 8.0f, 3.0f, 1.0f, 0.10f);
        dl->AddRectFilled(a, b, PANE, 8.0f);
    }
    int clicked = -1;
    for (int i = 0; i < count; i++) {
        bool can = !enabled || enabled[i];
        ImGui::SetCursorScreenPos(ImVec2(x, at.y + 3.0f));
        ImGui::PushID(i);
        if (ImGui::InvisibleButton("##seg", ImVec2(widths[i], 24.0f)) && can) {
            clicked = i;
            if (i != on)
                sound(TAB);
        }
        ImGui::PopID();
        if (tips && tips[i])
            tip(tips[i]);
        float t = anim(ImGui::GetID(names[i]), i == on, 0.24f);
        ImU32 ink = can ? mix(MUTE, INK, t) : CHECK_LINE;
        float tx = x + 13.0f, ty = at.y + (30.0f - fsize(f)) * 0.5f;
        if (icons && icons[i]) {
            put(f, ImVec2(tx, ty), ink, icons[i]);
            tx += measure(f, icons[i]).x + 6.0f;
        }
        put(f, ImVec2(tx, ty), ink, names[i]);
        x += widths[i];
    }
    ImGui::SetCursorScreenPos(at);
    ImGui::Dummy(ImVec2(w, 30.0f));
    ImGui::PopID();
    return clicked;
}

// The tabs of the drawer, in a grey track as wide as the room from the cursor less right_margin: a white marker with a
// line in the accent at its foot slides to the chosen tab in 0.24 s. TABS_H high.
static inline int tabs(const char *id, const char *const *names, const char *const *counts, int count, int on,
                       float right_margin = 16.0f) {
    ImGui::PushID(id);
    ImVec2 at = ImGui::GetCursorScreenPos();
    ImDrawList *dl = ImGui::GetWindowDrawList();
    float room = ImGui::GetWindowPos().x + ImGui::GetWindowWidth() - right_margin - at.x;
    std::vector<float> widths;
    float natural = 0.0f;
    for (int i = 0; i < count; i++) {
        float w = measure(fonts.medium, names[i]).x + 20.0f;
        if (counts && counts[i])
            w += measure(fonts.small, counts[i]).x + 16.0f;
        widths.push_back(w);
        natural += w;
    }
    // The tabs share the room: each gets its own width and an equal part of what is left.
    float extra = std::max(0.0f, (room - 6.0f - natural) / (float)std::max(1, count));
    for (float &w : widths)
        w += extra;
    float total = 6.0f;
    for (float w : widths)
        total += w;
    dl->AddRectFilled(at, ImVec2(at.x + total, at.y + TABS_H), IM_COL32(0xf0, 0xf1, 0xf4, 255), 11.0f);
    float mx = at.x + 3.0f;
    for (int i = 0; i < on && i < count; i++)
        mx += widths[i];
    if (on >= 0 && on < count) {
        float gx = glide(ImGui::GetID("##marker x"), mx - at.x) + at.x;
        float gw = glide(ImGui::GetID("##marker w"), widths[on]);
        ImVec2 a(gx, at.y + 3.0f), b(gx + gw, at.y + TABS_H - 3.0f);
        shadow(dl, a, b, 8.0f, 3.0f, 1.0f, 0.10f);
        dl->AddRectFilled(a, b, PANE, 8.0f);
        // inset 0 -2px 0 var(--acc): a line at the foot, inside the corners.
        dl->AddRectFilled(ImVec2(a.x + 6.0f, b.y - 2.0f), ImVec2(b.x - 6.0f, b.y), ACC, 1.0f);
    }
    float x = at.x + 3.0f;
    int clicked = -1;
    for (int i = 0; i < count; i++) {
        ImGui::SetCursorScreenPos(ImVec2(x, at.y + 3.0f));
        ImGui::PushID(i);
        if (ImGui::InvisibleButton("##tab", ImVec2(widths[i], TABS_H - 6.0f))) {
            clicked = i;
            if (i != on)
                sound(TAB);
        }
        bool hover = ImGui::IsItemHovered();
        ImGui::PopID();
        float t = anim(ImGui::GetID(names[i]), i == on, 0.24f);
        ImFont *f = fonts.medium;
        float cw = counts && counts[i] ? measure(fonts.small, counts[i]).x + 10.0f : 0.0f;
        float lw = measure(f, names[i]).x + (cw ? cw + 6.0f : 0.0f);
        float tx = x + (widths[i] - lw) * 0.5f, ty = at.y + (TABS_H - fsize(f)) * 0.5f;
        put(f, ImVec2(tx, ty), mix(hover ? INK2 : MUTE, INK, t), names[i]);
        if (cw) {
            float cx = tx + measure(f, names[i]).x + 6.0f;
            float cy = at.y + TABS_H * 0.5f;
            dl->AddRectFilled(ImVec2(cx, cy - 8.0f), ImVec2(cx + cw, cy + 8.0f), mix(PANE, SEG_BG, 1.0f - t * 0.5f),
                              8.0f);
            put(fonts.small, ImVec2(cx + 5.0f, cy - fsize(fonts.small) * 0.5f), FAINT, counts[i]);
        }
        x += widths[i];
    }
    ImGui::SetCursorScreenPos(at);
    ImGui::Dummy(ImVec2(total, TABS_H));
    ImGui::PopID();
    return clicked;
}

// Escape in a box: it closes the box only when nothing inside it took the key. A list or menu open over the box, or a
// text field being typed in, closes with Escape first, and the box stays (ImGui closes such a popup before the frame
// draws, so the frame before is asked). Call it once a frame, inside the box.
static inline bool escape_closes_box() {
    ImGuiContext &g = *GImGui;
    static ImGuiID last_box = 0;
    static int last_frame = -1;
    static bool last_busy = false;
    ImGuiID box = g.CurrentWindow ? g.CurrentWindow->ID : 0;
    bool busy = g.OpenPopupStack.Size > g.BeginPopupStack.Size || ImGui::IsAnyItemActive();
    bool was_busy = last_box == box && last_frame == g.FrameCount - 1 && last_busy;
    last_box = box;
    last_frame = g.FrameCount;
    last_busy = busy;
    return !busy && !was_busy && ImGui::IsKeyPressed(ImGuiKey_Escape, false);
}

// The words of a modal's question and its two buttons. Returns 1 for the first button, 2 for the second, else 0.
static inline int modal_buttons(const char *yes, const char *no) {
    ImGui::Spacing();
    ImGui::Spacing();
    int answer = 0;
    if (button(nullptr, yes, true, true))
        answer = 1;
    ImGui::SameLine(0.0f, 8.0f);
    if (button(nullptr, no) || escape_closes_box())
        answer = 2;
    return answer;
}

// A box over the window: rounded 16, a deep shadow, the title in the heading font. It opens with a 6 px drop and a
// scale from 0.98 to 1 in 0.24 s while the window behind dims.
static inline bool begin_modal(const char *name) {
    ImGuiID key = ImGui::GetID(name);
    float in = anim(key, ImGui::IsPopupOpen(name), 0.24f, OUT);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(22, 18));
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 16.0f);
    ImGui::PushStyleColor(ImGuiCol_PopupBg, v4(PANE));
    ImGui::PushStyleColor(ImGuiCol_Border, v4(IM_COL32(16, 24, 40, 16)));
    const ImGuiViewport *vp = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(vp->WorkPos.x + vp->WorkSize.x * 0.5f,
                                   vp->WorkPos.y + vp->WorkSize.y * 0.4f - 6.0f * (1.0f - in)),
                            ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    bool open = ImGui::BeginPopupModal(name, nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoTitleBar);
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(2);
    if (open) {
        scale_window(0.98f + 0.02f * in);
        window_shadow(16.0f, true);
        // The name up to "##" is the title.
        const char *end = std::strstr(name, "##");
        std::string title(name, end ? (size_t)(end - name) : std::strlen(name));
        text(fonts.box, INK, title.c_str());
        ImGui::Spacing();
    }
    return open;
}

} // namespace draw
