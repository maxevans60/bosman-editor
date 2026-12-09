// The window's icon (the "B" mark of the top bar) and, on a Mac, a title bar in the colour of the top bar.
// Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE).
#include "platform.h"

#include <SDL_syswm.h>

#include <algorithm>
#include <cmath>
#include <vector>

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

// A dark square with round corners and a white "B" in Inter SemiBold, as the mark in the top bar.
void set_window_icon(SDL_Window *window) {
    const int N = 128;
    std::vector<unsigned char> px(N * N * 4, 0);
    const float r = 28.0f, edge = 6.0f; // the corner, and the margin round the square
    for (int y = 0; y < N; y++)
        for (int x = 0; x < N; x++) {
            // Distance outside the rounded square, for a soft edge.
            float cx = std::max(std::fabs(x + 0.5f - N / 2.0f) - (N / 2.0f - edge - r), 0.0f);
            float cy = std::max(std::fabs(y + 0.5f - N / 2.0f) - (N / 2.0f - edge - r), 0.0f);
            float d = std::sqrt(cx * cx + cy * cy) - r;
            float a = std::min(1.0f, std::max(0.0f, 0.5f - d));
            unsigned char *p = &px[(y * N + x) * 4];
            p[0] = 0x15, p[1] = 0x17, p[2] = 0x1c, p[3] = (unsigned char)(a * 255.0f);
        }
    stbtt_fontinfo font;
    if (stbtt_InitFont(&font, font_inter_semibold, stbtt_GetFontOffsetForIndex(font_inter_semibold, 0))) {
        float scale = stbtt_ScaleForMappingEmToPixels(&font, 74.0f);
        int w = 0, h = 0, xo = 0, yo = 0;
        unsigned char *b = stbtt_GetCodepointBitmap(&font, scale, scale, 'B', &w, &h, &xo, &yo);
        if (b) {
            int x0 = (N - w) / 2, y0 = (N - h) / 2;
            for (int y = 0; y < h; y++)
                for (int x = 0; x < w; x++) {
                    int X = x0 + x, Y = y0 + y;
                    if (X < 0 || Y < 0 || X >= N || Y >= N)
                        continue;
                    unsigned char *p = &px[(Y * N + X) * 4];
                    float t = b[y * w + x] / 255.0f;
                    for (int k = 0; k < 3; k++)
                        p[k] = (unsigned char)(p[k] + (255 - p[k]) * t);
                }
            stbtt_FreeBitmap(b, nullptr);
        }
    }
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
