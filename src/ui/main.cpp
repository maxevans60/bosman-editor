// bosman-editor: the window app. With options on the command line it runs the command line instead (src/core/cli.c).
// The screen layer is the only C++ in the app (Dear ImGui). Scout mode's screens are in scout.cpp.
// Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE).
#include <SDL.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "imgui.h"
#include "imgui_impl_sdl2.h"
#include "imgui_impl_sdlrenderer2.h"

#include "platform.h"
#include "scout.h"
#include "scout_util.h"
#include "theme.h"
#include "tour.h"

extern "C" {
#include "cli.h"
#include "files.h"
#include "schema.h"
#include "version.h"
}

#ifdef _WIN32
#include <windows.h>
// A window program on Windows has no console. Run from a console with options, it writes to that console, unless
// its output already goes to a file or a pipe.
static void attach_console() {
    bool out_set = GetFileType(GetStdHandle(STD_OUTPUT_HANDLE)) != FILE_TYPE_UNKNOWN;
    bool err_set = GetFileType(GetStdHandle(STD_ERROR_HANDLE)) != FILE_TYPE_UNKNOWN;
    if ((out_set && err_set) || !AttachConsole(ATTACH_PARENT_PROCESS))
        return;
    if (!out_set)
        std::freopen("CONOUT$", "w", stdout);
    if (!err_set)
        std::freopen("CONOUT$", "w", stderr);
}
#endif

// macOS gives an app opened from the Finder a -psn_ option on older systems. It is not a command.
static bool has_options(int argc, char **argv) {
    for (int i = 1; i < argc; i++)
        if (std::strncmp(argv[i], "-psn_", 5) != 0)
            return true;
    return false;
}

// Writes the picture the renderer holds now to a BMP file (the screenshot tour).
static void take_shot(SDL_Renderer *renderer, const std::string &path) {
    int w = 0, h = 0;
    SDL_GetRendererOutputSize(renderer, &w, &h);
    SDL_Surface *s = SDL_CreateRGBSurfaceWithFormat(0, w, h, 24, SDL_PIXELFORMAT_RGB24);
    if (!s)
        return;
    SDL_Rect all = {0, 0, w, h};
    float sx = 1.0f, sy = 1.0f;
    SDL_RenderGetScale(renderer, &sx, &sy);
    SDL_RenderSetScale(renderer, 1.0f, 1.0f); // the rectangle is in pixels
    if (SDL_RenderReadPixels(renderer, &all, SDL_PIXELFORMAT_RGB24, s->pixels, s->pitch) == 0)
        SDL_SaveBMP(s, path.c_str());
    else
        std::fprintf(stderr, "The picture %s cannot be taken: %s\n", path.c_str(), SDL_GetError());
    SDL_RenderSetScale(renderer, sx, sy);
    SDL_FreeSurface(s);
}

