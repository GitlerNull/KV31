// Офлайн-проверки меню: раскладка на разных разрешениях, обработка касаний, запись команд рисования для render_ui.py.
#include "menu_ui.h"
#include <cstdio>
#include <cstring>
#include <string>
#include <cmath>
#include <vector>
extern int gHaptics, gSfx; void StubBegin(); std::string StubEnd();
static int gPass = 0, gFail = 0;
#define CHECK(cond, ...) do { if (cond) ++gPass; else { ++gFail; std::printf("  FAIL: "); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)
using namespace ui;
static bool Inside(Rectangle r, int W, int H, float m = 0) { return r.x >= m - 0.01f && r.y >= m - 0.01f && r.x + r.width <= W - m + 0.01f && r.y + r.height <= H - m + 0.01f; }
static bool Overlap(Rectangle a, Rectangle b) { return a.x < b.x + b.width && b.x < a.x + a.width && a.y < b.y + b.height && b.y < a.y + a.height; }
static bool InRect(Rectangle outer, Rectangle in) { return in.x >= outer.x - 0.01f && in.y >= outer.y - 0.01f && in.x + in.width <= outer.x + outer.width + 0.01f && in.y + in.height <= outer.y + outer.height + 0.01f; }
static Fonts MakeFonts() { Font f{}; f.baseSize = 40; return Fonts{f, f, true}; }

// Имитация пальца: нажать/двигать/отпустить с кадрами по 1/60 с. Возвращает действие, сработавшее за всю последовательность.
struct Finger {
    int W, H; Settings* st; bool canExit; float t = 0; int fired = 0; Action last = Action::None; bool released = false, changed = false; Screen scr;
    Result Step(bool down, float x, float y) {
        Frame f{W, H, down, Vector2{x, y}, 1.0f / 60.0f, t}; t += f.dt;
        Result r = Update(scr, f, *st, canExit);
        if (r.action != Action::None) { ++fired; last = r.action; }
        if (r.settingsReleased) released = true;
        if (r.settingsChanged) changed = true;
        return r;
    }
    void Wait(int n) { for (int i = 0; i < n; ++i) Step(false, 0, 0); }
    void Tap(float x, float y, int hold = 5) { for (int i = 0; i < hold; ++i) Step(true, x, y); for (int i = 0; i < 3; ++i) Step(false, 0, 0); }
};
static Rectangle Mid(Rectangle r) { return Rectangle{r.x + r.width * 0.5f, r.y + r.height * 0.5f, 0, 0}; }

