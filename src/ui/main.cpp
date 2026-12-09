// bosman-editor: the window app. With options on the command line it runs the command line instead (src/core/cli.c).
// The screen layer is the only C++ in the app (Dear ImGui). Slice 4 opens the window; the screens come in later slices.
// Copyright (C) 2026 Bosman Editor authors. GPL v3 or later (LICENSE).
#include <SDL.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "imgui.h"
#include "imgui_impl_sdl2.h"
#include "imgui_impl_sdlrenderer2.h"

extern "C" {
#include "cli.h"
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

static int run_window() {
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER) != 0) {
        std::fprintf(stderr, "The window cannot open: %s\n", SDL_GetError());
        return 1;
    }
    SDL_SetHint(SDL_HINT_IME_SHOW_UI, "1");
    SDL_Window *window = SDL_CreateWindow("Bosman Editor", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 1100, 700,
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
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO &io = ImGui::GetIO();
    io.IniFilename = nullptr; // no imgui.ini beside the program
    ImGui::StyleColorsDark();
    ImGui_ImplSDL2_InitForSDLRenderer(window, renderer);
    ImGui_ImplSDLRenderer2_Init(renderer);
    float scale = 0.0f;

    // BOSMAN_UI_FRAMES=n closes the window after n frames (the test ui_opens).
    const char *frames_env = std::getenv("BOSMAN_UI_FRAMES");
    long frames_left = frames_env ? std::strtol(frames_env, nullptr, 10) : -1;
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
            io.Fonts->Clear();
            ImFontConfig font;
            font.SizePixels = 15.0f * scale;
            io.Fonts->AddFontDefault(&font);
            io.FontGlobalScale = 1.0f / scale;
            ImGui_ImplSDLRenderer2_DestroyFontsTexture();
            ImGui_ImplSDLRenderer2_CreateFontsTexture();
        }
        ImGui_ImplSDLRenderer2_NewFrame();
        ImGui_ImplSDL2_NewFrame();
        ImGui::NewFrame();

        const ImGuiViewport *vp = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(vp->WorkPos);
        ImGui::SetNextWindowSize(vp->WorkSize);
        ImGui::Begin("Bosman Editor", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
        ImGui::Text("Bosman Editor %s", BOSMAN_VERSION);
        ImGui::Separator();
        ImGui::TextWrapped("Scout mode and Edit mode come in the next betas. This build reads saves and databases "
                           "of CM 01/02 Bosman Edition %s and later from the command line.",
                           BOSMAN_FIRST_GAME_RELEASE);
        ImGui::Spacing();
        ImGui::TextWrapped("It reads schema version %d. Run bosman-editor --help in a terminal for the options.",
                           SCHEMA_VERSION_KNOWN);
        ImGui::End();

        ImGui::Render();
        SDL_SetRenderDrawColor(renderer, 24, 26, 30, 255);
        SDL_RenderClear(renderer);
        ImGui_ImplSDLRenderer2_RenderDrawData(ImGui::GetDrawData(), renderer);
        SDL_RenderPresent(renderer);
        if (frames_left > 0 && --frames_left == 0)
            done = true;
    }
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
