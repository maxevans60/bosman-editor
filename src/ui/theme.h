// Look A ("pro tool", Q656): the colours, fonts, icons and small drawn widgets of every screen. The reference is
// lead-notes/ui-mockups/editor/scout-mockups.html, variant A, outside the repo.
// Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE).
#pragma once

#include <string>

#include "imgui.h"

// Lucide icons (third_party/lucide), as UTF-8 text in the private use area of the font.
#define ICON_SEARCH "\xEE\x85\x95"
#define ICON_PENCIL "\xEE\x87\xB9"
#define ICON_FILE "\xEE\x83\x84"
#define ICON_LOCK "\xEE\x84\x8F"
#define ICON_FOLDER_OPEN "\xEE\x89\x87"
#define ICON_FOLDER "\xEE\x83\x9C"
#define ICON_USER "\xEE\x86\x9F"
#define ICON_BRIEFCASE "\xEE\x81\xA6"
#define ICON_SHIELD "\xEE\x85\x9C"
#define ICON_PLUS "\xEE\x85\x81"
#define ICON_X "\xEE\x86\xB2"
#define ICON_CHEVRON_DOWN "\xEE\x81\xB1"
#define ICON_CHEVRON_LEFT "\xEE\x81\xB2"
#define ICON_BOOKMARK "\xEE\x81\xA4"
#define ICON_TABLE "\xEE\x86\x81"
#define ICON_COLUMNS "\xEE\x82\x9D"
#define ICON_COMPARE "\xEE\x89\x8A"
#define ICON_ARROW_UP "\xEE\x81\x8E"
#define ICON_DOWNLOAD "\xEE\x82\xB6"
#define ICON_CHECK "\xEE\x81\xB0"
#define ICON_EYE_OFF "\xEE\x82\xBF"
#define ICON_FILTER "\xEE\x83\x95"
#define ICON_LIST_FILTER "\xEE\x91\xA5"
#define ICON_ARROW_DOWN "\xEE\x81\x86"
#define ICON_TRASH "\xEE\x86\x8E"
#define ICON_ALERT "\xEE\x81\xBB"
#define ICON_HOUSE "\xEE\x83\xB8"
#define ICON_DRIVE "\xEE\x83\xB0"
#define ICON_CIRCLE_CHECK "\xEE\x88\xA6"
#define ICON_ROWS "\xEE\x96\x8F"
#define ICON_LIST_CHECKS "\xEE\x87\x90"

namespace theme {

// The colours of the mockup's variables (--bg, --pane, ...).
extern const ImU32 BG, PANE, LINE, LINE2, INK, INK2, MUTE, FAINT, ACC, ACC_SOFT, SEL, HEAD_BG, HOVER, SEG_BG,
    CHIP_BG, TRACK, CHECK_LINE, TIP_BG, TIP_INK, RED, RED_SOFT, GREEN, GREEN_SOFT;
// The four colours of an ability bar, low to high, and the text and back of the four attribute bands.
extern const ImU32 ABILITY[4], BAND_INK[4], BAND_BG[4];
ImVec4 v4(ImU32 c);

struct Fonts {
    ImFont *body = nullptr;   // Inter 13, with the icons
    ImFont *medium = nullptr; // Inter Medium 13, with the icons
    ImFont *small = nullptr;  // Inter 12, with the icons
    ImFont *small_medium = nullptr;
    ImFont *chip = nullptr;  // Inter SemiBold 12: the attribute chips
    ImFont *label = nullptr; // Inter SemiBold 11.5: section headings, with the icons
    ImFont *count = nullptr; // Inter SemiBold 14
    ImFont *card = nullptr;  // Inter SemiBold 16
    ImFont *title = nullptr; // Inter SemiBold 17
    ImFont *kpi = nullptr;   // Inter SemiBold 20
    ImFont *mono = nullptr;  // JetBrains Mono 11.5
};
extern Fonts fonts;

// Builds the fonts for a screen with scale pixels to a point. Call before the font texture is made.
void load_fonts(float scale);
// Sets the colours and the sizes of Dear ImGui to look A.
void apply_style();

// Motion. instant: no motion (the screenshot tour). anim: a value that moves from 0 to 1 while on is true, and back,
// in about seconds; one per id. ease: a smooth curve on 0 to 1.
extern bool instant;
float anim(ImGuiID id, bool on, float seconds = 0.12f);
float ease(float t);
ImU32 mix(ImU32 a, ImU32 b, float t);
// A soft shadow round the window that is being drawn (a menu, a box, a tooltip).
void window_shadow(float rounding = 8.0f);
// BeginPopup and BeginPopupModal with the shadow.
bool begin_popup(const char *id, ImGuiWindowFlags flags = 0);
// Gives the digits 0 to 9 of each font one width, so that numbers line up in columns (Inter's figures differ in
// width, and Dear ImGui cannot switch on the font's fixed-width figures). Call after the font texture is built.
void tabular_digits();
// Mouse wheel steps that the window moves through smoothly (a mouse wheel, not a trackpad). Call once a frame.
void smooth_scroll(float wheel_steps);

// Widgets drawn in the look. Each returns true on a click.
// A button 28 high with a 1 px border: an icon, a label or both. primary: the blue button.
bool button(const char *icon, const char *label, bool enabled = true, bool primary = false, float width = 0.0f);
// A square button 28 by 28 with an icon.
bool icon_button(const char *id, const char *icon, bool enabled = true, float size = 28.0f);
// An icon with no frame (the x of a filter row, the + of a heading).
bool bare_icon(const char *id, const char *icon, ImU32 colour, float size = 20.0f);
// A switch, 26 by 16.
bool toggle(const char *id, bool *on);
// A tick box, 14 by 14. shown: 0 to 1, how much it shows (it still takes clicks at 0).
bool tick(const char *id, bool *on, float shown = 1.0f);
// A dark tooltip for the last item, after a short rest of the mouse. A line break starts a grey hint line.
void tip(const char *text);
// The screenshot tour: a tooltip whose text starts with this shows without the mouse.
extern std::string forced_tip;
// An attribute value in a coloured chip, min 24 by 17.
void band_chip(double value, const char *text);
// A small bar and the number at its right, as the results show an ability. width: the bar.
void ability_bar(double value, const char *text, float bar_width = 26.0f, float number_width = 26.0f);
// A line across the window at the cursor, in LINE2 (or colour).
void rule(ImU32 colour = 0);
// Text in a colour and font. nullptr font: the font in use.
void text(ImFont *font, ImU32 colour, const char *s);
// Text with an icon before it.
void icon_text(const char *icon, ImU32 icon_colour, ImFont *font, ImU32 colour, const char *s);
// Section heading: small, grey, semi-bold, such as FILTERS.
void heading(const char *s, const char *icon = nullptr);
// A message box drawn inline: red for a refusal, green for a done message.
void callout(bool error, const char *title, const char *body);

} // namespace theme
