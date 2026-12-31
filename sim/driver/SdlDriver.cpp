#include "SdlDriver.h"

#include <SDL.h>
#include <SD_MMC.h>
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <display/main.h>
#include <lvgl.h>
#include <sim_clock.h>
#ifdef GM_REMOTE_TOUCH
#include <RemoteScreen.h> // fork/display
#include <RemoteScreenParts.h>
#endif
#include <vector>

SdlDriver *SdlDriver::instance = nullptr;
float g_simScaleTarget = -1.0f;
float g_simScaleOffset = 0.0f;
static constexpr float SIM_CUP_WEIGHT = 62.4f; // g, empty dosing cup

#ifdef GM_WIDE_UI
// Fork: the wide display's panel, a 536x240 rectangle (ADR 47).
static constexpr int DISP_W = 536;
static constexpr int DISP_H = 240;
static constexpr bool ROUND_PANEL = false;
#else
// The LilyGo T-RGB panel the default UI targets is 480x480.
static constexpr int DISP_W = 480;
static constexpr int DISP_H = 480;
static constexpr bool ROUND_PANEL = true;
#endif

static SDL_Window *s_window = nullptr;
static SDL_Renderer *s_renderer = nullptr;
static SDL_Texture *s_texture = nullptr;
static SDL_Texture *s_mask = nullptr; // opaque outside the 480px circle, transparent inside

// "Bezel" colour shown outside the round panel (corners of the square window).
static constexpr Uint8 BEZEL_R = 0x28, BEZEL_G = 0x28, BEZEL_B = 0x28;

static lv_disp_draw_buf_t s_draw_buf;
static lv_color_t *s_buf = nullptr;

static int s_mouseX = 0;
static int s_mouseY = 0;
static bool s_mousePressed = false;
// A touch from POST /sim/tap: pressed for s_tapReads reads of the input, moving from (x0, y0) to (x1, y1). Counting
// reads rather than milliseconds means a slow loop cannot miss the press.
static int s_tapReads = 0;
static int s_tapLeft = 0;
static int s_tapX0 = 0, s_tapY0 = 0, s_tapX1 = 0, s_tapY1 = 0;
static bool s_quit = false;
static bool s_changed = true; // the window does not show the texture's newest picture yet
#ifdef GM_SIM_WIDE_PANEL
static std::vector<uint16_t> s_panel(DISP_W *DISP_H); // what the panel shows
static bool s_recording = false;
static std::vector<uint8_t> s_recorded;
#endif

static void disp_flush(lv_disp_drv_t *drv, const lv_area_t *area, lv_color_t *color_p) {
    SDL_Rect r{area->x1, area->y1, area->x2 - area->x1 + 1, area->y2 - area->y1 + 1};
    SDL_UpdateTexture(s_texture, &r, color_p, r.w * (int)sizeof(lv_color_t));
    s_changed = true;
    lv_disp_flush_ready(drv);
}

static void mouse_read(lv_indev_drv_t *drv, lv_indev_data_t *data) {
    (void)drv;
    if (s_tapLeft > 0) {
        const int done = s_tapReads - s_tapLeft;
        const int steps = s_tapReads > 1 ? s_tapReads - 1 : 1;
        data->point.x = s_tapX0 + (s_tapX1 - s_tapX0) * done / steps;
        data->point.y = s_tapY0 + (s_tapY1 - s_tapY0) * done / steps;
        data->state = LV_INDEV_STATE_PR;
        s_tapLeft--;
        return;
    }
    data->point.x = s_mouseX;
    data->point.y = s_mouseY;
    data->state = s_mousePressed ? LV_INDEV_STATE_PR : LV_INDEV_STATE_REL;
}

static void openSdlWindow() {
    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        exit(1);
    }
    s_window =
        SDL_CreateWindow("GaggiMate Simulator", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, DISP_W, DISP_H, SDL_WINDOW_SHOWN);
    s_renderer = SDL_CreateRenderer(s_window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    s_texture = SDL_CreateTexture(s_renderer, SDL_PIXELFORMAT_RGB565, SDL_TEXTUREACCESS_STREAMING, DISP_W, DISP_H);

    // Build the round-display mask: the device panel is a 480px circle, so paint
    // everything outside that circle with the bezel colour and leave the inside
    // transparent. Overlaid on every frame so the square framebuffer reads as round.
    s_mask = SDL_CreateTexture(s_renderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, DISP_W, DISP_H);
    SDL_SetTextureBlendMode(s_mask, SDL_BLENDMODE_BLEND);
    {
        std::vector<uint32_t> px(DISP_W * DISP_H);
        const double cx = DISP_W / 2.0, cy = DISP_H / 2.0, r = DISP_W / 2.0;
        const uint32_t bezel = 0xFF000000u | (BEZEL_R << 16) | (BEZEL_G << 8) | BEZEL_B;
        for (int y = 0; y < DISP_H; y++) {
            for (int x = 0; x < DISP_W; x++) {
                const double dx = x + 0.5 - cx, dy = y + 0.5 - cy;
                px[y * DISP_W + x] = (!ROUND_PANEL || dx * dx + dy * dy <= r * r) ? 0x00000000u : bezel;
            }
        }
        SDL_UpdateTexture(s_mask, nullptr, px.data(), DISP_W * (int)sizeof(uint32_t));
    }
}