static int run_window() {
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) != 0) {
        std::fprintf(stderr, "The window cannot open: %s\n", SDL_GetError());
        return 1;
    }
    SDL_SetHint(SDL_HINT_IME_SHOW_UI, "1");
    const char *tour_env = std::getenv("BOSMAN_UI_TOUR");
    std::string tour = tour_env && *tour_env ? tour_env : "";
    const char *script_env = std::getenv("BOSMAN_UI_SCRIPT");
    std::string script = script_env && *script_env ? script_env : "";
    // The size of the mockup (1440 by 900), smaller on a smaller screen. The tour always uses the mockup's size,
    // so that its pictures sit beside the mockup's.
    int win_w = 1440, win_h = 900;
    SDL_Rect usable;
    if (tour.empty() && script.empty() && SDL_GetDisplayUsableBounds(0, &usable) == 0) {
        win_w = std::min(win_w, usable.w - 40);
        win_h = std::min(win_h, usable.h - 60);
    }
    SDL_Window *window = SDL_CreateWindow("Bosman Editor", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                          std::max(win_w, 960), std::max(win_h, 600),
                                          SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
    if (!window) {
        std::fprintf(stderr, "The window cannot open: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }
    SDL_SetWindowMinimumSize(window, 960, 600);
    set_window_icon(window);
    style_title_bar(window);
    theme::instant = !tour.empty() || !script.empty(); // the tour's pictures show each screen at rest
    theme::reduced = system_reduces_motion();
    SDL_Renderer *renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_PRESENTVSYNC | SDL_RENDERER_ACCELERATED);
    if (!renderer)
        renderer = SDL_CreateRenderer(window, -1, SDL_RENDERER_SOFTWARE);
    if (!renderer) {
        std::fprintf(stderr, "The window cannot draw: %s\n", SDL_GetError());
        SDL_DestroyWindow(window);
        SDL_Quit();
        return 1;
    }
    SDL_EventState(SDL_DROPFILE, SDL_ENABLE);
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO &io = ImGui::GetIO();
    io.IniFilename = nullptr; // no imgui.ini beside the program
    theme::apply_style();
    ImGui_ImplSDL2_InitForSDLRenderer(window, renderer);
    ImGui_ImplSDLRenderer2_Init(renderer);
    float scale = 0.0f;

    ScoutApp *app = new ScoutApp();
    char why[512];
    char *settings = settings_folder(why, sizeof why);
    if (!tour.empty() || !script.empty()) {
        std::free(settings);
        // The tour's own settings folder, or one beside the script: never the player's saved searches.
        settings = tour.empty() ? path_join(folder_of(script).c_str(), "settings") : path_join(tour.c_str(), "settings");
    }
    if (settings)
        app->settings = settings;
    std::free(settings);

    // BOSMAN_UI_FRAMES=n closes the window after n frames (the test ui_opens).
    const char *frames_env = std::getenv("BOSMAN_UI_FRAMES");
    long frames_left = frames_env ? std::strtol(frames_env, nullptr, 10) : -1;
    long frame = 0;
    bool done = false;
    while (!done) {
        SDL_Event event;
        float wheel = 0.0f;
        while (SDL_PollEvent(&event)) {
            // A mouse wheel's steps scroll smoothly (theme::smooth_scroll). A trackpad's fine steps, sideways steps
            // and Shift with the wheel go to Dear ImGui as they are.
            if (event.type == SDL_MOUSEWHEEL && event.wheel.x == 0 && event.wheel.y != 0 &&
                event.wheel.preciseY == (float)event.wheel.y && !(SDL_GetModState() & KMOD_SHIFT)) {
                wheel += event.wheel.preciseY; // as Dear ImGui's SDL2 backend reads it
                continue;
            }
            ImGui_ImplSDL2_ProcessEvent(&event);
            if (event.type == SDL_QUIT && app->may_quit())
                done = true;
            if (event.type == SDL_WINDOWEVENT && event.window.event == SDL_WINDOWEVENT_CLOSE &&
                event.window.windowID == SDL_GetWindowID(window) && app->may_quit())
                done = true;
            // The system's reduced motion can change while the app runs: read it again when the window comes back.
#if defined(__APPLE__) || defined(_WIN32)
            // The setting can change while the app runs. On Linux the check runs gsettings, so only at the start.
            if (event.type == SDL_WINDOWEVENT && event.window.event == SDL_WINDOWEVENT_FOCUS_GAINED)
                theme::reduced = system_reduces_motion();
#endif
            if (event.type == SDL_DROPFILE) {
                app->dropped(event.drop.file);
                SDL_free(event.drop.file);
            }
        }
        // On a Retina screen the renderer has more pixels than the window has points. The window can move to
        // another screen, so the scale and the font follow it.
        int rw = 0, ww = 0, h = 0;
        SDL_GetRendererOutputSize(renderer, &rw, &h);
        SDL_GetWindowSize(window, &ww, &h);
        float now = ww > 0 && rw > ww ? (float)rw / (float)ww : 1.0f;
        if (now != scale) {
            scale = now;
            SDL_RenderSetScale(renderer, scale, scale);
            theme::load_fonts(scale);
            ImGui_ImplSDLRenderer2_DestroyFontsTexture();
            ImGui_ImplSDLRenderer2_CreateFontsTexture();
            theme::tabular_digits();
        }
        std::string shot;
        if (!tour.empty() && !tour_frame(*app, tour, frame, shot))
            done = true;
        if (!script.empty() && !script_frame(*app, script, frame, shot))
            done = true;
        ImGui_ImplSDLRenderer2_NewFrame();
        ImGui_ImplSDL2_NewFrame();
        ImGui::NewFrame();
        theme::smooth_scroll(wheel);
        app->draw();
        theme::scale_windows();
        if (app->quit_now())
            done = true;
        ImGui::Render();
        SDL_SetRenderDrawColor(renderer, 0xf3, 0xf4, 0xf7, 255);
        SDL_RenderClear(renderer);
        ImGui_ImplSDLRenderer2_RenderDrawData(ImGui::GetDrawData(), renderer);
        if (!shot.empty()) {
            take_shot(renderer, shot);
        }
        SDL_RenderPresent(renderer);
        frame++;
        if (frames_left > 0 && --frames_left == 0)
            done = true;
    }
    delete app;
    theme::sound_quit();
    ImGui_ImplSDLRenderer2_Shutdown();
    ImGui_ImplSDL2_Shutdown();
    ImGui::DestroyContext();
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}

int main(int argc, char **argv) {
    // tools/mac/make_app.sh: BOSMAN_ICON_PNG=<file> writes the app icon at 1024 pixels and stops.
    if (const char *icon = std::getenv("BOSMAN_ICON_PNG"))
        return write_icon_png(icon, 1024) ? 0 : 1;
    if (has_options(argc, argv)) {
#ifdef _WIN32
        attach_console();
#endif
        return cli_main(argc, argv);
    }
    return run_window();
}
