// Hyperbolic: the window shown while the game is built (see build_screen.h).
#include "build_screen.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <mutex>
#include <thread>

#if defined(GBAGAME_RECOMP_UI)
#include "desktop_scale.h"

#include <SDL.h>
#include <SDL_opengl.h>
#include "imgui.h"
#include "backends/imgui_impl_opengl3.h"
#include "backends/imgui_impl_sdl2.h"
#endif
#if __has_include("launcher_i18n.h")
#include "launcher_i18n.h"
#define HB_SCREEN_I18N 1
#endif

namespace {

const char* tx(const char* english) {
#if defined(HB_SCREEN_I18N)
    return launcher_i18n_text(english);
#else
    return english;
#endif
}

struct Shared {
    std::mutex mutex;
    float fraction = 0.0f;
    std::string text;
    std::string error;
    std::atomic<bool> finished{false};
    bool ok = false;
};

// Progress to the log only (no display, or no launcher UI in this build).
bool run_headless(const std::function<bool(const HbProgress&, std::string*)>& job,
                  std::string* error) {
    int last = -1;
    const bool ok = job([&](float f, const std::string& text) {
        const int pct = static_cast<int>(f * 100.0f);
        if (pct / 10 != last / 10 || pct == 100) {
            std::fprintf(stderr, "[hyperbolic] building the game: %d%% %s\n", pct, text.c_str());
            last = pct;
        }
    }, error);
    return ok;
}

}  // namespace

bool hb_run_build_screen(const std::function<bool(const HbProgress&, std::string*)>& job,
                         const std::string& game_title, const HbTheme& theme,
                         const std::string& log_path, std::string* error) {
#if !defined(GBAGAME_RECOMP_UI)
    (void)log_path;
    (void)game_title;
    (void)theme;
    return run_headless(job, error);
#else
    if (SDL_InitSubSystem(SDL_INIT_VIDEO) != 0) return run_headless(job, error);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 2);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