int main(int argc, char** argv) {
    const char* dump = argc > 1 ? argv[1] : nullptr;
    Init(MakeFonts());
    const int res[][2] = {{1280, 720}, {1920, 1080}, {2400, 1080}, {2340, 1080}, {2560, 1440}, {800, 480}, {960, 540}, {1024, 600}, {1080, 1920}, {720, 1280}, {1080, 2340}, {600, 1024}};
    std::printf("== menu layout, %zu resolutions ==\n", sizeof(res) / sizeof(res[0]));
    for (auto& rs : res) {
        const int W = rs[0], H = rs[1];
        for (int ex = 0; ex < 2; ++ex) {
            const MenuLayout L = LayoutMenu(W, H, ex == 1); const int n = ex ? 4 : 3;
            for (int i = 0; i < n; ++i) {
                CHECK(Inside(L.btn[i], W, H, 0.02f * std::min(W, H)), "%dx%d menu button %d outside the safe area", W, H, i);
                CHECK(L.btn[i].height >= 0.04f * H && L.btn[i].height >= 36.0f, "%dx%d menu button %d too small to touch (%.0f px)", W, H, i, L.btn[i].height);
                for (int j = i + 1; j < n; ++j) CHECK(!Overlap(L.btn[i], L.btn[j]), "%dx%d menu buttons %d/%d overlap", W, H, i, j);
            }
            CHECK(Inside(L.titleArea, W, H), "%dx%d title area outside the screen", W, H);
            CHECK(L.titleArea.y + L.titleArea.height * 0.80f <= L.btn[0].y, "%dx%d title block overlaps the first button", W, H);
            CHECK(L.version.y + L.version.height <= H, "%dx%d version text below the screen", W, H);
            CHECK(L.btn[n - 1].y + L.btn[n - 1].height <= L.version.y - 4.0f, "%dx%d buttons collide with the version line", W, H);
        }
        const LevelsLayout V = LayoutLevels(W, H);
        for (int i = 0; i < 2; ++i) {
            CHECK(Inside(V.card[i], W, H, 0.01f * std::min(W, H)), "%dx%d level card %d outside", W, H, i);
            CHECK(InRect(V.card[i], V.play[i]), "%dx%d play button %d outside its card", W, H, i);
            CHECK(V.play[i].height >= 0.03f * H && V.play[i].height >= 30.0f, "%dx%d play button %d small", W, H, i);
            CHECK(!Overlap(V.card[i], V.back), "%dx%d card %d overlaps BACK", W, H, i);
            CHECK(V.card[i].y >= V.header.y + V.header.height * 0.9f, "%dx%d card %d overlaps the header", W, H, i);
        }
        CHECK(!Overlap(V.card[0], V.card[1]), "%dx%d level cards overlap", W, H);
        CHECK(Inside(V.back, W, H) && V.back.height >= 30.0f, "%dx%d BACK outside/small", W, H);
        const SettingsLayout S = LayoutSettings(W, H);
        CHECK(Inside(S.panel, W, H), "%dx%d settings panel outside the screen", W, H);
        for (Rectangle r : {S.view, S.viewTrack, S.entities, S.toggle, S.sens, S.sensTrack, S.note, S.back}) CHECK(InRect(S.panel, r), "%dx%d settings element outside the panel", W, H);
        CHECK(!Overlap(S.viewTrack, S.entities) && !Overlap(S.entities, S.sens) && !Overlap(S.sensTrack, S.note) && !Overlap(S.note, S.back), "%dx%d settings rows overlap", W, H);
        CHECK(S.back.height >= 0.03f * H && S.entities.height >= 0.03f * H, "%dx%d settings controls small", W, H);
    }

    std::printf("\n== touch handling ==\n");
    const int W = 2400, H = 1080; Settings st{2, true, SENS_DEFAULT};
    {   // кнопки меню: срабатывают при отпускании над той же кнопкой, ровно один раз
        Finger f{W, H, &st, true, 0, 0, Action::None, false, false, Screen::Menu};
        const MenuLayout L = LayoutMenu(W, H, true);
        f.Step(false, 0, 0); f.Wait(20);
        Action expect[4] = {Action::NewGame, Action::OpenLevels, Action::OpenSettings, Action::Exit};
        for (int i = 0; i < 4; ++i) { f.fired = 0; Rectangle m = Mid(L.btn[i]); f.Tap(m.x, m.y); f.Wait(3); CHECK(f.fired == 1 && f.last == expect[i], "menu button %d fired %d times (action %d)", i, f.fired, (int)f.last); }
        f.fired = 0; { Rectangle m = Mid(L.btn[0]); for (int i = 0; i < 5; ++i) f.Step(true, m.x, m.y); for (int i = 0; i < 3; ++i) f.Step(true, 5, 5); f.Wait(3); }
        CHECK(f.fired == 0, "sliding off a button still fired the action");
        f.fired = 0; f.Tap(5, 5); CHECK(f.fired == 0, "tap on empty space fired an action");
        Finger g{W, H, &st, false, 0, 0, Action::None, false, false, Screen::Menu};
        const MenuLayout L3 = LayoutMenu(W, H, false); g.Step(false, 0, 0); g.Wait(20);
        CHECK(L3.btn[3].width == 0, "EXIT should be hidden when not supported");
    }
    {   // после смены экрана палец от прошлого нажатия не должен сразу нажать кнопку нового экрана
        Finger f{W, H, &st, true, 0, 0, Action::None, false, false, Screen::Levels};
        const LevelsLayout L = LayoutLevels(W, H);
        Rectangle m = Mid(L.back);
        for (int i = 0; i < 4; ++i) f.Step(true, m.x, m.y);      // палец уже лежит на месте кнопки «Назад» в момент появления экрана
        f.Wait(3); CHECK(f.fired == 0, "a finger held over from the previous screen triggered BACK");
        f.Wait(20); f.fired = 0; Rectangle c0 = Mid(L.card[0]); f.Tap(c0.x, c0.y); CHECK(f.fired == 1 && f.last == Action::PlayLevel0, "level 0 card did not start Level 0");
        f.fired = 0; Rectangle c1 = Mid(L.card[1]); f.Tap(c1.x, c1.y); CHECK(f.fired == 1 && f.last == Action::PlayLevel2, "level 2 card did not start Level 2");
        f.fired = 0; f.Tap(m.x, m.y); CHECK(f.fired == 1 && f.last == Action::Back, "BACK did not work");
    }
    {   // настройки: ползунки, переключатель, возврат
        st = Settings{2, true, SENS_DEFAULT};
        Finger f{W, H, &st, true, 0, 0, Action::None, false, false, Screen::Settings};
        const SettingsLayout L = LayoutSettings(W, H);
        f.Step(false, 0, 0); f.Wait(20);
        const float vy = L.viewTrack.y + L.viewTrack.height * 0.5f;
        f.Step(true, L.viewTrack.x + 2, vy); f.Step(true, L.viewTrack.x + 2, vy); f.Step(false, 0, 0);
        CHECK(st.viewChunks == CHUNKS_MIN && f.released, "view-distance slider min: %d released=%d", st.viewChunks, f.released);
        f.released = false; f.Step(true, L.viewTrack.x + L.viewTrack.width - 2, vy + 40); f.Step(false, 0, 0);
        CHECK(st.viewChunks == CHUNKS_MAX && f.released, "view-distance slider max: %d", st.viewChunks);
        const float sy = L.sensTrack.y + L.sensTrack.height * 0.5f;
        f.Step(true, L.sensTrack.x + L.sensTrack.width * 0.5f, sy); f.Step(true, L.sensTrack.x + L.sensTrack.width, sy); f.Step(false, 0, 0);
        CHECK(fabsf(st.sensitivity - SENS_MAX) < 1e-6f, "sensitivity slider max: %f", st.sensitivity);
        f.Step(true, L.sensTrack.x + 10, sy); f.Step(true, L.sensTrack.x - 500, sy); f.Step(false, 0, 0);
        CHECK(fabsf(st.sensitivity - SENS_MIN) < 1e-6f, "sensitivity slider clamps to min: %f", st.sensitivity);
        f.Wait(5); const bool before = st.otherEntities; Rectangle e = Mid(L.entities); f.Tap(e.x, e.y);
        CHECK(st.otherEntities != before, "toggle did not flip");
        f.fired = 0; Rectangle b = Mid(L.back); f.Tap(b.x, b.y); CHECK(f.fired == 1 && f.last == Action::Back, "settings BACK failed");
    }
    CHECK(gHaptics > 0 && gSfx > 0, "no haptic/sound feedback on taps");

    if (dump) {
        struct Scene { const char* name; int W, H; int kind; };
        const Scene scenes[] = {{"menu_1280x720", 1280, 720, 0}, {"menu_2400x1080", 2400, 1080, 0}, {"menu_800x480", 800, 480, 0}, {"menu_1080x2340", 1080, 2340, 0},
                                {"levels_1280x720", 1280, 720, 1}, {"levels_1080x2340", 1080, 2340, 1}, {"settings_1280x720", 1280, 720, 2}, {"settings_800x480", 800, 480, 2},
                                {"won_1280x720", 1280, 720, 3}, {"dead_1280x720", 1280, 720, 4}};
        for (const Scene& sc : scenes) {
            Settings s2{2, true, SENS_DEFAULT}; Screen scr = sc.kind == 1 ? Screen::Levels : sc.kind == 2 ? Screen::Settings : Screen::Menu;
            ResetScreen(scr); float t = 0;
            for (int i = 0; i < 200; ++i) { Frame f{sc.W, sc.H, false, Vector2{0, 0}, 1.0f / 60.0f, t}; Update(scr, f, s2, true); t += f.dt; }
            Frame f{sc.W, sc.H, sc.kind >= 1 && sc.kind <= 2 && false, Vector2{0, 0}, 1.0f / 60.0f, t};
            StubBegin(); Texture2D vig{1, 256, 256, 1, 7}; DrawBackdrop(f, vig);
            if (sc.kind <= 2) DrawScreen(scr, f, s2, true);
            else if (sc.kind == 3) DrawEnd(EndKind::Completed, "LEVEL 2  \xC2\xB7  TECHNICAL COMPLEX", "LEVEL COMPLETED", "The door closes behind you. Something is still listening.", "TIME  05:32", 3.0f, f, vig);
            else DrawEnd(EndKind::Died, nullptr, "YOU DIED", "The lights go out.", nullptr, 3.0f, f, vig);
            FILE* o = std::fopen((std::string(dump) + "/" + sc.name + ".json").c_str(), "w"); std::fputs(StubEnd().c_str(), o); std::fclose(o);
        }
    }
    std::printf("\nRESULT: %d checks passed, %d failed\n", gPass, gFail);
    return gFail ? 1 : 0;
}
