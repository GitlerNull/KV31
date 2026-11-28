// menu_ui.cpp - интерфейс меню KV31. Только raylib-примитивы: ни новых ресурсов, ни утечек (шрифты принадлежат game.cpp).
#include "menu_ui.h"
#include "util.h"
#include "raymath.h"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <algorithm>

namespace ui {

namespace {
constexpr const char* KV31_VERSION = "1.0";     // = versionName в app/build.gradle

// ---------- палитра: тёмная, приглушённые серые, холодный зелёный и тёплый жёлтый акценты ----------
Color C(int r, int g, int b, float a = 1.0f) { return Color{(unsigned char)r, (unsigned char)g, (unsigned char)b, (unsigned char)(Clamp(a, 0.0f, 1.0f) * 255.0f + 0.5f)}; }
const Color TEXT_MAIN = {214, 224, 216, 255};
const Color TEXT_DIM = {150, 166, 160, 255};
const Color ACCENT_WARM = {214, 184, 98, 255};
const Color ACCENT_COLD = {112, 168, 150, 255};
const Color DANGER = {200, 70, 60, 255};

Fonts gF{};
Screen gScreen = Screen::Menu;
float gScreenT = 0.0f;                  // секунд с момента показа экрана (вступительная анимация)
bool gLock = true;                      // входной замок: ждём, пока палец от предыдущего экрана будет отпущен
float gLockT = 0.0f;
bool gPrevDown = false; Vector2 gLastPos{0, 0};
int gPressId = -1, gDragId = -1;
float gPress[8] = {0};                  // сглаженное «нажатие» каждого элемента 0..1
float gFrameAvg = 0.016f; bool gLowFx = false;   // автоматическое упрощение эффектов на слабых устройствах
struct Mote { float x, y, vx, vy, r, a, ph; };
Mote gMotes[28]; bool gMotesInit = false;

float Ease(float x) { x = Clamp(x, 0.0f, 1.0f); return x * x * (3.0f - 2.0f * x); }
float Approach(float v, float target, float rate, float dt) { return v + (target - v) * (1.0f - expf(-rate * dt)); }
bool Hit(Rectangle r, Vector2 p, float pad = 0.0f) { return p.x >= r.x - pad && p.x <= r.x + r.width + pad && p.y >= r.y - pad && p.y <= r.y + r.height + pad; }
// Масштаб интерфейса: ландшафт рассчитан на 1280x720, портрет - на ширину 720 (иначе кнопки на узком экране были бы слишком мелкими).
float Unit(int W, int H) {
    const bool portrait = W < H * 1.1f;
    return portrait ? Clamp(fmaxf(W / 720.0f, H / 1560.0f), 0.62f, 2.4f) : Clamp(fminf(W / 1280.0f, H / 720.0f), 0.55f, 2.4f);
}
float Appear(float delay) { return Ease((gScreenT - delay) / 0.38f); }

// ---------- текст ----------
float SpacingOf(float sz) { return sz * 0.085f; }
float TextW(const Font& f, const char* s, float sz, float spacing) { return MeasureTextEx(f, s, sz, spacing).x; }
float FitSize(const Font& f, const char* s, float sz, float maxW, float spacingFactor) {
    const float w = TextW(f, s, sz, sz * spacingFactor);
    return (w > maxW && w > 0.0f) ? sz * maxW / w : sz;
}
// align: 0 влево, 1 по центру, 2 вправо
void Text(const char* s, float x, float y, float sz, Color c, int align = 0, float spacingFactor = 0.085f, const Font* font = nullptr) {
    const Font& f = font ? *font : gF.text;
    const float sp = sz * spacingFactor, w = TextW(f, s, sz, sp);
    if (align == 1) x -= w * 0.5f; else if (align == 2) x -= w;
    DrawTextEx(f, s, Vector2{x, y}, sz, sp, c);
}
// Название игры: крупный шрифт с разрядкой и мягким свечением.
void TitleText(const char* s, float x, float y, float sz, Color c, float glow) {
    const float sp = sz * 0.10f;
    if (glow > 0.0f) {
        for (int k = 0; k < 2; ++k) {
            const float o = sz * (0.012f + 0.014f * k);
            Color g = C(c.r, c.g, c.b, glow * (k == 0 ? 0.22f : 0.12f));
            DrawTextEx(gF.title, s, Vector2{x - o, y}, sz, sp, g); DrawTextEx(gF.title, s, Vector2{x + o, y}, sz, sp, g);
            DrawTextEx(gF.title, s, Vector2{x, y - o}, sz, sp, g); DrawTextEx(gF.title, s, Vector2{x, y + o}, sz, sp, g);
        }
    }
    DrawTextEx(gF.title, s, Vector2{x, y}, sz, sp, c);
}
// Перенос по словам (до 4 строк).
int WrapLines(const char* s, float sz, float maxW, std::string out[4]) {
    int n = 0; std::string cur; const std::string src(s);
    size_t i = 0;
    while (i <= src.size() && n < 4) {
        size_t j = src.find(' ', i); if (j == std::string::npos) j = src.size();
        const std::string word = src.substr(i, j - i);
        const std::string trial = cur.empty() ? word : cur + " " + word;
        if (!cur.empty() && TextW(gF.text, trial.c_str(), sz, SpacingOf(sz)) > maxW) { out[n++] = cur; cur = word; }
        else cur = trial;
        i = j + 1;
    }
    if (!cur.empty() && n < 4) out[n++] = cur;
    return n;
}

// ---------- примитивы интерфейса ----------
Color Mix(Color a, Color b, float t) { return Color{(unsigned char)(a.r + (b.r - a.r) * t), (unsigned char)(a.g + (b.g - a.g) * t), (unsigned char)(a.b + (b.b - a.b) * t), (unsigned char)(a.a + (b.a - a.a) * t)}; }

// Кнопка: тёмное стекло, акцентная полоска слева (вытягивается при нажатии), стрелка справа; размер слегка уменьшается при нажатии.
void Button(Rectangle r, const char* label, float u, float press, float appear, bool primary, bool chevron = true) {
    if (appear <= 0.001f) return;
    const float a = appear, sc = 1.0f - 0.035f * press;
    const float cx = r.x + r.width * 0.5f - (1.0f - appear) * 26.0f * u, cy = r.y + r.height * 0.5f;
    Rectangle b{cx - r.width * 0.5f * sc, cy - r.height * 0.5f * sc, r.width * sc, r.height * sc};
    const Color accent = primary ? ACCENT_WARM : ACCENT_COLD;
    DrawRectangleRounded(Rectangle{b.x + 2.0f * u, b.y + 4.0f * u, b.width, b.height}, 0.16f, 10, C(0, 0, 0, 0.55f * a));
    DrawRectangleRounded(b, 0.16f, 10, Mix(C(14, 20, 21, 0.90f * a), C(40, 54, 50, 0.96f * a), press * 0.8f + (primary ? 0.18f : 0.0f)));
    DrawRectangleRoundedLinesEx(b, 0.16f, 10, fmaxf(1.0f, 1.5f * u), C(accent.r, accent.g, accent.b, (0.38f + 0.50f * press) * a));
    const float barH = b.height * (0.42f + 0.46f * press);
    DrawRectangleRounded(Rectangle{b.x + 7.0f * u, b.y + (b.height - barH) * 0.5f, 4.0f * u, barH}, 0.5f, 4, C(accent.r, accent.g, accent.b, (0.75f + 0.25f * press) * a));
    const float fs = FitSize(gF.text, label, b.height * 0.40f, b.width - 84.0f * u, 0.085f);
    Text(label, b.x + 28.0f * u, b.y + (b.height - fs) * 0.5f, fs, C(TEXT_MAIN.r, TEXT_MAIN.g, TEXT_MAIN.b, (0.88f + 0.12f * press) * a));
    if (chevron) {
        const float ax = b.x + b.width - 26.0f * u + press * 4.0f * u, ay = cy, s = 7.0f * u;
        const Color cc = C(accent.r, accent.g, accent.b, (0.65f + 0.35f * press) * a);
        DrawLineEx(Vector2{ax - s * 0.6f, ay - s}, Vector2{ax + s * 0.4f, ay}, fmaxf(1.5f, 2.0f * u), cc);
        DrawLineEx(Vector2{ax + s * 0.4f, ay}, Vector2{ax - s * 0.6f, ay + s}, fmaxf(1.5f, 2.0f * u), cc);
    }
}

void Slider(Rectangle track, float value, float press, float appear, Color accent) {
    const float a = appear, v = Clamp(value, 0.0f, 1.0f);
    DrawRectangleRounded(track, 0.5f, 6, C(255, 255, 255, 0.14f * a));
    DrawRectangleRounded(Rectangle{track.x, track.y, fmaxf(track.height, track.width * v), track.height}, 0.5f, 6, C(accent.r, accent.g, accent.b, 0.9f * a));
    const float kx = track.x + track.width * v, ky = track.y + track.height * 0.5f, kr = track.height * (1.15f + 0.30f * press);
    DrawCircleV(Vector2{kx, ky}, kr * 1.9f, C(accent.r, accent.g, accent.b, 0.10f * press * a));
    DrawCircleV(Vector2{kx, ky}, kr, C(236, 232, 214, a));
    DrawCircleLines((int)kx, (int)ky, kr, C(accent.r, accent.g, accent.b, 0.9f * a));
}

void Switch(Rectangle r, bool on, float u, float press, float appear) {
    const float a = appear;
    const Color onC = ACCENT_COLD, offC = C(110, 90, 84, 1);
    DrawRectangleRounded(r, 0.5f, 8, Mix(C(offC.r, offC.g, offC.b, 0.55f * a), C(onC.r, onC.g, onC.b, 0.75f * a), on ? 1.0f : 0.0f));
    DrawRectangleRoundedLinesEx(r, 0.5f, 8, fmaxf(1.0f, 1.5f * u), C(255, 255, 255, 0.35f * a));
    const float kr = r.height * (0.38f + 0.04f * press);
    const float kx = on ? r.x + r.width - r.height * 0.5f : r.x + r.height * 0.5f;
    DrawCircleV(Vector2{kx, r.y + r.height * 0.5f}, kr, C(240, 236, 220, a));
}

void Panel(Rectangle r, float u, float appear, Color edge) {
    const float a = appear;
    DrawRectangleRounded(Rectangle{r.x + 3.0f * u, r.y + 6.0f * u, r.width, r.height}, 0.03f, 12, C(0, 0, 0, 0.5f * a));
    DrawRectangleRounded(r, 0.03f, 12, C(9, 13, 14, 0.93f * a));
    DrawRectangleRoundedLinesEx(r, 0.03f, 12, fmaxf(1.0f, 1.5f * u), C(edge.r, edge.g, edge.b, 0.50f * a));
}

// ---------- раскладка (чистые функции) ----------
SettingsLayout SettingsLayoutImpl(int W, int H) {
    SettingsLayout L{};
    const float s = fminf(Unit(W, H), H * 0.90f / 560.0f), pad = 36.0f * s;
    L.u = s;
    const float pw = fminf(W * 0.88f, 860.0f * s), ph = 560.0f * s;
    L.panel = {(W - pw) * 0.5f, (H - ph) * 0.5f, pw, ph};
    const float x = L.panel.x + pad, w = pw - 2.0f * pad, y0 = L.panel.y;
    L.view = {x, y0 + 100.0f * s, w, 30.0f * s};
    L.viewTrack = {x, y0 + 156.0f * s, w, 10.0f * s};
    L.entities = {x, y0 + 214.0f * s, w, 76.0f * s};
    L.toggle = {x + w - 84.0f * s, L.entities.y + 12.0f * s, 76.0f * s, 38.0f * s};
    L.sens = {x, y0 + 312.0f * s, w, 30.0f * s};
    L.sensTrack = {x, y0 + 368.0f * s, w, 10.0f * s};
    L.note = {x, y0 + 420.0f * s, w, 24.0f * s};
    L.back = {x, y0 + ph - pad - 58.0f * s, fminf(340.0f * s, w), 58.0f * s};
    return L;
}

// какой элемент под пальцем: Menu 0..3 кнопки; Levels 0,1 карточки, 2 назад; Settings 0 дальность, 1 переключатель, 2 чувствительность, 3 назад
int Pick(Screen s, int W, int H, Vector2 p, bool canExit) {
    if (s == Screen::Menu) {
        const MenuLayout L = LayoutMenu(W, H, canExit);
        for (int i = 0; i < (canExit ? 4 : 3); ++i) if (Hit(L.btn[i], p, 3.0f * L.u)) return i;
    } else if (s == Screen::Levels) {
        const LevelsLayout L = LayoutLevels(W, H);
        for (int i = 0; i < 2; ++i) if (Hit(L.card[i], p)) return i;
        if (Hit(L.back, p, 4.0f * L.u)) return 2;
    } else {
        const SettingsLayout L = SettingsLayoutImpl(W, H);
        Rectangle vt{L.viewTrack.x - 14.0f * L.u, L.viewTrack.y - 30.0f * L.u, L.viewTrack.width + 28.0f * L.u, L.viewTrack.height + 60.0f * L.u};
        Rectangle st{L.sensTrack.x - 14.0f * L.u, L.sensTrack.y - 30.0f * L.u, L.sensTrack.width + 28.0f * L.u, L.sensTrack.height + 60.0f * L.u};
        if (Hit(vt, p)) return 0;
        if (Hit(L.entities, p)) return 1;
        if (Hit(st, p)) return 2;
        if (Hit(L.back, p, 4.0f * L.u)) return 3;
    }
    return -1;
}

float Fraction(Rectangle track, float x) { return Clamp((x - track.x) / track.width, 0.0f, 1.0f); }
} // namespace

MenuLayout LayoutMenu(int W, int H, bool canExit) {
    MenuLayout L{};
    const float u = Unit(W, H); L.u = u;
    L.landscape = W >= H * 1.15f;
    const int n = canExit ? 4 : 3;
    const float bh = fmaxf(60.0f * u, fminf(0.085f * H, 66.0f * u)), gap = 14.0f * u, stack = n * bh + (n - 1) * gap;   // на низких экранах кнопки не мельче удобной зоны касания
    float x0, bw, y0;
    if (L.landscape) {
        x0 = fmaxf(W * 0.07f, 40.0f * u); bw = fminf(W * 0.38f, 480.0f * u);
        L.titleArea = {x0, H * 0.09f, bw * 1.3f, H * 0.32f};
        y0 = H * 0.47f;
    } else {
        bw = fminf(W * 0.84f, 560.0f * u); x0 = (W - bw) * 0.5f;
        L.titleArea = {x0, H * 0.09f, bw, H * 0.24f};
        y0 = H * 0.42f;
    }
    y0 = fminf(y0, H - 60.0f * u - stack);                     // стопка кнопок всегда помещается на экране
    for (int i = 0; i < 4; ++i) L.btn[i] = (i < n) ? Rectangle{x0, y0 + i * (bh + gap), bw, bh} : Rectangle{0, 0, 0, 0};
    L.version = {x0, H - 38.0f * u, 420.0f * u, 22.0f * u};
    return L;
}

LevelsLayout LayoutLevels(int W, int H) {
    LevelsLayout L{};
    const float u = Unit(W, H); L.u = u;
    const float margin = fmaxf(W * 0.06f, 36.0f * u), gap = 24.0f * u;
    L.header = {margin, H * 0.06f, W - 2.0f * margin, 56.0f * u};
    const float backY = H - fmaxf(H * 0.045f, 20.0f * u) - 52.0f * u;
    L.back = {margin, backY, 200.0f * u, 52.0f * u};
    if (W >= H * 1.1f) {
        const float cw = fminf((W - 2.0f * margin - gap) * 0.5f, 620.0f * u), ch = fminf(H * 0.56f, 430.0f * u);
        const float x0 = (W - (2.0f * cw + gap)) * 0.5f, cy = H * 0.20f;
        for (int i = 0; i < 2; ++i) L.card[i] = {x0 + i * (cw + gap), cy, cw, ch};
    } else {
        const float cw = fminf(W - 2.0f * margin, 620.0f * u), top = H * 0.15f;
        const float ch = fminf((backY - top - gap - 14.0f * u) * 0.5f, 340.0f * u);
        for (int i = 0; i < 2; ++i) L.card[i] = {(W - cw) * 0.5f, top + i * (ch + gap), cw, ch};
    }
    for (int i = 0; i < 2; ++i) L.play[i] = {L.card[i].x + 16.0f * u, L.card[i].y + L.card[i].height - 16.0f * u - 52.0f * u, L.card[i].width - 32.0f * u, 52.0f * u};
    return L;
}
SettingsLayout LayoutSettings(int W, int H) { return SettingsLayoutImpl(W, H); }

void Init(const Fonts& fonts) { gF = fonts; }

void ResetScreen(Screen s) {
    gScreen = s; gScreenT = 0.0f; gLock = true; gLockT = 0.12f; gPressId = -1; gDragId = -1;
    for (float& p : gPress) p = 0.0f;
}

Result Update(Screen s, const Frame& f, Settings& st, bool canExit) {
    Result r;
    if (s != gScreen) ResetScreen(s);
    gScreenT += f.dt;
    if (gLockT > 0.0f) gLockT -= f.dt;
    if (f.down) gLastPos = f.pos;
    if (gLock) {                                       // пока палец от прошлого экрана не отпущен, нажатия игнорируются
        if (!f.down && gLockT <= 0.0f) gLock = false;
        gPrevDown = f.down;
        return r;
    }
    const bool rising = f.down && !gPrevDown, falling = !f.down && gPrevDown;
    if (rising) {
        gPressId = Pick(s, f.W, f.H, gLastPos, canExit);
        const bool slider = (s == Screen::Settings && (gPressId == 0 || gPressId == 2));
        gDragId = slider ? gPressId : -1;
        if (gPressId >= 0) Haptic(10);
    }
    if (f.down && gDragId >= 0) {                      // перетаскивание ползунка
        const SettingsLayout L = SettingsLayoutImpl(f.W, f.H);
        if (gDragId == 0) {
            const int v = CHUNKS_MIN + (int)lroundf(Fraction(L.viewTrack, gLastPos.x) * (CHUNKS_MAX - CHUNKS_MIN));
            if (v != st.viewChunks) { st.viewChunks = v; r.settingsChanged = true; Haptic(8); }
        } else {
            const float v = SENS_MIN + Fraction(L.sensTrack, gLastPos.x) * (SENS_MAX - SENS_MIN);
            if (fabsf(v - st.sensitivity) > 0.000015f) { st.sensitivity = v; r.settingsChanged = true; }
        }
    }
    if (falling) {
        const int up = Pick(s, f.W, f.H, gLastPos, canExit);
        if (gDragId >= 0) r.settingsReleased = true;
        else if (gPressId >= 0 && up == gPressId) {    // действие срабатывает при отпускании над тем же элементом
            Haptic(18); Sfx(SFX_PICK, 0.30f);
            if (s == Screen::Menu) r.action = gPressId == 0 ? Action::NewGame : gPressId == 1 ? Action::OpenLevels : gPressId == 2 ? Action::OpenSettings : Action::Exit;
            else if (s == Screen::Levels) r.action = gPressId == 0 ? Action::PlayLevel0 : gPressId == 1 ? Action::PlayLevel2 : Action::Back;
            else if (gPressId == 1) { st.otherEntities = !st.otherEntities; r.settingsChanged = true; r.settingsReleased = true; }
            else if (gPressId == 3) r.action = Action::Back;
        }
        gPressId = -1; gDragId = -1;
    }
    for (int i = 0; i < 8; ++i) {
        const bool on = f.down && gPressId == i && Pick(s, f.W, f.H, gLastPos, canExit) == i;
        gPress[i] = Approach(gPress[i], on ? 1.0f : 0.0f, 16.0f, f.dt);
    }
    gPrevDown = f.down;
    return r;
}

// ---------- фон ----------
void DrawBackdrop(const Frame& f, Texture2D vignette) {
    const int W = f.W, H = f.H; const float u = Unit(W, H);
    gFrameAvg = Approach(gFrameAvg, fminf(f.dt, 0.1f), 1.5f, f.dt);
    if (!gLowFx && gFrameAvg > 0.027f) gLowFx = true;           // < ~37 FPS: отключаем пылинки и линии развёртки
    else if (gLowFx && gFrameAvg < 0.019f) gLowFx = false;
    DrawRectangle(0, 0, W, H, C(2, 4, 5, 0.50f));
    DrawRectangleGradientH(0, 0, (int)(W * 0.72f), H, C(2, 4, 5, 0.80f), C(2, 4, 5, 0.0f));          // левая часть темнее: читаемость текста
    DrawRectangleGradientV(0, (int)(H * 0.52f), W, (int)(H - H * 0.52f), C(18, 28, 26, 0.0f), C(18, 28, 26, 0.42f));   // лёгкий туман у пола
    if (vignette.id != 0) DrawTexturePro(vignette, Rectangle{0, 0, 256, 256}, Rectangle{0, 0, (float)W, (float)H}, Vector2{0, 0}, 0.0f, C(255, 255, 255, 0.80f));
    DrawRectangleGradientV(0, 0, W, (int)(H * 0.07f), C(0, 0, 0, 0.55f), C(0, 0, 0, 0.0f));
    DrawRectangleGradientV(0, (int)(H * 0.93f), W, (int)(H * 0.07f) + 1, C(0, 0, 0, 0.0f), C(0, 0, 0, 0.55f));
    if (!gLowFx) {
        if (!gMotesInit) {
            for (int i = 0; i < 28; ++i) gMotes[i] = {(float)GetRandomValue(0, 1000) / 1000.0f, (float)GetRandomValue(0, 1000) / 1000.0f,
                (float)GetRandomValue(-10, 10) / 4000.0f, -(float)GetRandomValue(8, 30) / 4000.0f, 0.8f + (float)GetRandomValue(0, 100) / 70.0f, 0.05f + (float)GetRandomValue(0, 100) / 700.0f, (float)GetRandomValue(0, 628) / 100.0f};
            gMotesInit = true;
        }
        for (Mote& m : gMotes) {                                // медленные пылинки в луче света
            m.x += (m.vx + 0.004f * sinf(f.time * 0.4f + m.ph)) * f.dt; m.y += m.vy * f.dt;
            if (m.y < -0.02f) { m.y = 1.02f; m.x = (float)GetRandomValue(0, 1000) / 1000.0f; }
            if (m.x < -0.02f) m.x = 1.02f;
            if (m.x > 1.02f) m.x = -0.02f;
            DrawCircleV(Vector2{m.x * W, m.y * H}, m.r * u, C(220, 205, 150, m.a * (0.6f + 0.4f * sinf(f.time * 0.9f + m.ph))));
        }
        const int step = (int)fmaxf(3.0f, 3.0f * u);
        for (int y = 0; y < H; y += step * 2) DrawRectangle(0, y, W, step > 3 ? 2 : 1, C(0, 0, 0, 0.06f));   // тонкие линии развёртки
    }
}

// ---------- экраны ----------
namespace {
void DrawMenuScreen(const Frame& f, bool canExit) {
    const MenuLayout L = LayoutMenu(f.W, f.H, canExit); const float u = L.u;
    const Rectangle a = L.titleArea;
    // мягкое «дыхание» названия и редкий слабый провал яркости (не чаще раза в ~9 с, неглубокий)
    float breath = 0.94f + 0.06f * sinf(f.time * 0.8f);
    const float cyc = fmodf(f.time, 9.0f);
    if (cyc > 8.55f && cyc < 8.68f) breath *= 0.78f;
    const float ap0 = Appear(0.00f), ap1 = Appear(0.10f), ap2 = Appear(0.22f);
    Text(T("BACKROOMS  /  UNOFFICIAL", "ЗАКУЛИСЬЕ  /  НЕОФИЦИАЛЬНО"), a.x + 4.0f * u, a.y, 18.0f * u, C(ACCENT_COLD.r, ACCENT_COLD.g, ACCENT_COLD.b, 0.85f * ap0), 0, 0.22f);
    const float ts = fminf(124.0f * u, a.width / 2.9f);
    TitleText("KV31", a.x - 4.0f * u, a.y + 26.0f * u - (1.0f - ap0) * 14.0f * u, ts, C(ACCENT_WARM.r, ACCENT_WARM.g, ACCENT_WARM.b, (unsigned char)(255 * ap0 * breath) / 255.0f), 0.9f * ap0 * breath);
    const float ly = a.y + 26.0f * u + ts * 1.08f;
    DrawRectangle((int)(a.x), (int)ly, (int)(a.width * 0.62f * ap1), (int)fmaxf(2.0f, 2.0f * u), C(ACCENT_WARM.r, ACCENT_WARM.g, ACCENT_WARM.b, 0.85f * ap1));
    DrawRectangle((int)(a.x), (int)ly, (int)(18.0f * u * ap1), (int)fmaxf(2.0f, 2.0f * u) + (int)(3.0f * u), C(ACCENT_WARM.r, ACCENT_WARM.g, ACCENT_WARM.b, ap1));
    const float ss = FitSize(gF.text, T("AN UNOFFICIAL BACKROOMS EXPERIENCE", "НЕОФИЦИАЛЬНОЕ ПУТЕШЕСТВИЕ ПО ЗАКУЛИСЬЮ"), 20.0f * u, a.width * 0.95f, 0.085f);
    Text(T("AN UNOFFICIAL BACKROOMS EXPERIENCE", "НЕОФИЦИАЛЬНОЕ ПУТЕШЕСТВИЕ ПО ЗАКУЛИСЬЮ"), a.x + 2.0f * u, ly + 14.0f * u, ss, C(TEXT_MAIN.r, TEXT_MAIN.g, TEXT_MAIN.b, 0.78f * ap2));
    const float ts2 = FitSize(gF.text, T("TWO LOCATIONS  /  ONE WAY OUT", "ДВЕ ЛОКАЦИИ  /  ОДИН ВЫХОД"), 16.0f * u, a.width * 0.95f, 0.18f);
    Text(T("TWO LOCATIONS  /  ONE WAY OUT", "ДВЕ ЛОКАЦИИ  /  ОДИН ВЫХОД"), a.x + 2.0f * u, ly + 14.0f * u + ss * 1.5f, ts2, C(TEXT_DIM.r, TEXT_DIM.g, TEXT_DIM.b, 0.80f * ap2), 0, 0.18f);

    const char* labels[4] = {T("NEW GAME", "НОВАЯ ИГРА"), T("SELECT LEVEL", "ВЫБОР УРОВНЯ"), T("SETTINGS", "НАСТРОЙКИ"), T("EXIT", "ВЫХОД")};
    for (int i = 0; i < (canExit ? 4 : 3); ++i) Button(L.btn[i], labels[i], u, gPress[i], Appear(0.30f + 0.08f * i), i == 0, i != 3);
    char ver[64]; snprintf(ver, sizeof ver, "KV31  v%s", KV31_VERSION);
    Text(ver, L.version.x + 2.0f * u, L.version.y, 15.0f * u, C(TEXT_DIM.r, TEXT_DIM.g, TEXT_DIM.b, 0.6f * Appear(0.8f)), 0, 0.12f);
}

void DrawLevelCard(Rectangle r, float u, float press, float appear, int number, const char* kicker, const char* title, const char* desc, Color accent, Rectangle play, int style) {
    if (appear <= 0.001f) return;
    const float a = appear, sc = 1.0f - 0.02f * press;
    const float cx = r.x + r.width * 0.5f, cy = r.y + r.height * 0.5f + (1.0f - appear) * 20.0f * u;
    Rectangle b{cx - r.width * 0.5f * sc, cy - r.height * 0.5f * sc, r.width * sc, r.height * sc};
    const float dy = b.y - r.y;
    DrawRectangleRounded(Rectangle{b.x + 3.0f * u, b.y + 6.0f * u, b.width, b.height}, 0.035f, 12, C(0, 0, 0, 0.55f * a));
    DrawRectangleRounded(b, 0.035f, 12, Mix(C(10, 15, 16, 0.94f * a), C(24, 34, 33, 0.97f * a), press * 0.7f));
    // «визуальная карточка»: цветная полоса-превью с мотивом уровня
    const float ph = b.height * 0.33f; Rectangle strip{b.x + 10.0f * u, b.y + 10.0f * u, b.width - 20.0f * u, ph};
    if (style == 0) {   // Level 0: жёлтые комнаты - тёплый градиент и вертикальные стыки стен
        DrawRectangleGradientV((int)strip.x, (int)strip.y, (int)strip.width, (int)strip.height, C(96, 86, 44, 0.85f * a), C(40, 36, 20, 0.85f * a));
        for (int i = 1; i < 9; ++i) DrawRectangle((int)(strip.x + strip.width * i / 9.0f), (int)strip.y, (int)fmaxf(1.0f, u), (int)strip.height, C(0, 0, 0, 0.25f * a));
        DrawRectangle((int)strip.x, (int)(strip.y + strip.height * 0.78f), (int)strip.width, (int)(strip.height * 0.22f), C(24, 22, 12, 0.7f * a));
    } else {            // Level 2: холодные трубы и тёмный бетон
        DrawRectangleGradientV((int)strip.x, (int)strip.y, (int)strip.width, (int)strip.height, C(40, 70, 72, 0.85f * a), C(14, 24, 28, 0.85f * a));
        for (int i = 0; i < 3; ++i) { const float py = strip.y + strip.height * (0.22f + 0.22f * i); DrawRectangle((int)strip.x, (int)py, (int)strip.width, (int)(strip.height * 0.09f), C(120, 160, 160, (0.28f - 0.06f * i) * a)); }
        DrawRectangle((int)(strip.x + strip.width * 0.72f), (int)strip.y, (int)(strip.width * 0.05f), (int)strip.height, C(10, 16, 18, 0.7f * a));
    }
    char num[8]; snprintf(num, sizeof num, "%02d", number);
    Text(num, strip.x + strip.width - 12.0f * u, strip.y + strip.height * 0.5f - 34.0f * u, 68.0f * u, C(255, 255, 255, 0.16f * a), 2, 0.05f, &gF.title);
    DrawRectangleLinesEx(strip, fmaxf(1.0f, u), C(accent.r, accent.g, accent.b, 0.45f * a));
    float y = strip.y + strip.height + 14.0f * u;
    Text(kicker, b.x + 18.0f * u, y, 15.0f * u, C(accent.r, accent.g, accent.b, 0.95f * a), 0, 0.2f); y += 24.0f * u;
    const float fs = FitSize(gF.text, title, 27.0f * u, b.width - 36.0f * u, 0.085f);
    Text(title, b.x + 18.0f * u, y, fs, C(TEXT_MAIN.r, TEXT_MAIN.g, TEXT_MAIN.b, a)); y += fs + 8.0f * u;
    std::string lines[4]; const float ds = 17.0f * u;
    const int n = WrapLines(desc, ds, b.width - 36.0f * u, lines);
    for (int i = 0; i < n; ++i) { if (y + ds > play.y - 10.0f * u + dy) break; Text(lines[i].c_str(), b.x + 18.0f * u, y, ds, C(TEXT_DIM.r, TEXT_DIM.g, TEXT_DIM.b, 0.95f * a)); y += ds * 1.3f; }
    // индикация доступности: оба уровня реально доступны
    const float cr = 5.0f * u; const float chipY = play.y - 22.0f * u + dy;
    DrawCircleV(Vector2{b.x + 22.0f * u, chipY + 8.0f * u}, cr, C(110, 200, 140, a));
    Text(T("AVAILABLE", "ДОСТУПЕН"), b.x + 34.0f * u, chipY, 14.0f * u, C(110, 200, 140, 0.95f * a), 0, 0.18f);
    Rectangle pb{play.x + (b.x - r.x), play.y + dy, play.width * sc, play.height};
    Button(pb, T("PLAY", "ИГРАТЬ"), u, press, 1.0f * a, true);
    DrawRectangleRoundedLinesEx(b, 0.035f, 12, fmaxf(1.0f, 1.5f * u), C(accent.r, accent.g, accent.b, (0.30f + 0.55f * press) * a));
}

void DrawLevelsScreen(const Frame& f) {
    const LevelsLayout L = LayoutLevels(f.W, f.H); const float u = L.u;
    const float ap = Appear(0.0f);
    Text(T("LOCATIONS", "ЛОКАЦИИ"), L.header.x + 2.0f * u, L.header.y, 16.0f * u, C(ACCENT_COLD.r, ACCENT_COLD.g, ACCENT_COLD.b, 0.85f * ap), 0, 0.22f);
    Text(T("SELECT LEVEL", "ВЫБОР УРОВНЯ"), L.header.x, L.header.y + 22.0f * u, FitSize(gF.text, T("SELECT LEVEL", "ВЫБОР УРОВНЯ"), 40.0f * u, L.header.width, 0.085f), C(ACCENT_WARM.r, ACCENT_WARM.g, ACCENT_WARM.b, ap));
    DrawRectangle((int)L.header.x, (int)(L.header.y + 22.0f * u + 46.0f * u), (int)(140.0f * u * ap), (int)fmaxf(2.0f, 2.0f * u), C(ACCENT_WARM.r, ACCENT_WARM.g, ACCENT_WARM.b, 0.8f * ap));
    DrawLevelCard(L.card[0], u, gPress[0], Appear(0.12f), 0, T("LEVEL 0", "УРОВЕНЬ 0"), T("THE LOBBY", "ЛОББИ"),
                  T("Endless yellow rooms and buzzing lights. Find the hatch in the floor.", "Бесконечные жёлтые комнаты и гул ламп. Найдите люк в полу."), C(196, 176, 96), L.play[0], 0);
    DrawLevelCard(L.card[1], u, gPress[1], Appear(0.22f), 2, T("LEVEL 2", "УРОВЕНЬ 2"), T("TECHNICAL COMPLEX", "ТЕХНИЧЕСКИЙ КОМПЛЕКС"),
                  T("Abandoned service tunnels and power rooms. Find the real exit.", "Заброшенные служебные тоннели и электрощитовые. Найдите настоящий выход."), C(112, 168, 160), L.play[1], 1);
    Button(L.back, T("BACK", "НАЗАД"), u, gPress[2], Appear(0.34f), false, false);
}

void DrawSettingsScreen(const Frame& f, const Settings& st) {
    const SettingsLayout L = SettingsLayoutImpl(f.W, f.H); const float u = L.u;
    const float ap = Appear(0.0f);
    Panel(L.panel, u, ap, ACCENT_WARM);
    const float x = L.panel.x + 36.0f * u;
    Text(T("SETTINGS", "НАСТРОЙКИ"), x, L.panel.y + 26.0f * u, 38.0f * u, C(ACCENT_WARM.r, ACCENT_WARM.g, ACCENT_WARM.b, ap));
    DrawRectangle((int)x, (int)(L.panel.y + 72.0f * u), (int)(120.0f * u * ap), (int)fmaxf(2.0f, 2.0f * u), C(ACCENT_WARM.r, ACCENT_WARM.g, ACCENT_WARM.b, 0.8f * ap));
    char val[64];
    const float a1 = Appear(0.10f), a2 = Appear(0.18f), a3 = Appear(0.26f), a4 = Appear(0.34f);
    // дальность прорисовки: 1 чанк = 16 клеток x 2 м
    const char* chunkWord = st.viewChunks == 1 ? "ЧАНК" : "ЧАНКА";
    snprintf(val, sizeof val, "%d %s  (%d %s)", st.viewChunks, T("CHUNKS", chunkWord), (int)(st.viewChunks * CHUNK * CELL), T("m", "м"));
    Text(T("RENDER DISTANCE", "ДАЛЬНОСТЬ ПРОРИСОВКИ"), x, L.view.y, 21.0f * u, C(TEXT_MAIN.r, TEXT_MAIN.g, TEXT_MAIN.b, a1));
    Text(val, x + L.view.width, L.view.y, 21.0f * u, C(ACCENT_WARM.r, ACCENT_WARM.g, ACCENT_WARM.b, a1), 2);
    Slider(L.viewTrack, (st.viewChunks - CHUNKS_MIN) / (float)(CHUNKS_MAX - CHUNKS_MIN), gPress[0], a1, ACCENT_WARM);
    for (int i = 0; i <= CHUNKS_MAX - CHUNKS_MIN; ++i)       // метки шагов под ползунком
        DrawRectangle((int)(L.viewTrack.x + L.viewTrack.width * i / (float)(CHUNKS_MAX - CHUNKS_MIN) - u), (int)(L.viewTrack.y + 20.0f * u), (int)fmaxf(2.0f, 2.0f * u), (int)(7.0f * u), C(255, 255, 255, 0.28f * a1));
    // остальные сущности (Физичка всегда активна)
    DrawRectangleRounded(L.entities, 0.14f, 8, Mix(C(14, 20, 21, 0.85f * a2), C(34, 46, 44, 0.95f * a2), gPress[1] * 0.7f));
    DrawRectangleRoundedLinesEx(L.entities, 0.14f, 8, fmaxf(1.0f, 1.2f * u), C(ACCENT_COLD.r, ACCENT_COLD.g, ACCENT_COLD.b, (0.30f + 0.4f * gPress[1]) * a2));
    Text(T("OTHER ENTITIES", "ОСТАЛЬНЫЕ СУЩНОСТИ"), L.entities.x + 18.0f * u, L.entities.y + 12.0f * u, 21.0f * u, C(TEXT_MAIN.r, TEXT_MAIN.g, TEXT_MAIN.b, a2));
    Text(st.otherEntities ? T("ON", "ВКЛЮЧЕНЫ") : T("OFF", "ОТКЛЮЧЕНЫ"), L.entities.x + 18.0f * u, L.entities.y + 42.0f * u, 16.0f * u,
         st.otherEntities ? C(150, 220, 160, a2) : C(220, 150, 130, a2), 0, 0.15f);
    Rectangle tg = L.toggle; tg.x -= 6.0f * u;
    Switch(tg, st.otherEntities, u, gPress[1], a2);
    // чувствительность камеры
    snprintf(val, sizeof val, "%d%%", (int)lroundf(st.sensitivity / SENS_DEFAULT * 100.0f));
    Text(T("CAMERA SENSITIVITY", "ЧУВСТВИТЕЛЬНОСТЬ КАМЕРЫ"), x, L.sens.y, 21.0f * u, C(TEXT_MAIN.r, TEXT_MAIN.g, TEXT_MAIN.b, a3));
    Text(val, x + L.sens.width, L.sens.y, 21.0f * u, C(ACCENT_WARM.r, ACCENT_WARM.g, ACCENT_WARM.b, a3), 2);
    Slider(L.sensTrack, (st.sensitivity - SENS_MIN) / (SENS_MAX - SENS_MIN), gPress[2], a3, ACCENT_WARM);
    const char* note = T("FIZICHKA ALWAYS REMAINS ACTIVE", "ФИЗИЧКА ВСЕГДА ОСТАЁТСЯ АКТИВНОЙ");
    Text(note, x, L.note.y, FitSize(gF.text, note, 16.0f * u, L.note.width, 0.12f), C(TEXT_DIM.r, TEXT_DIM.g, TEXT_DIM.b, 0.85f * a4), 0, 0.12f);
    Button(L.back, T("BACK", "НАЗАД"), u, gPress[3], a4, true, false);
}
} // namespace

void DrawScreen(Screen s, const Frame& f, const Settings& st, bool canExit) {
    if (s != gScreen) return;                    // экран ещё не инициализирован Update()
    if (s == Screen::Menu) DrawMenuScreen(f, canExit);
    else if (s == Screen::Levels) DrawLevelsScreen(f);
    else DrawSettingsScreen(f, st);
}

// ---------- экран итога ----------
void DrawEnd(EndKind kind, const char* kicker, const char* title, const char* subtitle, const char* detail, float t, const Frame& f, Texture2D vignette) {
    const int W = f.W, H = f.H; const float u = Unit(W, H);
    Color accent = kind == EndKind::Died ? DANGER : (kind == EndKind::Completed ? ACCENT_WARM : ACCENT_COLD);
    Color titleC = kind == EndKind::Died ? C(226, 84, 70) : C(232, 238, 222);
    const float aFade = Ease(t / 0.9f);
    DrawRectangle(0, 0, W, H, C(1, 3, 4, 0.84f * aFade));
    DrawRectangleGradientV(0, 0, W, H, C(accent.r, accent.g, accent.b, 0.0f), C(accent.r / 4, accent.g / 4, accent.b / 4, 0.18f * aFade));
    if (vignette.id != 0) DrawTexturePro(vignette, Rectangle{0, 0, 256, 256}, Rectangle{0, 0, (float)W, (float)H}, Vector2{0, 0}, 0.0f, C(255, 255, 255, 0.85f * aFade));
    const float cx = W * 0.5f, maxW = W * 0.90f;
    const float a0 = Ease((t - 0.25f) / 0.6f), a1 = Ease((t - 0.7f) / 0.6f), a2 = Ease((t - 1.1f) / 0.6f);
    float y = H * 0.30f;
    if (kicker) { Text(kicker, cx, y, FitSize(gF.text, kicker, 18.0f * u, maxW, 0.22f), C(accent.r, accent.g, accent.b, 0.9f * a0), 1, 0.22f); }
    y += 34.0f * u;
    const float breath = 0.96f + 0.04f * sinf(f.time * 1.3f);
    const float ts = FitSize(gF.text, title, fminf(H * 0.11f, 92.0f * u), maxW, 0.10f);
    Text(title, cx, y + (1.0f - a0) * 10.0f * u, ts, C(titleC.r, titleC.g, titleC.b, a0 * breath), 1, 0.10f);
    y += ts * 1.25f;
    const float lw = fminf(W * 0.34f, 360.0f * u) * a1;
    DrawRectangle((int)(cx - lw * 0.5f), (int)y, (int)lw, (int)fmaxf(2.0f, 2.0f * u), C(accent.r, accent.g, accent.b, 0.85f * a1));
    y += 24.0f * u;
    if (subtitle) {
        std::string lines[4]; const float ss = 20.0f * u;
        const int n = WrapLines(subtitle, ss, W * 0.74f, lines);
        for (int i = 0; i < n; ++i) { Text(lines[i].c_str(), cx, y, ss, C(TEXT_MAIN.r, TEXT_MAIN.g, TEXT_MAIN.b, 0.82f * a1), 1); y += ss * 1.4f; }
    }
    if (detail) { y += 8.0f * u; Text(detail, cx, y, 18.0f * u, C(TEXT_DIM.r, TEXT_DIM.g, TEXT_DIM.b, 0.95f * a2), 1, 0.2f); }
    if (t > 1.5f) {                                             // подсказка появляется, когда ввод уже принимается (1.5 с)
        const float pulse = 0.55f + 0.45f * sinf((t - 1.5f) * 2.4f);
        const char* hint = T("TAP TO CONTINUE", "КОСНИТЕСЬ, ЧТОБЫ ПРОДОЛЖИТЬ");
        Text(hint, cx, H * 0.86f, FitSize(gF.text, hint, 19.0f * u, maxW, 0.2f), C(TEXT_MAIN.r, TEXT_MAIN.g, TEXT_MAIN.b, 0.85f * pulse), 1, 0.2f);
    }
}

} // namespace ui