void SdlDriver::init() {
    openSdlWindow();

    lv_init();
    s_buf = (lv_color_t *)malloc(DISP_W * DISP_H * sizeof(lv_color_t));
    lv_disp_draw_buf_init(&s_draw_buf, s_buf, nullptr, DISP_W * DISP_H);

    static lv_disp_drv_t disp_drv;
    lv_disp_drv_init(&disp_drv);
    disp_drv.hor_res = DISP_W;
    disp_drv.ver_res = DISP_H;
    disp_drv.flush_cb = disp_flush;
    disp_drv.draw_buf = &s_draw_buf;
    lv_disp_drv_register(&disp_drv);

    static lv_indev_drv_t indev_drv;
    lv_indev_drv_init(&indev_drv);
    indev_drv.type = LV_INDEV_TYPE_POINTER;
    indev_drv.read_cb = mouse_read;
    lv_indev_drv_register(&indev_drv);
#ifdef GM_REMOTE_TOUCH // fork: the device's remote touch (fork/display/RemoteScreen.h) lands on the simulator's own
    remote_screen::touchWith([](int x0, int y0, int x1, int y1, uint32_t ms) {
        SdlDriver::getInstance()->tap(
            x0, y0, x1, y1,
            ms == 0 ? 0
                    : std::max<int>(2, static_cast<int>(std::min<uint32_t>(ms, remote_screen::RemoteTouch::LONGEST_MS) / 30)));
    });
#endif
}

void SdlDriver::pumpAndRender() {
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        switch (e.type) {
        case SDL_QUIT:
            s_quit = true;
            break;
        case SDL_WINDOWEVENT: // uncovered or moved: the window may have lost its picture
            s_changed = true;
            break;
        case SDL_MOUSEMOTION:
            s_mouseX = e.motion.x;
            s_mouseY = e.motion.y;
            break;
        case SDL_MOUSEBUTTONDOWN:
            if (e.button.button == SDL_BUTTON_LEFT) {
                s_mousePressed = true;
                s_mouseX = e.button.x;
                s_mouseY = e.button.y;
            }
            break;
        case SDL_MOUSEBUTTONUP:
            if (e.button.button == SDL_BUTTON_LEFT)
                s_mousePressed = false;
            break;
        case SDL_KEYDOWN:
        case SDL_KEYUP:                                       // keys 1/2 act as the brew/steam inputs of the controller board
            if (e.type == SDL_KEYDOWN && e.key.repeat == 0) { // simulated Bluetooth scale (see SdlDriver.h)
                switch (e.key.keysym.sym) {
                case SDLK_0:
                    g_simScaleTarget = -1.0f;
                    g_simScaleOffset = 0.0f;
                    break;
                case SDLK_t:
                    g_simScaleOffset = g_simScaleTarget > 0.0f ? g_simScaleTarget : 0.0f;
                    break;
                case SDLK_3:
                    g_simScaleTarget = 0.0f;
                    break;
                case SDLK_4:
                    g_simScaleTarget = SIM_CUP_WEIGHT;
                    break;
                case SDLK_5:
                    g_simScaleTarget = SIM_CUP_WEIGHT + 18.0f;
                    break;
                case SDLK_6:
                    g_simScaleTarget = SIM_CUP_WEIGHT + 20.5f;
                    break;
                default:
                    break;
                }
            }
            if (e.key.repeat == 0 && (e.key.keysym.sym == SDLK_1 || e.key.keysym.sym == SDLK_2))
                controller.getClientController()->simulateButton(e.key.keysym.sym == SDLK_1 ? 0 : 1, e.type == SDL_KEYDOWN);
            break;
        default:
            break;
        }
    }
    if (!s_changed) // most turns of the loop: drawing the same picture again took most of the simulator's CPU time
        return;
    s_changed = false;
    SDL_SetRenderDrawColor(s_renderer, BEZEL_R, BEZEL_G, BEZEL_B, 0xFF);
    SDL_RenderClear(s_renderer);
    SDL_RenderCopy(s_renderer, s_texture, nullptr, nullptr);
    SDL_RenderCopy(s_renderer, s_mask, nullptr, nullptr); // round off the corners
    SDL_RenderPresent(s_renderer);
}

