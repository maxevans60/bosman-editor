// The window's icon (the "B" mark of the top bar), on a Mac a title bar in the colour of the top bar, and whether the
// system asks for reduced motion.
// Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE).
#include "platform.h"

#include <SDL_syswm.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#ifndef SPI_GETCLIENTAREAANIMATION
#define SPI_GETCLIENTAREAANIMATION 0x1042 // Windows Vista and later; older mingw headers lack it
#endif
#endif

// Dear ImGui keeps its own copy of stb_truetype private to imgui_draw.cpp; this is a second private copy.
#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wshadow"
#endif
#include "imstb_truetype.h"
#if defined(__GNUC__) || defined(__clang__)
#pragma GCC diagnostic pop
#endif

#ifdef __APPLE__
#include <objc/message.h>
#include <objc/runtime.h>
#endif

extern "C" {
extern const unsigned char font_inter_semibold[];
}

// A dark square with round corners and a white "B" in Inter SemiBold, as the mark in the top bar, N pixels wide
// (RGBA). The sizes are those of the 128-pixel window icon, scaled.
static std::vector<unsigned char> icon_pixels(int N) {
    std::vector<unsigned char> px((size_t)N * N * 4, 0);
    const float k = N / 128.0f;
    const float r = 28.0f * k, edge = 6.0f * k; // the corner, and the margin round the square
    for (int y = 0; y < N; y++)
        for (int x = 0; x < N; x++) {
            // Distance outside the rounded square, for a soft edge.
            float cx = std::max(std::fabs(x + 0.5f - N / 2.0f) - (N / 2.0f - edge - r), 0.0f);
            float cy = std::max(std::fabs(y + 0.5f - N / 2.0f) - (N / 2.0f - edge - r), 0.0f);
            float d = std::sqrt(cx * cx + cy * cy) - r;
            float a = std::min(1.0f, std::max(0.0f, 0.5f - d));
            unsigned char *p = &px[((size_t)y * N + x) * 4];
            p[0] = 0x15, p[1] = 0x17, p[2] = 0x1c, p[3] = (unsigned char)(a * 255.0f);
        }
    stbtt_fontinfo font;
    if (stbtt_InitFont(&font, font_inter_semibold, stbtt_GetFontOffsetForIndex(font_inter_semibold, 0))) {
        float scale = stbtt_ScaleForMappingEmToPixels(&font, 74.0f * k);
        int w = 0, h = 0, xo = 0, yo = 0;
        unsigned char *b = stbtt_GetCodepointBitmap(&font, scale, scale, 'B', &w, &h, &xo, &yo);
        if (b) {
            int x0 = (N - w) / 2, y0 = (N - h) / 2;
            for (int y = 0; y < h; y++)
                for (int x = 0; x < w; x++) {
                    int X = x0 + x, Y = y0 + y;
                    if (X < 0 || Y < 0 || X >= N || Y >= N)
                        continue;
                    unsigned char *p = &px[((size_t)Y * N + X) * 4];
                    float t = b[y * w + x] / 255.0f;
                    for (int c = 0; c < 3; c++)
                        p[c] = (unsigned char)(p[c] + (255 - p[c]) * t);
                }
            stbtt_FreeBitmap(b, nullptr);
        }
    }
    return px;
}

// The release script makes the app icons from this picture (BOSMAN_ICON_PNG, see main.cpp): a PNG file with
// stored (not compressed) deflate blocks, so that no PNG library is needed.
static unsigned long crc_of(const unsigned char *p, size_t n, unsigned long c = 0xffffffffUL) {
    for (size_t i = 0; i < n; i++) {
        c ^= p[i];
        for (int k = 0; k < 8; k++)
            c = (c >> 1) ^ (0xedb88320UL & (0UL - (c & 1UL)));
    }
    return c;
}

static void put_be32(std::vector<unsigned char> &v, unsigned long x) {
    for (int s = 24; s >= 0; s -= 8)
        v.push_back((unsigned char)((x >> s) & 0xff));
}

static void put_chunk(std::vector<unsigned char> &png, const char *type, const std::vector<unsigned char> &data) {
    put_be32(png, (unsigned long)data.size());
    size_t at = png.size();
    png.insert(png.end(), type, type + 4);
    png.insert(png.end(), data.begin(), data.end());
    put_be32(png, crc_of(&png[at], png.size() - at) ^ 0xffffffffUL);
}