#if defined(__APPLE__)
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG);
#endif
    // A scaled X11 desktop leaves the enlarging to the program.
    const float zoom = gbarecomp::x11_window_scale(720, 300);
    const auto px = [zoom](float v) { return v * zoom; };
    SDL_Window* window = SDL_CreateWindow("Hyperbolic", SDL_WINDOWPOS_CENTERED,
                                          SDL_WINDOWPOS_CENTERED,
                                          static_cast<int>(px(720)), static_cast<int>(px(300)),
                                          SDL_WINDOW_OPENGL | SDL_WINDOW_ALLOW_HIGHDPI);
    SDL_GLContext gl = window ? SDL_GL_CreateContext(window) : nullptr;
    if (!window || !gl) {
        if (window) SDL_DestroyWindow(window);
        SDL_QuitSubSystem(SDL_INIT_VIDEO);
        return run_headless(job, error);
    }
    SDL_GL_MakeCurrent(window, gl);
    SDL_GL_SetSwapInterval(1);

    IMGUI_CHECKVERSION();
    ImGuiContext* previous = ImGui::GetCurrentContext();
    ImGuiContext* ctx = ImGui::CreateContext();
    ImGui::SetCurrentContext(ctx);
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    ImFont* body = nullptr;
    ImFont* title = nullptr;
    {
        // Hyperbolic's menu fonts, next to the program (the working directory
        // can be elsewhere: a shortcut, a launcher, a developer's checkout).
        std::string fonts = "assets/fonts/";
        if (char* base = SDL_GetBasePath()) {
            fonts = std::string(base) + "assets/fonts/";
            SDL_free(base);
        }
        const std::string body_ttf = fonts + "ui_body.ttf", title_ttf = fonts + "ui_title.ttf";
        std::error_code ec;
        if (std::filesystem::exists(std::filesystem::u8path(body_ttf), ec))
            body = io.Fonts->AddFontFromFileTTF(body_ttf.c_str(), px(20), nullptr,
                                                io.Fonts->GetGlyphRangesDefault());
        if (std::filesystem::exists(std::filesystem::u8path(title_ttf), ec))
            title = io.Fonts->AddFontFromFileTTF(title_ttf.c_str(), px(34), nullptr,
                                                 io.Fonts->GetGlyphRangesDefault());
    }
    // The colours of the game being built (src/games.cpp).
    auto colour = [](unsigned hex) {
        return ImVec4(((hex >> 16) & 0xFF) / 255.f, ((hex >> 8) & 0xFF) / 255.f, (hex & 0xFF) / 255.f, 1.0f);
    };
    ImGuiStyle& style = ImGui::GetStyle();
    style.ScaleAllSizes(zoom);
    style.WindowRounding = 0.0f;
    style.FrameRounding = px(6);
    style.Colors[ImGuiCol_WindowBg] = colour(theme.background);
    style.Colors[ImGuiCol_Text] = colour(theme.text);
    style.Colors[ImGuiCol_FrameBg] = colour(theme.control);
    style.Colors[ImGuiCol_PlotHistogram] = colour(theme.accent);
    style.Colors[ImGuiCol_Button] = colour(theme.control);
    style.Colors[ImGuiCol_ButtonHovered] = colour(theme.control_hovered);
    style.Colors[ImGuiCol_ButtonActive] = colour(theme.accent_dim);
    const ImVec4 muted = colour(theme.text_muted);
    const ImVec4 warn = colour(theme.warn);
    ImGui_ImplSDL2_InitForOpenGL(window, gl);
    ImGui_ImplOpenGL3_Init("#version 150");

    Shared shared;
    std::thread worker([&]() {
        std::string err;
        const bool ok = job([&](float f, const std::string& text) {
            std::lock_guard<std::mutex> lock(shared.mutex);
            shared.fraction = f;
            shared.text = text;
        }, &err);
        {
            std::lock_guard<std::mutex> lock(shared.mutex);
            shared.ok = ok;
            shared.error = err;
        }
        shared.finished = true;
    });

    bool closed = false;
    const auto started = std::chrono::steady_clock::now();
    for (;;) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            ImGui_ImplSDL2_ProcessEvent(&e);
            if (e.type == SDL_QUIT ||
                (e.type == SDL_WINDOWEVENT && e.window.event == SDL_WINDOWEVENT_CLOSE))
                closed = true;
            if (e.type == SDL_CONTROLLERBUTTONDOWN || e.type == SDL_KEYDOWN) {
                if (shared.finished && !shared.ok) closed = true;
            }
        }
        if (shared.finished && shared.ok && !closed) break;
        if (closed) hb_cancel_build();
        if (closed && shared.finished) break;
        if (closed) SDL_HideWindow(window);  // until the compilers have ended

        float fraction;
        std::string text, err;
        bool failed;
        {
            std::lock_guard<std::mutex> lock(shared.mutex);
            fraction = shared.fraction;
            text = shared.text;
            err = shared.error;
            failed = shared.finished && !shared.ok;
        }
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplSDL2_NewFrame();
        ImGui::NewFrame();
        ImGui::SetNextWindowPos(ImVec2(0, 0));
        ImGui::SetNextWindowSize(io.DisplaySize);
        ImGui::Begin("build", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                         ImGuiWindowFlags_NoSavedSettings);
        ImGui::SetCursorPos(ImVec2(px(28), px(24)));
        if (title) ImGui::PushFont(title);
        const std::string heading =
            std::string(failed ? tx("Couldn't build") : tx("Building")) + " " + game_title;
        ImGui::TextUnformatted(heading.c_str());
        if (title) ImGui::PopFont();
        if (body) ImGui::PushFont(body);
        ImGui::SetCursorPosX(px(28));
        ImGui::PushTextWrapPos(io.DisplaySize.x - px(28));
        if (!failed) {
            ImGui::TextColored(muted, "%s",
                tx("Hyperbolic is making the game from your own ROM. This happens once per "
                   "game and takes a few minutes."));
            ImGui::Spacing();
            ImGui::SetCursorPosX(px(28));
            ImGui::ProgressBar(fraction, ImVec2(io.DisplaySize.x - px(56), px(26)), "");
            ImGui::SetCursorPosX(px(28));
            const long secs = static_cast<long>(std::chrono::duration_cast<std::chrono::seconds>(
                std::chrono::steady_clock::now() - started).count());
            ImGui::TextColored(muted, "%s  (%ld s)", text.c_str(), secs);
        } else {
            ImGui::TextColored(warn, "%s", err.c_str());
            ImGui::Spacing();
            ImGui::SetCursorPosX(px(28));
            ImGui::TextColored(muted, "%s %s", tx("Details are in"), log_path.c_str());
            ImGui::Spacing();
            ImGui::SetCursorPosX(px(28));
            if (ImGui::Button(tx("Close"), ImVec2(px(140), px(36)))) closed = true;
        }
        ImGui::PopTextWrapPos();
        if (body) ImGui::PopFont();
        ImGui::End();
        ImGui::Render();
        int w = 0, h = 0;
        SDL_GL_GetDrawableSize(window, &w, &h);
        glViewport(0, 0, w, h);
        glClearColor(((theme.background >> 16) & 0xFF) / 255.f, ((theme.background >> 8) & 0xFF) / 255.f,
                     (theme.background & 0xFF) / 255.f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        SDL_GL_SwapWindow(window);
    }
    worker.join();
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplSDL2_Shutdown();
    ImGui::DestroyContext(ctx);
    ImGui::SetCurrentContext(previous);
    SDL_GL_DeleteContext(gl);
    SDL_DestroyWindow(window);
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
    // Closing the window stops the start, even when the build got done.
    if (error) *error = closed ? std::string() : shared.error;
    return shared.ok && !closed;
#endif
}
