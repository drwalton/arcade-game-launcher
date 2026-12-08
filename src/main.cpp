#define SDL_MAIN_HANDLED
#include <SDL3/SDL.h>
#include <SDL3_image/SDL_image.h>
#include <SDL3_ttf/SDL_ttf.h>
#include <nlohmann/json.hpp>
#include <windows.h>
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace fs = std::filesystem;
struct Game {
    std::string name;
    fs::path exe, iconPath;
    SDL_Texture* icon = nullptr;
};

struct Branding {
    std::string title;
    fs::path logoPath;
    SDL_Texture* logo = nullptr;
};

static std::wstring quote(const std::wstring& value) {
    // Correct Windows command-line quoting, including backslashes before quotes.
    std::wstring result = L"\"";
    size_t backslashes = 0;
    for (wchar_t c : value) {
        if (c == L'\\') { ++backslashes; continue; }
        if (c == L'"') result.append(backslashes * 2 + 1, L'\\');
        else result.append(backslashes, L'\\');
        backslashes = 0;
        result.push_back(c);
    }
    result.append(backslashes * 2, L'\\');
    return result + L"\"";
}

static std::vector<Game> loadGames(const fs::path& catalogue) {
    std::ifstream input(catalogue);
    if (!input) throw std::runtime_error("Cannot open games.json");
    const auto json = nlohmann::json::parse(input);
    std::vector<Game> games;
    for (const auto& entry : json.at("games")) {
        Game g;
        g.name = entry.at("name").get<std::string>();
        g.exe = fs::absolute(catalogue.parent_path() / fs::u8path(entry.at("exe").get<std::string>())).lexically_normal();
        g.iconPath = fs::absolute(catalogue.parent_path() / fs::u8path(entry.at("icon").get<std::string>())).lexically_normal();
        games.push_back(std::move(g));
    }
    return games;
}

static Branding loadBranding(const nlohmann::json& json, const fs::path& catalogue) {
    Branding branding{"BCU Games Academy", {}, nullptr};
    if (!json.contains("branding")) return branding;
    const auto& entry = json.at("branding");
    if (entry.contains("title")) branding.title = entry.at("title").get<std::string>();
    if (entry.contains("logo")) {
        branding.logoPath = fs::absolute(catalogue.parent_path() /
            fs::u8path(entry.at("logo").get<std::string>())).lexically_normal();
    }
    return branding;
}

struct Process {
    HANDLE handle = nullptr;
    DWORD pid = 0;
    void close() { if (handle) CloseHandle(handle); handle = nullptr; pid = 0; }
    bool running() const { return handle && WaitForSingleObject(handle, 0) == WAIT_TIMEOUT; }
    bool launch(const fs::path& exe) {
        close();
        if (!fs::is_regular_file(exe)) return false;
        STARTUPINFOW si{}; si.cb = sizeof(si);
        PROCESS_INFORMATION pi{};
        std::wstring command = quote(exe.wstring());
        std::vector<wchar_t> mutableCommand(command.begin(), command.end());
        mutableCommand.push_back(L'\0');
        std::wstring workingDir = exe.parent_path().wstring();
        if (!CreateProcessW(exe.c_str(), mutableCommand.data(), nullptr, nullptr, FALSE,
                            0, nullptr, workingDir.c_str(), &si, &pi)) return false;
        CloseHandle(pi.hThread);
        handle = pi.hProcess;
        pid = pi.dwProcessId;
        return true;
    }
    ~Process() { close(); }
};