bool write_icon_png(const char *path, int N) {
    std::vector<unsigned char> px = icon_pixels(N), raw, z, head, png = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
    for (int y = 0; y < N; y++) {
        raw.push_back(0); // filter: none
        raw.insert(raw.end(), px.begin() + (size_t)y * N * 4, px.begin() + (size_t)(y + 1) * N * 4);
    }
    z = {0x78, 0x01};
    unsigned long a = 1, b = 0;
    for (size_t at = 0; at < raw.size(); at += 65535) {
        size_t n = std::min<size_t>(65535, raw.size() - at);
        z.push_back(at + n == raw.size() ? 1 : 0);
        z.push_back((unsigned char)(n & 0xff)), z.push_back((unsigned char)(n >> 8));
        z.push_back((unsigned char)(~n & 0xff)), z.push_back((unsigned char)((~n >> 8) & 0xff));
        z.insert(z.end(), raw.begin() + at, raw.begin() + at + n);
    }
    for (unsigned char c : raw)
        a = (a + c) % 65521, b = (b + a) % 65521;
    put_be32(z, (b << 16) | a);
    put_be32(head, (unsigned long)N), put_be32(head, (unsigned long)N);
    head.insert(head.end(), {8, 6, 0, 0, 0}); // 8 bits, RGBA
    put_chunk(png, "IHDR", head);
    put_chunk(png, "IDAT", z);
    put_chunk(png, "IEND", {});
    SDL_RWops *f = SDL_RWFromFile(path, "wb");
    if (!f)
        return false;
    bool ok = SDL_RWwrite(f, png.data(), 1, png.size()) == png.size();
    return SDL_RWclose(f) == 0 && ok;
}

void set_window_icon(SDL_Window *window) {
    const int N = 128;
    std::vector<unsigned char> px = icon_pixels(N);
    SDL_Surface *s = SDL_CreateRGBSurfaceWithFormatFrom(px.data(), N, N, 32, N * 4, SDL_PIXELFORMAT_RGBA32);
    if (s) {
        SDL_SetWindowIcon(window, s);
        SDL_FreeSurface(s);
    }
}

// On a Mac, the title bar takes the white of the top bar and shows no title, so that it and the top bar read as one
// header. The content stays below the title bar, so that the title bar never takes the top bar's clicks.
void style_title_bar(SDL_Window *window) {
#ifdef __APPLE__
    SDL_SysWMinfo info;
    SDL_VERSION(&info.version);
    if (!SDL_GetWindowWMInfo(window, &info) || info.subsystem != SDL_SYSWM_COCOA)
        return;
    id win = (id)info.info.cocoa.window;
    auto send_bool = (void (*)(id, SEL, signed char))objc_msgSend;
    auto send_long = (void (*)(id, SEL, long))objc_msgSend;
    auto send_id = (void (*)(id, SEL, id))objc_msgSend;
    send_bool(win, sel_registerName("setTitlebarAppearsTransparent:"), 1);
    send_long(win, sel_registerName("setTitleVisibility:"), 1); // NSWindowTitleHidden
    id white = ((id(*)(id, SEL))objc_msgSend)((id)objc_getClass("NSColor"), sel_registerName("whiteColor"));
    send_id(win, sel_registerName("setBackgroundColor:"), white);
#else
    (void)window;
#endif
}

bool system_reduces_motion() {
    if (const char *e = std::getenv("BOSMAN_REDUCE_MOTION"))
        if (*e)
            return std::strcmp(e, "0") != 0;
#if defined(__APPLE__)
    // [[NSWorkspace sharedWorkspace] accessibilityDisplayShouldReduceMotion]
    id ws = ((id(*)(id, SEL))objc_msgSend)((id)objc_getClass("NSWorkspace"), sel_registerName("sharedWorkspace"));
    if (!ws)
        return false;
    return ((signed char (*)(id, SEL))objc_msgSend)(ws, sel_registerName("accessibilityDisplayShouldReduceMotion")) != 0;
#elif defined(_WIN32)
    BOOL animate = TRUE;
    if (!SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animate, 0))
        return false;
    return !animate;
#else
    // GNOME and the desktops that follow its settings. No gsettings (or no desktop): motion stays on.
    if (!std::getenv("DISPLAY") && !std::getenv("WAYLAND_DISPLAY"))
        return false;
    FILE *p = popen("gsettings get org.gnome.desktop.interface enable-animations 2>/dev/null", "r");
    if (!p)
        return false;
    char line[32] = "";
    bool off = std::fgets(line, sizeof line, p) && std::strncmp(line, "false", 5) == 0;
    pclose(p);
    return off;
#endif
}
