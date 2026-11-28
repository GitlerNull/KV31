// Заглушки raylib для офлайн-проверки меню: рисование записывается в список команд (JSON) и затем рисуется на Python (render_ui.py).
#include "raylib.h"
#include "util.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>
bool gRu = true;
Vector3 gOrg = {0, 0, 0};
int gHaptics = 0, gSfx = 0;
void Haptic(int) { ++gHaptics; }
void Sfx(SfxId, float, float) { ++gSfx; }
void Say(const char*, float) {}
static std::string gOut;
void StubBegin() { gOut = "["; }
std::string StubEnd() { if (gOut.size() > 1 && gOut.back() == ',') gOut.pop_back(); gOut += "]"; return gOut; }
static void Emit(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
#include <cstdarg>
static void Emit(const char* fmt, ...) { char buf[1024]; va_list ap; va_start(ap, fmt); vsnprintf(buf, sizeof buf, fmt, ap); va_end(ap); gOut += buf; gOut += ","; }
#define COL(c) (c).r, (c).g, (c).b, (c).a
void DrawRectangle(int x, int y, int w, int h, Color c) { Emit("{\"t\":\"rect\",\"x\":%d,\"y\":%d,\"w\":%d,\"h\":%d,\"c\":[%d,%d,%d,%d]}", x, y, w, h, COL(c)); }
void DrawRectangleGradientV(int x, int y, int w, int h, Color a, Color b) { Emit("{\"t\":\"gv\",\"x\":%d,\"y\":%d,\"w\":%d,\"h\":%d,\"c\":[%d,%d,%d,%d],\"d\":[%d,%d,%d,%d]}", x, y, w, h, COL(a), COL(b)); }
void DrawRectangleGradientH(int x, int y, int w, int h, Color a, Color b) { Emit("{\"t\":\"gh\",\"x\":%d,\"y\":%d,\"w\":%d,\"h\":%d,\"c\":[%d,%d,%d,%d],\"d\":[%d,%d,%d,%d]}", x, y, w, h, COL(a), COL(b)); }
void DrawRectangleRounded(Rectangle r, float k, int, Color c) { Emit("{\"t\":\"rr\",\"x\":%.1f,\"y\":%.1f,\"w\":%.1f,\"h\":%.1f,\"k\":%.3f,\"c\":[%d,%d,%d,%d]}", r.x, r.y, r.width, r.height, k, COL(c)); }
void DrawRectangleRoundedLinesEx(Rectangle r, float k, int, float th, Color c) { Emit("{\"t\":\"rrl\",\"x\":%.1f,\"y\":%.1f,\"w\":%.1f,\"h\":%.1f,\"k\":%.3f,\"th\":%.1f,\"c\":[%d,%d,%d,%d]}", r.x, r.y, r.width, r.height, k, th, COL(c)); }
void DrawRectangleLinesEx(Rectangle r, float th, Color c) { Emit("{\"t\":\"rl\",\"x\":%.1f,\"y\":%.1f,\"w\":%.1f,\"h\":%.1f,\"th\":%.1f,\"c\":[%d,%d,%d,%d]}", r.x, r.y, r.width, r.height, th, COL(c)); }
void DrawLineEx(Vector2 a, Vector2 b, float th, Color c) { Emit("{\"t\":\"line\",\"a\":[%.1f,%.1f],\"b\":[%.1f,%.1f],\"th\":%.1f,\"c\":[%d,%d,%d,%d]}", a.x, a.y, b.x, b.y, th, COL(c)); }
void DrawCircleV(Vector2 p, float r, Color c) { Emit("{\"t\":\"circle\",\"x\":%.1f,\"y\":%.1f,\"r\":%.1f,\"c\":[%d,%d,%d,%d]}", p.x, p.y, r, COL(c)); }
void DrawCircleLines(int x, int y, float r, Color c) { Emit("{\"t\":\"circlel\",\"x\":%d,\"y\":%d,\"r\":%.1f,\"c\":[%d,%d,%d,%d]}", x, y, r, COL(c)); }
void DrawTexturePro(Texture2D, Rectangle, Rectangle d, Vector2, float, Color c) { Emit("{\"t\":\"vignette\",\"x\":%.1f,\"y\":%.1f,\"w\":%.1f,\"h\":%.1f,\"c\":[%d,%d,%d,%d]}", d.x, d.y, d.width, d.height, COL(c)); }
static std::map<unsigned, float> gAdv; static bool gAdvLoaded = false;
static float Adv(unsigned cp) {
    if (!gAdvLoaded) {
        gAdvLoaded = true;
        const char* p = std::getenv("MENU_WIDTHS");
        if (p) if (FILE* f = std::fopen(p, "r")) { unsigned c; float w; while (std::fscanf(f, "%u %f", &c, &w) == 2) gAdv[c] = w; std::fclose(f); }
    }
    auto it = gAdv.find(cp); return it != gAdv.end() ? it->second : 0.58f;
}
static std::vector<unsigned> Decode(const char* s) {
    std::vector<unsigned> v;
    for (const unsigned char* p = (const unsigned char*)s; *p;) {
        if (*p < 0x80) { v.push_back(*p); ++p; } else if ((*p & 0xE0) == 0xC0 && p[1]) { v.push_back(((*p & 0x1F) << 6) | (p[1] & 0x3F)); p += 2; } else ++p;
    }
    return v;
}
Vector2 MeasureTextEx(Font, const char* s, float size, float spacing) {
    const auto cps = Decode(s); float w = 0;
    for (unsigned c : cps) w += Adv(c) * size;
    if (cps.size() > 1) w += spacing * (cps.size() - 1);
    return Vector2{w, size};
}
void DrawTextEx(Font, const char* s, Vector2 p, float size, float spacing, Color c) {
    std::string esc; for (const char* q = s; *q; ++q) { if (*q == '"' || *q == '\\') esc += '\\'; esc += *q; }
    Emit("{\"t\":\"text\",\"x\":%.1f,\"y\":%.1f,\"s\":%.1f,\"sp\":%.2f,\"c\":[%d,%d,%d,%d],\"str\":\"%s\"}", p.x, p.y, size, spacing, COL(c), esc.c_str());
}
int GetRandomValue(int a, int b) { static unsigned s = 12345; s = s * 1664525u + 1013904223u; return a + (int)((s >> 8) % (unsigned)(b - a + 1)); }