struct WindowSearch { DWORD pid; HWND found = nullptr; };
static BOOL CALLBACK findWindow(HWND hwnd, LPARAM data) {
    auto* search = reinterpret_cast<WindowSearch*>(data);
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid != search->pid || !IsWindowVisible(hwnd) || GetWindow(hwnd, GW_OWNER)) return TRUE;
    search->found = hwnd;
    return FALSE;
}
static HWND gameWindow(DWORD pid) {
    WindowSearch search{pid};
    EnumWindows(findWindow, reinterpret_cast<LPARAM>(&search));
    return search.found;
}
static void focusWindow(HWND hwnd) {
    if (!hwnd) return;
    ShowWindow(hwnd, SW_RESTORE);
    SetForegroundWindow(hwnd); // Windows may deny foreground activation.
}
static void drawText(SDL_Renderer* renderer, TTF_Font* font, const std::string& text,
                     float x, float y, SDL_Color colour) {
    if (!font || text.empty()) return;
    SDL_Surface* surface = TTF_RenderText_Blended(font, text.c_str(), 0, colour);
    if (!surface) return;
    SDL_Texture* texture = SDL_CreateTextureFromSurface(renderer, surface);
    if (texture) {
        SDL_FRect rect{x, y, static_cast<float>(surface->w), static_cast<float>(surface->h)};
        SDL_RenderTexture(renderer, texture, nullptr, &rect);
        SDL_DestroyTexture(texture);
    }
    SDL_DestroySurface(surface);
}
static void fill(SDL_Renderer* r, float x, float y, float w, float h, SDL_Color c) {
    SDL_SetRenderDrawColor(r, c.r, c.g, c.b, c.a);
    SDL_FRect rect{x,y,w,h};
    SDL_RenderFillRect(r, &rect);
}