bool SdlDriver::installSDCard() { return SD_MMC.begin("/sdcard", true, false); }

bool SdlDriver::shouldQuit() const { return s_quit; }

#ifdef GM_SIM_WIDE_PANEL
// The simulator's own taps go the way of the display's remote finger: the driver asks for it in its touch chip's place.
void SdlDriver::tap(int x, int y, int toX, int toY, int reads) {
    remote_screen::touch(x, y, toX, toY, reads > 0 ? reads * 30 : 0);
}

void SdlDriver::openWindow() { openSdlWindow(); }

void SdlDriver::panelWrite(int x, int y, int w, int h, const uint16_t *pixels) {
    if (x < 0 || y < 0 || w <= 0 || h <= 0 || x + w > DISP_W || y + h > DISP_H)
        return;
    const SDL_Rect r{x, y, w, h};
    SDL_UpdateTexture(s_texture, &r, pixels, w * (int)sizeof(uint16_t));
    s_changed = true;
    for (int row = 0; row < h; row++)
        memcpy(&s_panel[(y + row) * DISP_W + x], pixels + row * w, w * sizeof(uint16_t));
}

void SdlDriver::panelFill(uint16_t color) {
    std::fill(s_panel.begin(), s_panel.end(), color);
    SDL_UpdateTexture(s_texture, nullptr, s_panel.data(), DISP_W * (int)sizeof(uint16_t));
    s_changed = true;
}

// One record: the time in ms, then every fourth pixel of every fourth row.
static void recordPanel() {
    const uint32_t at = millis();
    const auto *bytes = reinterpret_cast<const uint8_t *>(&at);
    s_recorded.insert(s_recorded.end(), bytes, bytes + sizeof(at));
    for (int y = 0; y < DISP_H; y += 4)
        for (int x = 0; x < DISP_W; x += 4) {
            const uint16_t pixel = s_panel[y * DISP_W + x];
            s_recorded.push_back(static_cast<uint8_t>(pixel));
            s_recorded.push_back(static_cast<uint8_t>(pixel >> 8));
        }
}

void SdlDriver::panelShow() {
    SDL_RenderClear(s_renderer);
    SDL_RenderCopy(s_renderer, s_texture, nullptr, nullptr);
    SDL_RenderPresent(s_renderer);
    if (gm_sim_clock_mocked())
        gm_sim_sleep_us(10000); // about what the real panel takes for a picture; the driver's slides draw with no other wait
    if (s_recording && s_recorded.size() < 64u * 1024 * 1024)
        recordPanel();
}

void SdlDriver::panelRecord(bool on) {
    s_recording = on;
    if (!on)
        return;
    s_recorded.clear();
    recordPanel(); // what the panel shows at the start, so a recording is never empty
}

const std::vector<uint8_t> &SdlDriver::panelRecording() const { return s_recorded; }
#else
void SdlDriver::tap(int x, int y, int toX, int toY, int reads) {
    // Two reads pressed make a click and stay short of a long press; a swipe moves over eight.
    s_tapX0 = x;
    s_tapY0 = y;
    s_tapX1 = toX;
    s_tapY1 = toY;
    s_tapReads = reads > 0 ? reads : (x == toX && y == toY) ? 2 : 8;
    s_tapLeft = s_tapReads;
    s_mouseX = toX;
    s_mouseY = toY;
}
#endif

bool SdlDriver::screenshot(const char *path) {
    SDL_SetRenderDrawColor(s_renderer, BEZEL_R, BEZEL_G, BEZEL_B, 0xFF);
    SDL_RenderClear(s_renderer);
    SDL_RenderCopy(s_renderer, s_texture, nullptr, nullptr);
    SDL_RenderCopy(s_renderer, s_mask, nullptr, nullptr); // round off the corners
    SDL_Surface *surface = SDL_CreateRGBSurfaceWithFormat(0, DISP_W, DISP_H, 16, SDL_PIXELFORMAT_RGB565);
    bool saved = false;
    if (surface) {
        saved = SDL_RenderReadPixels(s_renderer, nullptr, SDL_PIXELFORMAT_RGB565, surface->pixels, surface->pitch) == 0 &&
                SDL_SaveBMP(surface, path) == 0;
        SDL_FreeSurface(surface);
    }
    SDL_RenderPresent(s_renderer);
    return saved;
}
