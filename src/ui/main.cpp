// bosman-editor: the window app. With options on the command line it runs the command line instead (src/core/cli.c).
// The screen layer is the only C++ in the app (Dear ImGui). Scout mode's screens are in scout.cpp.
// Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE).
#include <SDL.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "imgui.h"
#include "imgui_impl_sdl2.h"
#include "imgui_impl_sdlrenderer2.h"

#include "scout.h"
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

// A font with the letters of the names in a save (Latin, with accents, and the letters of Central Europe). The
// system's own font where there is one, else Dear ImGui's built-in font, which lacks some of those letters.
static void load_font(ImGuiIO &io, float scale) {
    static const ImWchar RANGES[] = {0x0020, 0x024F, 0x2000, 0x20CF, 0x2190, 0x2193, 0};
    static const char *const FONTS[] = {
#if defined(_WIN32)
        "C:\\Windows\\Fonts\\segoeui.ttf", "C:\\Windows\\Fonts\\arial.ttf",
#elif defined(__APPLE__)
        "/System/Library/Fonts/Supplemental/Arial.ttf", "/Library/Fonts/Arial.ttf",
        "/System/Library/Fonts/Helvetica.ttc",
#else
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", "/usr/share/fonts/TTF/DejaVuSans.ttf",
        "/usr/share/fonts/dejavu/DejaVuSans.ttf", "/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf",
        "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
#endif
        nullptr};
    io.Fonts->Clear();
    ImFont *font = nullptr;
    for (int i = 0; FONTS[i] && !font; i++) {
        if (path_kind(FONTS[i]) != PATH_FILE)
            continue;
        ImFontConfig cfg;
        cfg.OversampleH = 2;
        font = io.Fonts->AddFontFromFileTTF(FONTS[i], 16.0f * scale, &cfg, RANGES);
    }
    if (!font) {
        ImFontConfig cfg;
        cfg.SizePixels = 15.0f * scale;
        io.Fonts->AddFontDefault(&cfg);
    }
    io.FontGlobalScale = 1.0f / scale;
}

static void style() {
    ImGui::StyleColorsDark();
    ImGuiStyle &st = ImGui::GetStyle();
    st.WindowPadding = ImVec2(12, 10);
    st.FramePadding = ImVec2(8, 4);
    st.ItemSpacing = ImVec2(8, 6);
    st.CellPadding = ImVec2(6, 3);
    st.FrameRounding = 4.0f;
    st.ChildRounding = 4.0f;
    st.PopupRounding = 4.0f;
    st.WindowRounding = 6.0f;
    st.GrabRounding = 4.0f;
    st.SeparatorTextBorderSize = 2.0f;
    // Windows over the results are solid, so that the table does not show through their text.
    st.Colors[ImGuiCol_WindowBg].w = 1.0f;
    st.Colors[ImGuiCol_PopupBg].w = 1.0f;
    st.Colors[ImGuiCol_ModalWindowDimBg] = ImVec4(0.0f, 0.0f, 0.0f, 0.55f);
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
    SDL_Window *window = SDL_CreateWindow("Bosman Editor", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                          1280, 800,
                                          SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
    if (!window) {
        std::fprintf(stderr, "The window cannot open: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }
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
    style();
    ImGui_ImplSDL2_InitForSDLRenderer(window, renderer);
    ImGui_ImplSDLRenderer2_Init(renderer);
    float scale = 0.0f;

    ScoutApp *app = new ScoutApp();
    char why[512];
    char *settings = settings_folder(why, sizeof why);
    if (!tour.empty()) {
        std::free(settings);
        settings = path_join(tour.c_str(), "settings");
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
        while (SDL_PollEvent(&event)) {
            ImGui_ImplSDL2_ProcessEvent(&event);
            if (event.type == SDL_QUIT)
                done = true;
            if (event.type == SDL_WINDOWEVENT && event.window.event == SDL_WINDOWEVENT_CLOSE &&
                event.window.windowID == SDL_GetWindowID(window))
                done = true;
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
            load_font(io, scale);
            ImGui_ImplSDLRenderer2_DestroyFontsTexture();
            ImGui_ImplSDLRenderer2_CreateFontsTexture();
        }
        std::string shot;
        if (!tour.empty() && !tour_frame(*app, tour, frame, shot))
            done = true;
        ImGui_ImplSDLRenderer2_NewFrame();
        ImGui_ImplSDL2_NewFrame();
        ImGui::NewFrame();
        app->draw();
        ImGui::Render();
        SDL_SetRenderDrawColor(renderer, 24, 26, 30, 255);
        SDL_RenderClear(renderer);
        ImGui_ImplSDLRenderer2_RenderDrawData(ImGui::GetDrawData(), renderer);
        if (!shot.empty())
            take_shot(renderer, shot);
        SDL_RenderPresent(renderer);
        frame++;
        if (frames_left > 0 && --frames_left == 0)
            done = true;
    }
    delete app;
    ImGui_ImplSDLRenderer2_Shutdown();
    ImGui_ImplSDL2_Shutdown();
    ImGui::DestroyContext();
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return 0;
}

int main(int argc, char **argv) {
    if (has_options(argc, argv)) {
#ifdef _WIN32
        attach_console();
#endif
        return cli_main(argc, argv);
    }
    return run_window();
}