int main(int, char**) {
    try {
        const fs::path base = fs::path(SDL_GetBasePath());
        const fs::path catalogue = base / "games.json";
        std::ifstream catalogueInput(catalogue);
        if (!catalogueInput) throw std::runtime_error("Cannot open games.json");
        const auto catalogueJson = nlohmann::json::parse(catalogueInput);
        auto branding = loadBranding(catalogueJson, catalogue);
        auto games = loadGames(catalogue);
        if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) throw std::runtime_error(SDL_GetError());
        if (!TTF_Init()) throw std::runtime_error(SDL_GetError());
        SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
        SDL_Window* window = SDL_CreateWindow("Arcade Launcher", 1280, 720, SDL_WINDOW_FULLSCREEN);
        if (!window) throw std::runtime_error(SDL_GetError());
        SDL_Renderer* renderer = SDL_CreateRenderer(window, nullptr);
        if (!renderer) throw std::runtime_error(SDL_GetError());
        // Supply a TTF font beside the executable (licence permitting).
        TTF_Font* font = TTF_OpenFont((base / "font.ttf").string().c_str(), 30);
        if (!font) SDL_Log("font.ttf not found: game names will not be rendered");
        if (!branding.logoPath.empty()) {
            branding.logo = IMG_LoadTexture(renderer, branding.logoPath.string().c_str());
            if (!branding.logo) SDL_Log("Logo missing: %s", SDL_GetError());
        }
        for (auto& g : games) {
            g.icon = IMG_LoadTexture(renderer, g.iconPath.string().c_str());
            if (!g.icon) SDL_Log("Icon missing for %s: %s", g.name.c_str(), SDL_GetError());
        }
        std::vector<SDL_Gamepad*> pads;
        auto openPad = [&](SDL_JoystickID id) {
            if (!SDL_IsGamepad(id)) return;
            if (SDL_Gamepad* pad = SDL_OpenGamepad(id)) pads.push_back(pad);
        };
        int count = 0;
        SDL_JoystickID* ids = SDL_GetGamepads(&count);
        for (int i = 0; i < count; ++i) openPad(ids[i]);
        SDL_free(ids);

        Process game;
        bool active = true, gameRunning = false;
        int selected = 0;
        Uint64 launchedAt = 0, lastFocusAttempt = 0, lastNavigation = 0;
        std::string status;
        int firstVisible = 0;
        constexpr int rowHeight = 112;
        constexpr int rowMargin = 50;
        auto moveSelection = [&](int delta) {
            if (games.empty()) return;
            selected = (selected + delta + static_cast<int>(games.size())) % static_cast<int>(games.size());
        };
        auto launchSelected = [&]() {
            if (games.empty() || gameRunning) return;
            if (!game.launch(games[selected].exe)) {
                status = "Cannot launch: " + games[selected].name;
                SDL_Log("Launch failed: %s (Windows error %lu)", games[selected].exe.string().c_str(), GetLastError());
                return;
            }
            status.clear();
            gameRunning = true;
            launchedAt = SDL_GetTicks();
            lastFocusAttempt = 0;
            // Hide only after the game has created a window, to avoid showing the desktop.
        };
        while (active) {
            SDL_Event e;
            while (SDL_PollEvent(&e)) {
                if (e.type == SDL_EVENT_QUIT) active = false;
                if (e.type == SDL_EVENT_GAMEPAD_ADDED) openPad(e.gdevice.which);
                if (e.type == SDL_EVENT_GAMEPAD_REMOVED) {
                    for (auto it = pads.begin(); it != pads.end();) {
                        if (SDL_GetGamepadID(*it) == e.gdevice.which) {
                            SDL_CloseGamepad(*it); it = pads.erase(it);
                        } else ++it;
                    }
                }
                if (gameRunning) continue;
                if (e.type == SDL_EVENT_KEY_DOWN && !e.key.repeat) {
                    if (e.key.key == SDLK_UP || e.key.key == SDLK_LEFT) moveSelection(-1);
                    if (e.key.key == SDLK_DOWN || e.key.key == SDLK_RIGHT) moveSelection(1);
                    if (e.key.key == SDLK_RETURN || e.key.key == SDLK_SPACE) launchSelected();
                    if (e.key.key == SDLK_ESCAPE) active = false;
                }
                if (e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
                    if (e.gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_UP || e.gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_LEFT) moveSelection(-1);
                    if (e.gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_DOWN || e.gbutton.button == SDL_GAMEPAD_BUTTON_DPAD_RIGHT) moveSelection(1);
                    if (e.gbutton.button == SDL_GAMEPAD_BUTTON_SOUTH) launchSelected();
                }
            }
            Uint64 now = SDL_GetTicks();
            if (gameRunning) {
                if (!game.running()) {
                    game.close(); gameRunning = false;
                    SDL_ShowWindow(window);
                    SDL_RaiseWindow(window);
                    // Foreground activation is subject to Windows restrictions.
                    HWND launcherHwnd = static_cast<HWND>(SDL_GetPointerProperty(
                        SDL_GetWindowProperties(window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
                    focusWindow(launcherHwnd);
                } else {
                    HWND target = gameWindow(game.pid);
                    if (target && now - lastFocusAttempt >= 500 && now - launchedAt < 10000) {
                        lastFocusAttempt = now;
                        focusWindow(target);
                        if (GetForegroundWindow() == target) SDL_HideWindow(window);
                    }
                    // If the game never creates a window, keep the launcher visible.
                }
            } else {
                for (auto* pad : pads) {
                    Sint16 axis = SDL_GetGamepadAxis(pad, SDL_GAMEPAD_AXIS_LEFTY);
                    if (std::abs(static_cast<int>(axis)) > 20000 && now - lastNavigation > 220) {
                        moveSelection(axis > 0 ? 1 : -1);
                        lastNavigation = now;
                        break;
                    }
                }
                int w = 1280, h = 720;
                SDL_GetRenderOutputSize(renderer, &w, &h);
                SDL_SetRenderDrawColor(renderer, 17, 23, 36, 255);
                SDL_RenderClear(renderer);
                const int listTop = 118;
                const int listBottom = h - 82;
                const int visibleRows = std::max(1, (listBottom - listTop) / rowHeight);
                if (selected < firstVisible) firstVisible = selected;
                if (selected >= firstVisible + visibleRows) firstVisible = selected - visibleRows + 1;
                const int maxFirstVisible = std::max(0, static_cast<int>(games.size()) - visibleRows);
                firstVisible = std::clamp(firstVisible, 0, maxFirstVisible);

                int titleWidth = 0, titleHeight = 0;
                if (font) TTF_GetStringSize(font, branding.title.c_str(), 0, &titleWidth, &titleHeight);
                const int logoSize = 64;
                const int headerGap = branding.logo ? 18 : 0;
                const int headerWidth = (branding.logo ? logoSize + headerGap : 0) + titleWidth;
                int headerX = (w - headerWidth) / 2;
                if (branding.logo) {
                    SDL_FRect logoRect{static_cast<float>(headerX), 24.0f,
                                       static_cast<float>(logoSize), static_cast<float>(logoSize)};
                    SDL_RenderTexture(renderer, branding.logo, nullptr, &logoRect);
                    headerX += logoSize + headerGap;
                }
                drawText(renderer, font, branding.title, static_cast<float>(headerX), 38, {245,245,255,255});

                for (int i = firstVisible; i < static_cast<int>(games.size()) &&
                     i < firstVisible + visibleRows; ++i) {
                    float y = static_cast<float>(listTop + (i - firstVisible) * rowHeight);
                    bool highlight = static_cast<int>(i) == selected;
                    fill(renderer, static_cast<float>(rowMargin), y, static_cast<float>(w - 2 * rowMargin), 100,
                         highlight ? SDL_Color{49,87,140,255} : SDL_Color{30,39,56,255});
                    int textWidth = 0, textHeight = 0;
                    if (font) TTF_GetStringSize(font, games[i].name.c_str(), 0, &textWidth, &textHeight);
                    const int iconSize = games[i].icon ? 80 : 0;
                    const int contentGap = games[i].icon ? 20 : 0;
                    const int contentWidth = iconSize + contentGap + textWidth;
                    int contentX = (w - contentWidth) / 2;
                    if (games[i].icon) {
                        SDL_FRect dst{static_cast<float>(contentX), y + 10, 80, 80};
                        SDL_RenderTexture(renderer, games[i].icon, nullptr, &dst);
                        contentX += iconSize + contentGap;
                    }
                    drawText(renderer, font, games[i].name, static_cast<float>(contentX), y + 31,
                             {255,255,255,255});
                }
                if (games.empty()) drawText(renderer, font, "No games configured", (w - 300) / 2.0f,
                                            150, {255,180,180,255});
                if (games.size() > static_cast<size_t>(visibleRows)) {
                    const float trackX = static_cast<float>(w - 30);
                    const float trackHeight = static_cast<float>(listBottom - listTop);
                    fill(renderer, trackX, static_cast<float>(listTop), 8, trackHeight, {40,50,68,255});
                    const float thumbHeight = std::max(24.0f, trackHeight * visibleRows / games.size());
                    const float thumbY = listTop + (trackHeight - thumbHeight) * firstVisible /
                        std::max(1, maxFirstVisible);
                    fill(renderer, trackX, thumbY, 8, thumbHeight, {120,170,220,255});
                }
                const std::string footer = status.empty() ?
                    "D-pad / Stick: Select    A: Launch    Esc: Quit" : status;
                int footerWidth = 0, footerHeight = 0;
                if (font) TTF_GetStringSize(font, footer.c_str(), 0, &footerWidth, &footerHeight);
                drawText(renderer, font, footer, (w - footerWidth) / 2.0f,
                         static_cast<float>(h-55), {210,215,225,255});
                SDL_RenderPresent(renderer);
            }
            SDL_Delay(16);
        }
        // Deliberately do not terminate a running game when the launcher exits.
        for (auto* pad : pads) SDL_CloseGamepad(pad);
        for (auto& g : games) if (g.icon) SDL_DestroyTexture(g.icon);
        if (branding.logo) SDL_DestroyTexture(branding.logo);
        if (font) TTF_CloseFont(font);
        SDL_DestroyRenderer(renderer);
        SDL_DestroyWindow(window);
        TTF_Quit(); SDL_Quit();
    } catch (const std::exception& ex) {
        MessageBoxA(nullptr, ex.what(), "Arcade Launcher error", MB_OK | MB_ICONERROR);
        return 1;
    }
    return 0;
}
