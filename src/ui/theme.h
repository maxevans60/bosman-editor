// The look (Q678, look 2 "Club colour"): the colours, fonts, icons, motion, click sounds and small drawn widgets of every
// screen. Light panes; the accent, the drawer's header band and the main button take the colour of the club of the row
// the drawer shows. The reference is lead-notes/ui-mockups/editor/premium-look-mockups.html, look 2, outside the repo.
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
#define ICON_VOLUME "\xEE\x86\xAB"
#define ICON_VOLUME_X "\xEE\x86\xAC"

namespace theme {

// The colours of the mockup's variables (--bg, --pane, ...).
extern const ImU32 BG, PANE, LINE, LINE2, INK, INK2, MUTE, FAINT, HEAD_BG, HOVER, SEG_BG, CHIP_BG, TRACK, CHECK_LINE,
    TIP_BG, TIP_INK, RED, RED_SOFT, GREEN, GREEN_SOFT;
// The colours that follow the club (--club, --clubInk, --acc, ...), set by club_colour once a frame. CLUB: the club's
// colour, for the drawer's header band and the main button; CLUB_INK: dark or light text on it, by contrast. ACC: the
// club's colour made dark enough for text on white; ACC_SOFT and SEL: pale washes of it.
extern ImU32 CLUB, CLUB_INK, ACC, ACC_SOFT, SEL;
// The accent with no club: the blue of the look.
extern const ImU32 DEFAULT_CLUB;
// The four colours of an ability bar, low to high, and the text and back of the four attribute bands.
extern const ImU32 ABILITY[4], BAND_INK[4], BAND_BG[4];
ImVec4 v4(ImU32 c);

struct Fonts {
    ImFont *body = nullptr;   // Barlow 14, with the icons
    ImFont *medium = nullptr; // Barlow Medium 14, with the icons
    ImFont *small = nullptr;  // Barlow 12.5, with the icons
    ImFont *small_medium = nullptr;
    ImFont *chip = nullptr;  // Barlow SemiBold 12.5: the attribute chips
    ImFont *label = nullptr; // Barlow SemiBold 11.5: section headings, with the icons
    ImFont *count = nullptr; // Barlow Semi Condensed SemiBold 16
    ImFont *name = nullptr;  // Barlow Semi Condensed SemiBold 15: the names of the results
    ImFont *card = nullptr;  // Barlow Semi Condensed SemiBold 17
    ImFont *title = nullptr; // Barlow Semi Condensed SemiBold 23: the drawer's name
    ImFont *box = nullptr;   // Barlow Semi Condensed SemiBold 21: the title of a box
    ImFont *kpi = nullptr;   // Barlow Semi Condensed SemiBold 22
    ImFont *mark = nullptr;  // Barlow Semi Condensed Bold 13: the "B" of the top bar
    ImFont *mono = nullptr;  // JetBrains Mono 11.5
};
extern Fonts fonts;

// Builds the fonts for a screen with scale pixels to a point. Call before the font texture is made.
void load_fonts(float scale);
// Sets the colours and the sizes of Dear ImGui to look A.
void apply_style();

// The accent of this frame: the club's colour as 0xRRGGBB, or none (the default blue). A new colour fades in over
// 0.24 s. Call once a frame before the screens draw.
void club_colour(bool has, unsigned rgb);
// Dark or light text on a colour, whichever has more contrast (WCAG).
ImU32 ink_on(ImU32 back);
// The contrast ratio of two colours (WCAG), 1 to 21.
float contrast(ImU32 a, ImU32 b);

// Motion. instant: no motion (the screenshot tour and the edit script). reduced: the system asks for reduced motion,
// so every move stops at its end state and no sound plays. still(): either.
extern bool instant, reduced;
inline bool still() { return instant || reduced; }
// The curve of a move: SMOOTH (in and out), OUT (cubic ease out, as cubic-bezier(.2,.8,.2,1)) or POP (out with a
// small overshoot, as cubic-bezier(.2,1.3,.4,1)).
enum Curve { SMOOTH, OUT, POP };
// anim: a value that moves from 0 to 1 while on is true, and back, in about seconds; one per id, from 0 for a new id.
// ease: the curves.
float anim(ImGuiID id, bool on, float seconds = 0.15f, Curve curve = SMOOTH);
float ease(float t, Curve curve = SMOOTH);
// A value that glides to target in about seconds (the slide of a tab's marker); one per id. The first call starts at
// target.
float glide(ImGuiID id, float target, float seconds = 0.24f);
ImU32 mix(ImU32 a, ImU32 b, float t);
// The colour with its alpha times a (0 to 1).
ImU32 fade(ImU32 c, float a);

// Click sounds, as the mockup's sound kit: TICK (buttons, steppers, a row), TAB (tabs, Scout or Edit), PAGE (Players,
// Staff or Clubs, the drawer opens), OK (a write that worked), ALERT (a check or write that refuses). A sound plays
// only after a click or a key; a later sound in the same frame takes the place of the first. No sound while still().
// muted: the Sound switch in the top bar is off.
extern bool muted;
enum Cue { TICK, TAB, PAGE, OK, ALERT };
void sound(Cue cue);
// Closes the sound device (at the end).
void sound_quit();

// A soft shadow under a rectangle: blur px wide, dy lower, alpha (0 to 1) at the edge, in colour (rgb).
void shadow(ImDrawList *dl, ImVec2 a, ImVec2 b, float rounding, float blur, float dy, float alpha,
            ImU32 colour = IM_COL32(16, 24, 40, 255));
// A soft shadow round the window that is being drawn (a menu or a tooltip). big: a box's deep shadow.
void window_shadow(float rounding = 8.0f, bool big = false);
// BeginPopup and BeginPopupModal with the shadow.
bool begin_popup(const char *id, ImGuiWindowFlags flags = 0);
// Gives the digits 0 to 9 of each font one width, so that numbers line up in columns (Dear ImGui cannot switch on a
// font's fixed-width figures). Call after the font texture is built.
void tabular_digits();
// Mouse wheel steps that the window moves through smoothly (a mouse wheel, not a trackpad). Call once a frame.
void smooth_scroll(float wheel_steps);
// A box that opens grows from scale s (below 1) to 1 about its centre: call it inside the box, each frame of its
// opening. scale_windows, once a frame after the drawing and before ImGui::Render, scales what the box and its child
// windows drew in that frame. The mouse acts on the box at its full size, which it reaches in 0.24 s.
void scale_window(float s);
void scale_windows();

// Widgets drawn in the look. Each returns true on a click.
// A button 28 high with a 1 px border: an icon, a label or both. primary: the main button, in the club's colour.
bool button(const char *icon, const char *label, bool enabled = true, bool primary = false, float width = 0.0f);
// A square button 28 by 28 with an icon. on_band: a glass button on the drawer's header band.
bool icon_button(const char *id, const char *icon, bool enabled = true, float size = 28.0f, bool on_band = false);
// The drawer's header band from a to b: the club's colour with fine stripes, a gloss and a shadow in the colour.
void header_band(ImDrawList *dl, ImVec2 a, ImVec2 b);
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
