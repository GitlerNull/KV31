// game.cpp - главный цикл (while !WindowShouldClose), рендер мира, туман-шейдер, рассудок, HUD.
// Стены/пол/потолок рисуются квадами через rlgl (только видимые грани) с процедурными текстурами.
// В raylib нет rlEnableFog: туман и свет (лампы + фонарик) считаются в шейдере GLSL ES 1.00.
#include <cstdio>
#include <cstring>
#include <algorithm>
#include <cstdlib>
#include "raylib.h"
#include "raymath.h"
#include "rlgl.h"
#include "game.h"
#include "util.h"
#include "map_gen.h"
#include "player.h"
#include "entities.h"
#include "procgen.h"
#include "level2.h"
#include "menu_ui.h"

Vector3 gOrg = {0, 0, 0};
bool gRu = false;

namespace {
Font gFont;
Font gTitleFont{};                  // крупный шрифт для названия игры (только латиница/цифры), см. LoadUiFont
bool gTitleFontOwned = false;
bool gWonLevel2 = false;           // Level 2 пройден (экран LEVEL COMPLETED); сбрасывается при выходе в меню/новой игре
bool gQuit = false;                // кнопка EXIT в меню
ProcAssets gA;
Texture2D gPortrait{};
Texture2D gWallCaption{};
Shader sh;
int lView, lDir, lFlash, lFlick, lFogD, lFogC, lUnlit, lLampPos, lLampCol, lLampBox;
char gMsg[256]; float gMsgT = 0;
enum State { ST_MENU, ST_LEVEL_SELECT, ST_SETTINGS, ST_PLAY, ST_DEAD, ST_WON } state = ST_MENU;
struct GameSettings {
    int viewChunks = 2;                 // радиус в чанках: 1..3
    bool otherEntities = true;          // все сущности, кроме Физички
    float sensitivity = 0.0035f;        // текущее значение управления по умолчанию
};
GameSettings settings;
bool settingsDirty = false;
static constexpr int SETTINGS_MAGIC = 1263948337;
static constexpr int VIEW_CHUNKS_MIN = 1;
static constexpr int VIEW_CHUNKS_MAX = 3;
static constexpr float SENS_MIN = 0.0010f;
static constexpr float SENS_MAX = 0.0080f;
}

// vertex-цвет: rgb = оттенок, a = запечённая яркость ламп (смешивание отключено на время 3D-прохода)
static const char* VS = R"(#version 100
attribute vec3 vertexPosition; attribute vec2 vertexTexCoord; attribute vec4 vertexColor;
uniform mat4 mvp;
varying vec3 fragPos; varying vec2 fragUV; varying vec4 fragColor;
void main(){ fragPos = vertexPosition; fragUV = vertexTexCoord; fragColor = vertexColor; gl_Position = mvp*vec4(vertexPosition,1.0); }
)";
static const char* FS = R"(#version 100
#ifdef GL_FRAGMENT_PRECISION_HIGH
precision highp float;
#else
precision mediump float;
#endif
varying vec3 fragPos; varying vec2 fragUV; varying vec4 fragColor;
uniform sampler2D texture0;
uniform vec3 viewPos; uniform vec3 camDir; uniform vec3 fogColor;
uniform float flash; uniform float flicker; uniform float fogDensity; uniform float unlit;
// Локальный источник Level 2 (голубая лампа): xyz+радиус, цвет, объём действия (xMin,xMax,zMin,zMax). Радиус 0 = выключен.
uniform vec4 lampPos; uniform vec3 lampCol; uniform vec4 lampBox;
void main(){
    vec4 texel = texture2D(texture0, fragUV);
    if (texel.a < 0.05) discard;
    vec3 tex = texel.rgb * fragColor.rgb;
    float d = length(fragPos - viewPos);
    vec3 dir = (fragPos - viewPos) / max(d, 0.001);
    float cone = smoothstep(0.88, 0.965, dot(dir, camDir));
    float spot = flash * cone * (1.2 / (1.0 + 0.06*d*d));
    vec3 light = vec3(fragColor.a * flicker * 0.95) * vec3(1.0, 0.97, 0.85) + vec3(spot) * vec3(1.0, 0.96, 0.85);
    vec3 extra = vec3(0.0);
    if (lampPos.w > 0.0) {
        float dl = length(fragPos - lampPos.xyz);
        float fall = clamp(1.0 - dl / lampPos.w, 0.0, 1.0); fall *= fall;
        float inBox = step(lampBox.x, fragPos.x) * step(fragPos.x, lampBox.y) * step(lampBox.z, fragPos.z) * step(fragPos.z, lampBox.w);
        extra = lampCol * (fall * inBox);
    }
    vec3 c = (unlit > 0.5) ? tex : tex * (light + extra + 0.02);
    float k = d * fogDensity;
    c = mix(c, fogColor, clamp(1.0 - exp(-k*k), 0.0, 1.0));
    gl_FragColor = vec4(c, texel.a);
}
)";

void Say(const char* m, float s) { snprintf(gMsg, sizeof gMsg, "%s", m); gMsgT = s; }
static float Frand(float a, float b) { return a + (b - a) * (float)GetRandomValue(0, 10000) / 10000.0f; }
static Color Col(int r, int g, int b, float L) { L = L < 0 ? 0 : L > 1 ? 1 : L; return Color{(unsigned char)r, (unsigned char)g, (unsigned char)b, (unsigned char)(L * 255)}; }

// Сначала пробуем assets/font.ttf, затем системный шрифт Android с кириллицей.
static bool LoadUiFont() {
    int n = 0; unsigned char* d = LoadFileData("font.ttf", &n);
    bool raylibData = d != nullptr;
    if (!d || n <= 0) {
        if (d) UnloadFileData(d);
        d = LoadSystemFontData(&n);
        raylibData = false;
    }
    if (!d || n <= 0) { if (d) free(d); return false; }
    int cps[200], c = 0;
    for (int i = 32; i < 127; i++) cps[c++] = i;
    for (int i = 0x410; i <= 0x44F; i++) cps[c++] = i;
    cps[c++] = 0x401; cps[c++] = 0x451;
    gFont = LoadFontFromMemory(".ttf", d, n, 40, cps, c);
    {   // крупный шрифт названия: только ASCII, 160 px - чёткие буквы без растягивания 40-пиксельного атласа
        int tc[96], tn = 0;
        for (int i = 32; i < 127; i++) tc[tn++] = i;
        gTitleFont = LoadFontFromMemory(".ttf", d, n, 160, tc, tn);
        gTitleFontOwned = gTitleFont.texture.id != 0;
        if (gTitleFontOwned) SetTextureFilter(gTitleFont.texture, TEXTURE_FILTER_BILINEAR);
    }
    if (raylibData) UnloadFileData(d); else free(d);
    if (gFont.texture.id == 0) return false;
    SetTextureFilter(gFont.texture, TEXTURE_FILTER_BILINEAR);
    return true;
}
static void Txt(const char* s, float x, float y, float sz, Color c, int align = 0) {
    Font f = gRu ? gFont : GetFontDefault();
    Vector2 m = MeasureTextEx(f, s, sz, sz / 12);
    if (align == 1) x -= m.x / 2; else if (align == 2) x -= m.x;
    DrawTextEx(f, s, Vector2{x, y}, sz, sz / 12, c);
}

static void LoadWallCaption() {
    if (!gRu) {
        TraceLog(LOG_WARNING, "Wall caption skipped: Russian font unavailable");
        return;
    }

    const char* caption = "ФИЗИКУ УЧИЛ?!";
    Image image = GenImageColor(1024, 192, BLANK);

    float fontSize = 128.0f;
    Vector2 size = MeasureTextEx(gFont, caption, fontSize, 2.0f);

    while (size.x > 960.0f && fontSize > 64.0f) {
        fontSize -= 2.0f;
        size = MeasureTextEx(gFont, caption, fontSize, 2.0f);
    }

    Vector2 pos = {
        (1024.0f - size.x) * 0.5f,
        (192.0f - fontSize) * 0.5f
    };

    ImageDrawTextEx(&image, gFont, caption, pos, fontSize, 2.0f, BLACK);
    gWallCaption = LoadTextureFromImage(image);
    UnloadImage(image);

    if (gWallCaption.id == 0)
        TraceLog(LOG_WARNING, "Wall caption texture could not be created");
}

// ---------- 3D ----------
static Vector3 Wv(float x, float y, float z) { return {x - gOrg.x, y, z - gOrg.z}; }   // плавающее начало координат

static void Quad(Vector3 a, Vector3 b, Vector3 c, Vector3 d, float la, float lb, float lc, float ld, Color t, float us, float vs) {
    auto q8 = [](float l) { return (unsigned char)(fminf(1.0f, fmaxf(0.0f, l)) * 255); };
    rlCheckRenderBatchLimit(4);
    rlBegin(RL_QUADS);
    rlColor4ub(t.r, t.g, t.b, q8(la)); rlTexCoord2f(0, vs);  rlVertex3f(a.x, a.y, a.z);
    rlColor4ub(t.r, t.g, t.b, q8(lb)); rlTexCoord2f(us, vs); rlVertex3f(b.x, b.y, b.z);
    rlColor4ub(t.r, t.g, t.b, q8(lc)); rlTexCoord2f(us, 0);  rlVertex3f(c.x, c.y, c.z);
    rlColor4ub(t.r, t.g, t.b, q8(ld)); rlTexCoord2f(0, 0);   rlVertex3f(d.x, d.y, d.z);
    rlEnd();
}


// Отдельный quad с явно заданными UV — для непрерывной мировой раскладки обоев.
static void QuadUV(Vector3 a, Vector3 b, Vector3 c, Vector3 d,
                   float la, float lb, float lc, float ld, Color t,
                   float ua, float va, float ub, float vb,
                   float uc, float vc, float ud, float vd) {
    auto q8 = [](float l) {
        return (unsigned char)(fminf(1.0f, fmaxf(0.0f, l)) * 255);
    };
    rlCheckRenderBatchLimit(4);
    rlBegin(RL_QUADS);
    rlColor4ub(t.r, t.g, t.b, q8(la)); rlTexCoord2f(ua, va); rlVertex3f(a.x, a.y, a.z);
    rlColor4ub(t.r, t.g, t.b, q8(lb)); rlTexCoord2f(ub, vb); rlVertex3f(b.x, b.y, b.z);
    rlColor4ub(t.r, t.g, t.b, q8(lc)); rlTexCoord2f(uc, vc); rlVertex3f(c.x, c.y, c.z);
    rlColor4ub(t.r, t.g, t.b, q8(ld)); rlTexCoord2f(ud, vd); rlVertex3f(d.x, d.y, d.z);
    rlEnd();
}

static int ViewRadiusCells() { return settings.viewChunks * CHUNK; } // один чанк = 16 клеток

static void DrawLevel(const Player& pl, float tanHalfFovX) {
    int pcx = CellOf(pl.pos.x), pcz = CellOf(pl.pos.z), R = ViewRadiusCells();
    Color white = {255, 255, 255, 255};
    int bx0 = FloorDiv(pcx - R, 3), bx1 = FloorDiv(pcx + R, 3), bz0 = FloorDiv(pcz - R, 3), bz1 = FloorDiv(pcz + R, 3);
    const float B = 3 * CELL;
    // Пол: существующая раскладка ковра без изменений.
    rlSetTexture(gA.carpet.id);
    for (int bz = bz0; bz <= bz1; bz++) {
        for (int bx = bx0; bx <= bx1; bx++) {
            float x0 = bx * B, x1 = x0 + B;
            float z0 = bz * B, z1 = z0 + B;
            float tone = 0.975f + 0.025f * Rand01(bx, bz, 91);
            Color carpetTint = {
                (unsigned char)(255.0f * tone),
                (unsigned char)(255.0f * tone),
                (unsigned char)(255.0f * tone), 255
            };
            Quad(Wv(x0, 0.0f, z0), Wv(x1, 0.0f, z0),
                 Wv(x1, 0.0f, z1), Wv(x0, 0.0f, z1),
                 LightAt(x0, z0) * 0.9f, LightAt(x1, z0) * 0.9f,
                 LightAt(x1, z1) * 0.9f, LightAt(x0, z1) * 0.9f,
                 carpetTint, 3, 3);
        }
    }

    // Потолок разбит на фиксированные мировые секции по 3 x 3 м.
    // Освещение каждой вершины определяется её мировыми координатами,
    // поэтому перемещение границ области прорисовки не меняет яркость
    // всего потолка одним скачком.
    const float tileSize = 0.60f;
    const float ceilingY = WALL_H;
    rlSetTexture(gA.ceiling.id);
    const Color ceilingTint = {207, 202, 164, 255};

    for (int bz = bz0; bz <= bz1; ++bz) {
        for (int bx = bx0; bx <= bx1; ++bx) {
            const float x0 = bx * B;
            const float x1 = x0 + B;
            const float z0 = bz * B;
            const float z1 = z0 + B;

            const float u0 = x0 / tileSize;
            const float u1 = x1 / tileSize;
            const float v0 = -z0 / tileSize;
            const float v1 = -z1 / tileSize;

            QuadUV(Wv(x0, ceilingY, z0), Wv(x1, ceilingY, z0),
                   Wv(x1, ceilingY, z1), Wv(x0, ceilingY, z1),
                   LightAt(x0, z0) * 0.8f,
                   LightAt(x1, z0) * 0.8f,
                   LightAt(x1, z1) * 0.8f,
                   LightAt(x0, z1) * 0.8f,
                   ceilingTint,
                   u0, v0, u1, v0,
                   u1, v1, u0, v1);
        }
    }
    rlSetTexture(gA.wall.id);
    Vector3 viewForward = Forward(pl);
    const float horizontalLength = sqrtf(viewForward.x * viewForward.x +
                                         viewForward.z * viewForward.z);
    const float forwardX = viewForward.x / fmaxf(horizontalLength, 0.0001f);
    const float forwardZ = viewForward.z / fmaxf(horizontalLength, 0.0001f);
    const float sideX = -forwardZ;
    const float sideZ = forwardX;
    auto face = [&](float xa, float za, float xb, float zb, float shade) {
        float la = LightAt(xa, za) * shade, lb = LightAt(xb, zb) * shade;
        float ua = (fabsf(xb - xa) >= fabsf(zb - za) ? xa : za) / CELL;
        float ub = (fabsf(xb - xa) >= fabsf(zb - za) ? xb : zb) / CELL;
        // Обои 3:4: один тайл занимает 2 м по ширине и 2,667 м по высоте.
        // Это сохраняет исходные пропорции изображения без растяжения.
        float vb = -WALL_H / (CELL / 0.75f);
        QuadUV(Wv(xa, 0, za), Wv(xb, 0, zb),
               Wv(xb, WALL_H, zb), Wv(xa, WALL_H, za),
               la, lb, lb * 0.9f, la * 0.9f, white,
               ua, 0.0f, ub, 0.0f,
               ub, vb, ua, vb);
    };
    // Объёмный плинтус с фасеточным округлением верхней кромки.
    auto baseboard = [&](float xa, float za, float xb, float zb,
                         float nx, float nz, float shade,
                         bool capStart, bool capEnd) {
        const float profile[][2] = {
            {0.000f, 0.000f}, {0.045f, 0.000f},
            {0.045f, 0.034f}, {0.042f, 0.045f},
            {0.034f, 0.054f}, {0.023f, 0.060f},
            {0.010f, 0.060f}, {0.000f, 0.052f}
        };
        const int count = sizeof(profile) / sizeof(profile[0]);
        const float lightA = LightAt(xa, za) * shade;
        const float lightB = LightAt(xb, zb) * shade;
        const Color material = {112, 101, 83, 255};

        rlSetTexture(0);
        for (int i = 0; i < count - 1; ++i) {
            const float da = profile[i][0], ya = profile[i][1];
            const float db = profile[i + 1][0], yb = profile[i + 1][1];

            Vector3 a = Wv(xa + nx * da, ya, za + nz * da);
            Vector3 b = Wv(xb + nx * da, ya, zb + nz * da);
            Vector3 c = Wv(xb + nx * db, yb, zb + nz * db);
            Vector3 d = Wv(xa + nx * db, yb, za + nz * db);

            Quad(a, b, c, d, lightA, lightB, lightB, lightA,
                 material, 1.0f, 1.0f);
        }

        auto cap = [&](float x, float z, float light) {
            float centerD = 0.0f, centerY = 0.0f;
            for (int i = 0; i < count; ++i) {
                centerD += profile[i][0];
                centerY += profile[i][1];
            }
            centerD /= count;
            centerY /= count;

            Vector3 center = Wv(x + nx * centerD, centerY,
                                z + nz * centerD);

            for (int i = 0; i < count; ++i) {
                int next = (i + 1) % count;
                Vector3 a = Wv(x + nx * profile[i][0],
                               profile[i][1],
                               z + nz * profile[i][0]);
                Vector3 b = Wv(x + nx * profile[next][0],
                               profile[next][1],
                               z + nz * profile[next][0]);
                Quad(center, a, b, b, light, light, light, light,
                     material, 1.0f, 1.0f);
            }
        };

        if (capStart) cap(xa, za, lightA);
        if (capEnd) cap(xb, zb, lightB);

        rlSetTexture(gA.wall.id);
    };

    const float wallCullMargin = 8.0f;
    for (int cz = pcz - R; cz <= pcz + R; cz++) {
        for (int cx = pcx - R; cx <= pcx + R; cx++) {
            const float centerX = (cx + 0.5f) * CELL;
            const float centerZ = (cz + 0.5f) * CELL;
            const float dx = centerX - pl.pos.x;
            const float dz = centerZ - pl.pos.z;
            const float forwardDist = dx * forwardX + dz * forwardZ;
            const float sideDist = fabsf(dx * sideX + dz * sideZ);

            if (forwardDist < -wallCullMargin ||
                sideDist > fmaxf(0.0f, forwardDist) * tanHalfFovX + wallCullMargin) {
                continue;
            }

            if (!IsSolid(cx, cz)) continue;
            float x0 = cx * CELL, x1 = x0 + CELL, z0 = cz * CELL, z1 = z0 + CELL;

        if (!IsSolid(cx, cz - 1)) {
            face(x0, z0, x1, z0, 1.0f);
            baseboard(x0, z0, x1, z0, 0.0f, -1.0f, 1.0f, !IsSolid(cx - 1, cz), !IsSolid(cx + 1, cz));
        }
        if (!IsSolid(cx, cz + 1)) {
            face(x0, z1, x1, z1, 1.0f);
            baseboard(x0, z1, x1, z1, 0.0f, 1.0f, 1.0f, !IsSolid(cx - 1, cz), !IsSolid(cx + 1, cz));
        }
        if (!IsSolid(cx - 1, cz)) {
            face(x0, z0, x0, z1, 0.85f);
            baseboard(x0, z0, x0, z1, -1.0f, 0.0f, 0.85f, !IsSolid(cx, cz - 1), !IsSolid(cx, cz + 1));
        }
        if (!IsSolid(cx + 1, cz)) {
            face(x1, z0, x1, z1, 0.85f);
            baseboard(x1, z0, x1, z1, 1.0f, 0.0f, 0.85f, !IsSolid(cx, cz - 1), !IsSolid(cx, cz + 1));
        }
        }
    }
    // Портрет Физички: внешняя западная сторона стены тайника,
    // обращённая к стартовой комнате. Дверной проём остаётся свободным.
    if (gPortrait.id > 0 && IsSolid(4, 1)) {
        const float px = 4 * CELL - 0.015f;
        const float z0 = 1 * CELL + 0.20f;
        const float z1 = 2 * CELL - 0.20f;
        const float y0 = 0.45f;
        const float y1 = 2.48f;
        rlSetTexture(gPortrait.id);
        Quad(
            Wv(px, y0, z0), Wv(px, y0, z1),
            Wv(px, y1, z1), Wv(px, y1, z0),
            1.0f, 1.0f, 1.0f, 1.0f, white, 1, 1
        );

        // Чёрная надпись находится на той же стене, немного
        // ближе к камере, чтобы поверхности не конфликтовали.
        if (gWallCaption.id > 0) {
            const float tx = px - 0.012f;
            rlSetTexture(gWallCaption.id);
            rlEnableColorBlend();
            Quad(
                Wv(tx, 2.58f, z0), Wv(tx, 2.58f, z1),
                Wv(tx, 2.88f, z1), Wv(tx, 2.88f, z0),
                1.0f, 1.0f, 1.0f, 1.0f, white, 1, 1
            );
            rlDisableColorBlend();
        }
    }
    rlSetTexture(0);
}

static void DrawItems(const Player& pl, float t, bool glow) {
    const int R = ViewRadiusCells();
    const int cellX = CellOf(pl.pos.x), cellZ = CellOf(pl.pos.z);
    const int minX = FloorDiv(cellX - R, CHUNK);
    const int maxX = FloorDiv(cellX + R, CHUNK);
    const int minZ = FloorDiv(cellZ - R, CHUNK);
    const int maxZ = FloorDiv(cellZ + R, CHUNK);
    const float maxDistance = (float)R * CELL * 1.4142f;
    for (int cz = minZ; cz <= maxZ; ++cz) for (int cx = minX; cx <= maxX; ++cx)
        for (Item& it : GetChunk(cx, cz).items) {
            if (it.taken || it.cx < cellX - R || it.cx > cellX + R || it.cz < cellZ - R || it.cz > cellZ + R) continue;
            float x = (it.cx + 0.5f) * CELL, z = (it.cz + 0.5f) * CELL;
            float dx = x - pl.pos.x, dz = z - pl.pos.z;
            if (dx * dx + dz * dz > maxDistance * maxDistance) continue;
            float L = LightAt(x, z);
            Vector3 p = Wv(x, 0.35f + 0.05f * sinf(t * 2 + it.cx), z);
            if (!glow) {
                if (it.type == IT_WATER) DrawCylinder({p.x, p.y - 0.15f, p.z}, 0.07f, 0.07f, 0.3f, 8, Col(170, 215, 245, L));
                else if (it.type == IT_BATTERY) DrawCube(p, 0.1f, 0.2f, 0.1f, Col(60, 200, 70, L));
                else {
                    DrawCube(p, 0.3f, 0.15f, 0.22f, Col(240, 240, 240, L));
                    DrawCube(p, 0.2f, 0.155f, 0.06f, Col(220, 30, 30, L));
                    DrawCube(p, 0.06f, 0.155f, 0.2f, Col(220, 30, 30, L));
                }
            } else {   // маячок над предметом, чтобы его можно было найти в темноте
                Color g = it.type == IT_WATER ? Col(120, 190, 255, 1) : it.type == IT_BATTERY ? Col(80, 255, 100, 1) : Col(255, 90, 90, 1);
                DrawCube({p.x, p.y + 0.35f, p.z}, 0.05f, 0.05f, 0.05f, g);
            }
        }
}

static void DrawLevel2Items(const Player& pl, float t, bool glow) {
    const int R=ViewRadiusCells();
    const int cellX=CellOf(pl.pos.x), cellZ=CellOf(pl.pos.z);
    const float maxD=(float)R*CELL*1.4142f;
    for(const Item& it:Level2GetItems()) {
        if(it.taken || abs(it.cx-cellX)>R || abs(it.cz-cellZ)>R) continue;
        const float x=(it.cx+0.5f)*CELL, z=(it.cz+0.5f)*CELL;
        if(hypotf(x-pl.pos.x,z-pl.pos.z)>maxD) continue;
        const float floorY=Level2FloorAt(x,z);
        Vector3 p=Wv(x,floorY+0.34f+0.045f*sinf(t*2.0f+it.cx),z);
        const float L=LightAt(x,z);
        if(!glow) {
            if(it.type==IT_WATER) DrawCylinder({p.x,p.y-0.14f,p.z},0.075f,0.075f,0.28f,10,Col(155,207,242,L));
            else if(it.type==IT_BATTERY) DrawCube(p,0.11f,0.20f,0.11f,Col(70,205,95,L));
            else {
                DrawCube(p,0.29f,0.14f,0.21f,Col(235,235,228,L));
                DrawCube(p,0.20f,0.15f,0.055f,Col(210,40,42,L));
                DrawCube(p,0.055f,0.15f,0.19f,Col(210,40,42,L));
            }
        } else {
            Color c=it.type==IT_WATER?Col(120,190,255,1.0f):it.type==IT_BATTERY?Col(90,255,120,1.0f):Col(255,100,100,1.0f);
            DrawCube({p.x,p.y+0.34f,p.z},0.055f,0.055f,0.055f,c);
        }
    }
}

static void DrawExit(const Player& pl, bool glow) {
    const int R = ViewRadiusCells();
    const int cellX = CellOf(pl.pos.x), cellZ = CellOf(pl.pos.z);
    const int minX = FloorDiv(cellX - R, CHUNK);
    const int maxX = FloorDiv(cellX + R, CHUNK);
    const int minZ = FloorDiv(cellZ - R, CHUNK);
    const int maxZ = FloorDiv(cellZ + R, CHUNK);
    const float maxDistance = (float)R * CELL * 1.4142f;
    for (int cz = minZ; cz <= maxZ; ++cz) for (int cx = minX; cx <= maxX; ++cx) {
        Chunk& c = GetChunk(cx, cz);
        if (!c.hasExit || c.exitX < cellX - R || c.exitX > cellX + R || c.exitZ < cellZ - R || c.exitZ > cellZ + R) continue;
        float x = (c.exitX + 0.5f) * CELL, z = (c.exitZ + 0.5f) * CELL;
        float dx = x - pl.pos.x, dz = z - pl.pos.z;
        if (dx * dx + dz * dz > maxDistance * maxDistance) continue;
        if (!glow) DrawCube(Wv(x, 0.01f, z), 1.3f, 0.02f, 1.3f, Col(40, 46, 40, LightAt(x, z)));   // сам люк
        else {
            Color g = Col(40, 255, 120, 1);
            DrawCube(Wv(x, 0.03f, z - 0.7f), 1.5f, 0.03f, 0.08f, g); DrawCube(Wv(x, 0.03f, z + 0.7f), 1.5f, 0.03f, 0.08f, g);
            DrawCube(Wv(x - 0.7f, 0.03f, z), 0.08f, 0.03f, 1.5f, g); DrawCube(Wv(x + 0.7f, 0.03f, z), 0.08f, 0.03f, 1.5f, g);
            for (int sx = -1; sx <= 1; sx += 2) for (int sz = -1; sz <= 1; sz += 2) DrawCube(Wv(x + 0.7f * sx, 1.3f, z + 0.7f * sz), 0.08f, 2.6f, 0.08f, g);
            DrawCube(Wv(x, 2.7f, z), 0.9f, 0.3f, 0.05f, g);
        }
    }
}

static void DrawLamps(const Player& pl, float flick) {
    const int R = ViewRadiusCells();
    const int rx0 = FloorDiv(CellOf(pl.pos.x) - R, 4);
    const int rx1 = FloorDiv(CellOf(pl.pos.x) + R, 4);
    const int rz0 = FloorDiv(CellOf(pl.pos.z) - R, 4);
    const int rz1 = FloorDiv(CellOf(pl.pos.z) + R, 4);
    rlSetTexture(0);

    // Горизонтальный сектор камеры: невидимые лампы не отправляются в GPU.
    const Vector3 forward = Forward(pl);
    const float horizontalLength = sqrtf(forward.x * forward.x + forward.z * forward.z);
    const bool useFrustum = horizontalLength > 0.05f;
    const float forwardX = useFrustum ? forward.x / horizontalLength : 0.0f;
    const float forwardZ = useFrustum ? forward.z / horizontalLength : 1.0f;
    const float sideX = -forwardZ;
    const float sideZ = forwardX;
    const float aspect = (float)GetScreenWidth() /
                         fmaxf((float)GetScreenHeight(), 1.0f);
    // Консервативный запас соответствует максимальному вертикальному FOV игры.
    const float tanHalfFovX = 0.90f * aspect * 1.15f;
    const float cullMargin = 3.0f;

    auto panel = [&](float cx, float cz, float y,
                     float halfX, float halfZ, Color color) {
        Quad(Wv(cx - halfX, y, cz - halfZ), Wv(cx + halfX, y, cz - halfZ),
             Wv(cx + halfX, y, cz + halfZ), Wv(cx - halfX, y, cz + halfZ),
             1.0f, 1.0f, 1.0f, 1.0f, color, 1.0f, 1.0f);
    };

    for (int rz = rz0; rz <= rz1; ++rz) {
        for (int rx = rx0; rx <= rx1; ++rx) {
            const float lv = LampLevel(rx, rz);
            if (lv <= 0.01f) continue;

            const float cx = (rx * 4 + 2.5f) * CELL;
            const float cz = (rz * 4 + 2.5f) * CELL;
            if (useFrustum) {
                const float dx = cx - pl.pos.x;
                const float dz = cz - pl.pos.z;
                const float forwardDist = dx * forwardX + dz * forwardZ;
                const float sideDist = fabsf(dx * sideX + dz * sideZ);
                if (forwardDist < -cullMargin ||
                    sideDist > fmaxf(0.0f, forwardDist) * tanHalfFovX + cullMargin)
                    continue;
            }

            const float k = fminf(1.0f, lv * flick);
            const float y = WALL_H - 0.084f;
            const Color trim = {
                (unsigned char)(76.0f * lv),
                (unsigned char)(73.0f * lv),
                (unsigned char)(62.0f * lv), 255
            };
            const Color diffuser = {
                (unsigned char)(155.0f * k),
                (unsigned char)(151.0f * k),
                (unsigned char)(128.0f * k), 255
            };
            const Color tube = {
                (unsigned char)(255.0f * k),
                (unsigned char)(249.0f * k),
                (unsigned char)(224.0f * k), 255
            };

            // Вместо 7 объёмных коробок: одна рамка, рассеиватель и две трубки.
            // Слои разнесены по Y, чтобы не бороться за одинаковую глубину.
            panel(cx, cz, y,          0.70f, 0.39f, trim);
            panel(cx, cz, y - 0.010f, 0.59f, 0.285f, diffuser);
            panel(cx, cz - 0.145f, y - 0.020f, 0.51f, 0.025f, tube);
            panel(cx, cz + 0.145f, y - 0.020f, 0.51f, 0.025f, tube);
        }
    }
}

static float Flicker(float t, float insane) {
    // Постоянная яркость: убраны синусоидальные колебания и случайные перебои.
    (void)t;
    (void)insane;
    return 1.0f;
}

static void RenderWorld(const Player& pl, float t, float insane, bool entitiesOn, bool otherEntitiesEnabled) {
    // Level 2 мал (128 x 88 м): плавающее начало не нужно, а статический кэш геометрии хранится в мировых координатах.
    if (Level2IsActive()) gOrg = {0, 0, 0};
    else gOrg = {floorf(pl.pos.x / CELL) * CELL, 0, floorf(pl.pos.z / CELL) * CELL};
    Vector3 eye = EyePos(pl), f = Forward(pl);
    Camera3D cam{};
    // Камера не получает случайных координат каждый кадр: это исключает
    // постоянную микродрожь, которая меняла расстояние до фрагментов и туман.
    cam.position = Wv(eye.x, eye.y, eye.z);
    cam.target = {cam.position.x + f.x, cam.position.y + f.y, cam.position.z + f.z};
    cam.up = {0, 1, 0}; cam.fovy = 75.0f; cam.projection = CAMERA_PERSPECTIVE;

    float flick = Flicker(t, insane);
    float flash = (pl.flash && pl.battery > 0) ? ((pl.battery < 15 && Rand01((int)(t * 14), 3, 98) < 0.35f) ? 0.2f : 1.0f) : 0.0f;
    const float viewMeters = (float)ViewRadiusCells() * CELL;
    // Цвет тумана — глобальная константа. Он не зависит от освещённости
    // клетки под игроком, иначе весь мир меняет оттенок при перемещении.
    float fogD = (Level2IsActive() ? 1.28f : 1.15f) / (viewMeters * 1.4142f), unlit = 0.0f;
    const Vector3 fogC = Level2IsActive() ? Vector3{0.105f, 0.135f, 0.16f}
                                          : Vector3{0.25f, 0.225f, 0.12f};
    SetShaderValue(sh, lView, &cam.position, SHADER_UNIFORM_VEC3);
    SetShaderValue(sh, lDir, &f, SHADER_UNIFORM_VEC3);
    SetShaderValue(sh, lFogC, &fogC, SHADER_UNIFORM_VEC3);
    SetShaderValue(sh, lFlash, &flash, SHADER_UNIFORM_FLOAT);
    SetShaderValue(sh, lFlick, &flick, SHADER_UNIFORM_FLOAT);
    SetShaderValue(sh, lFogD, &fogD, SHADER_UNIFORM_FLOAT);
    SetShaderValue(sh, lUnlit, &unlit, SHADER_UNIFORM_FLOAT);
    {   // локальная голубая лампа скрытого прохода; вне Level 2 радиус = 0, и шейдер ведёт себя как раньше
        float lp[4], lc[3], lb[4];
        Level2GetLocalLight(lp, lc, lb);
        SetShaderValue(sh, lLampPos, lp, SHADER_UNIFORM_VEC4);
        SetShaderValue(sh, lLampCol, lc, SHADER_UNIFORM_VEC3);
        SetShaderValue(sh, lLampBox, lb, SHADER_UNIFORM_VEC4);
    }

    float farClip = fmaxf(70.0f, viewMeters * 1.7f);
    rlSetClipPlanes(0.08, farClip);                   // дальняя плоскость следует за радиусом прорисовки
    BeginMode3D(cam);
    rlDisableColorBlend(); rlDisableBackfaceCulling();
    BeginShaderMode(sh);                            // проход 1: освещаемая геометрия
    const float aspect = (float)GetScreenWidth() /
                         (float)fmaxf(GetScreenHeight(), 1);
    const float tanHalfFovX =
        tanf(cam.fovy * DEG2RAD * 0.5f) * aspect * 1.15f;
    if (Level2IsActive()) {
        Level2Draw(pl, t, viewMeters);
        DrawLevel2Items(pl,t,false);
    } else {
        DrawLevel(pl, tanHalfFovX); DrawExit(pl, false); DrawItems(pl, t, false);
    }
    if (entitiesOn) EntitiesDraw(pl, false, sh, otherEntitiesEnabled);
    EndShaderMode();
    unlit = 1.0f; SetShaderValue(sh, lUnlit, &unlit, SHADER_UNIFORM_FLOAT);
    BeginShaderMode(sh);                            // проход 2: самосветящиеся (лампы, глаза, маячки)
    if (!Level2IsActive()) {
        DrawLamps(pl, flick); DrawExit(pl, true); DrawItems(pl, t, true);
    } else {
        DrawLevel2Items(pl,t,true);
    }
    if (entitiesOn) EntitiesDraw(pl, true, sh, otherEntitiesEnabled);
    EndShaderMode();
    unlit = 0.0f; SetShaderValue(sh, lUnlit, &unlit, SHADER_UNIFORM_FLOAT);
    if (Level2IsActive()) Level2DrawModels();
    rlEnableBackfaceCulling();
    EndMode3D();
    rlEnableColorBlend();
}

// ---------- HUD ----------
static void Bar(float x, float y, float w, float h, float v, Color c, const char* label, float fs) {
    DrawRectangle((int)x, (int)y, (int)w, (int)h, Fade(BLACK, 0.55f));
    DrawRectangle((int)x, (int)y, (int)(w * Clamp(v, 0, 1)), (int)h, c);
    DrawRectangleLines((int)x, (int)y, (int)w, (int)h, Fade(WHITE, 0.5f));
    Txt(label, x + w + fs * 0.4f, y + (h - fs) / 2, fs, Fade(WHITE, 0.9f));
}

static void DrawHud(const Player& pl, const TouchState& t, int W, int H, bool hasExit, Vector2 exitPos) {
    float fs = H * 0.04f, bw = W * 0.18f, bh = H * 0.032f, x = W * 0.03f, y = H * 0.04f;
    Bar(x, y, bw, bh, pl.health / 100, Col(210, 40, 40, 1), T("HEALTH", "ЗДОРОВЬЕ"), fs);
    Bar(x, y + bh * 1.6f, bw, bh, pl.sanity / 100, Col(80, 170, 255, 1), T("SANITY", "РАССУДОК"), fs);
    Bar(x, y + bh * 3.2f, bw, bh, pl.battery / 100, Col(240, 210, 60, 1), T("BATTERY", "БАТАРЕЯ"), fs);
    Bar(x, y + bh * 4.8f, bw, bh, pl.stamina / 100, Col(120, 220, 120, 1), T("STAMINA", "СИЛЫ"), fs);

    char buf[64];                                   // сигнал M.E.G. - направление и расстояние до люка
    if (Level2IsActive()) {
        Txt(T("LEVEL 2  /  INDUSTRIAL COMPLEX", "УРОВЕНЬ 2  /  ТЕХНИЧЕСКИЙ КОМПЛЕКС"),
            W * 0.5f, H * 0.025f, fs * 0.72f, Fade(Color{155,205,235,255},0.92f), 1);
        Txt(T("OBJECTIVE: FIND THE EXIT", "ЦЕЛЬ: НАЙТИ ВЫХОД"),
            W * 0.5f, H * 0.067f, fs * 0.58f, Fade(WHITE,0.78f), 1);
        if (Level2IsDark(pl.pos.x,pl.pos.z))
            Txt(T("DARK SECTOR  /  MOVEMENT DETECTED", "ТЁМНЫЙ СЕКТОР  /  ОБНАРУЖЕНО ДВИЖЕНИЕ"),
                W * 0.5f, H * 0.105f, fs * 0.56f, Fade(Color{255,105,92,255},0.95f), 1);
    } else if (hasExit) {
        float dx = exitPos.x - pl.pos.x, dz = exitPos.y - pl.pos.z, rel = pl.yaw - atan2f(dx, dz);
        snprintf(buf, sizeof buf, "%s %d m", T("M.E.G. SIGNAL", "СИГНАЛ M.E.G."), (int)(hypotf(dx, dz) / 5) * 5);
        Txt(buf, W / 2.0f, H * 0.03f, fs, Fade(Col(120, 255, 160, 1), 0.9f), 1);
        DrawPoly(Vector2{W / 2.0f, H * 0.03f + fs * 2.4f}, 3, fs * 0.9f, -90.0f + rel * RAD2DEG, Fade(Col(120, 255, 160, 1), 0.8f));
    } else if (!Level2IsActive()) {
        Txt(T("M.E.G. SIGNAL: NONE", "СИГНАЛ M.E.G.: НЕТ"), W / 2.0f, H * 0.03f, fs, Fade(GRAY, 0.8f), 1);
    }

    if (t.joy) {                                    // виртуальный джойстик
        float R = H * 0.15f;
        DrawCircleV(t.joyO, R, Fade(WHITE, 0.10f)); DrawCircleLines((int)t.joyO.x, (int)t.joyO.y, R, Fade(WHITE, 0.4f));
        DrawCircleV(t.joyP, R * 0.4f, Fade(WHITE, 0.35f));
    } else DrawCircleLines((int)(W * 0.14f), (int)(H * 0.72f), H * 0.15f, Fade(WHITE, 0.18f));

    const char* names[6] = {T("RUN", "БЕГ"), T("LIGHT", "СВЕТ"), T("WATER", "ВОДА"), T("MED", "АПТЕЧКА"), T("THROW", "БРОСОК"), (pl.crouching ? T("STAND", "ВСТАТЬ") : T("CROUCH", "ПРИСЕСТЬ"))};
    for (int i = 0; i < 6; i++) {
        float r; Vector2 c = ButtonCenter(i, W, H, &r);
        bool on = (i == 0 && t.sprint) || (i == 1 && pl.flash) || (i == 5 && pl.crouching);
        DrawCircleV(c, r, Fade(on ? Col(255, 230, 120, 1) : WHITE, on ? 0.55f : 0.16f));
        DrawCircleLines((int)c.x, (int)c.y, r, Fade(WHITE, 0.55f));
        Txt(names[i], c.x, c.y - fs * 0.55f, fs * 0.8f, WHITE, 1);
        if (i >= 2 && i <= 4) { int count = i == 2 ? pl.water : i == 3 ? pl.meds : pl.emptyBottles; snprintf(buf, sizeof buf, "x%d", count); Txt(buf, c.x, c.y + fs * 0.25f, fs * 0.8f, Fade(WHITE, 0.9f), 1); }
    }
    if (gMsgT > 0) {
        Font msgFont = gRu ? gFont : GetFontDefault();
        float msgSize = fs;
        float maxWidth = W * 0.94f;
        float textWidth = MeasureTextEx(msgFont, gMsg, msgSize, msgSize / 12.0f).x;

        if (textWidth > maxWidth && textWidth > 0.0f)
            msgSize *= maxWidth / textWidth;

        Txt(gMsg, W / 2.0f, H * 0.86f, msgSize,
            Fade(Col(255, 245, 190, 1), fminf(1.0f, gMsgT)), 1);
    }
}

static void Overlay(int W, int H, float insane, float hurt) {
    float a = Clamp(0.25f + insane * 0.75f, 0, 1);
    DrawTexturePro(gA.vignette, Rectangle{0, 0, 256, 256}, Rectangle{0, 0, (float)W, (float)H}, Vector2{0, 0}, 0, Fade(WHITE, a));
    if (hurt > 0) DrawRectangle(0, 0, W, H, Fade(RED, hurt * 0.35f));
}

static void LoadSettings() {
    if (LoadSettingValue(0) != SETTINGS_MAGIC) return;
    settings.viewChunks = Clamp(LoadSettingValue(1), VIEW_CHUNKS_MIN, VIEW_CHUNKS_MAX);
    settings.otherEntities = LoadSettingValue(2) != 0;
    float sens = LoadSettingValue(3) / 1000000.0f;
    settings.sensitivity = Clamp(sens, SENS_MIN, SENS_MAX);
}

static void SaveSettings() {
    SaveSettingValue(0, SETTINGS_MAGIC);
    SaveSettingValue(1, settings.viewChunks);
    SaveSettingValue(2, settings.otherEntities ? 1 : 0);
    SaveSettingValue(3, (int)lroundf(settings.sensitivity * 1000000.0f));
    settingsDirty = false;
}

static void NewGame(Player& pl) {
    gWonLevel2 = false;
    EntitiesSetHoundRage(false);
    Level2SetActive(false);
    Level2Reset();
    MapReset((uint32_t)GetRandomValue(1, 1 << 30));
    PlayerInit(pl); EntitiesReset(); gMsgT = 0;
}

static void NewLevel2(Player& pl) {
    gWonLevel2 = false;
    EntitiesSetHoundRage(false);
    Level2Reset();
    Level2SetActive(true);
    PlayerInit(pl);
    pl.pos = {9.0f, 0.0f, 42.0f};
    pl.yaw = PI * 0.5f;
    pl.water = 1;
    EntitiesReset();
    gMsgT = 0;
    Say(T("LEVEL 2. Keep to the lit service route.","УРОВЕНЬ 2. Держитесь освещённого служебного коридора."),5.0f);
}

// Возврат в меню: безопасная фоновая сцена Level 0 без ИИ (в меню сущности не обновляются и не рисуются), Level 2 выгружается.
static void EnterMenu(Player& pl) {
    NewGame(pl);
    pl.pitch = 0.0f;
}

static const char* RADIO_EN[] = {
    "M.E.G. radio: Level 0. Find a floor hatch - our signal tracks it.",
    "M.E.G.: Hounds hear you run. Walk, and hold eye contact.",
    "B.N.T.G.: Almond Water is currency and medicine. Ration it.",
    "M.E.G.: Smilers hate light. Never stare into the dark.",
    "M.E.G.: That wanderer might not be human. Keep your distance.",
    "B.N.T.G.: Batteries trade 2 for 1 at Trader's Keep. Not here, sadly."};
static const char* RADIO_RU[] = {
    "Радио M.E.G.: Уровень 0. Ищите люк в полу - наш сигнал его пеленгует.",
    "M.E.G.: Гончие слышат бег. Идите шагом и держите зрительный контакт.",
    "B.N.T.G.: Миндальная вода - и валюта, и лекарство. Экономьте.",
    "M.E.G.: Улыбающиеся боятся света. Не смотрите во тьму.",
    "M.E.G.: Тот скиталец может быть не человеком. Держите дистанцию.",
    "B.N.T.G.: Батарейки меняем 2 к 1 в Trader's Keep. Но не здесь."};

void GameRun() {
    gRu = LoadUiFont();
    ui::Init(ui::Fonts{gRu ? gFont : GetFontDefault(), (gRu && gTitleFontOwned) ? gTitleFont : (gRu ? gFont : GetFontDefault()), gRu});
    LoadWallCaption();
    gA = ProcInit();
    Level2Load();
    SetTextureWrap(gA.ceiling, TEXTURE_WRAP_REPEAT);
    gPortrait = LoadTexture("kv31_wall_portrait.jpg");
    if (gPortrait.id == 0) {
        TraceLog(LOG_WARNING, "Portrait texture could not be loaded");
    }
    sh = LoadShaderFromMemory(VS, FS);
    lView = GetShaderLocation(sh, "viewPos"); lDir = GetShaderLocation(sh, "camDir"); lFlash = GetShaderLocation(sh, "flash");
    lFlick = GetShaderLocation(sh, "flicker"); lFogD = GetShaderLocation(sh, "fogDensity"); lFogC = GetShaderLocation(sh, "fogColor");
    lUnlit = GetShaderLocation(sh, "unlit");
    lLampPos = GetShaderLocation(sh, "lampPos"); lLampCol = GetShaderLocation(sh, "lampCol"); lLampBox = GetShaderLocation(sh, "lampBox");
    SetTargetFPS(60);

    Player pl; NewGame(pl);
    LoadSettings();
    float time = 0, stateT = 0, radioT = 3, phantomT = 12, scanT = 0;
    int radioIdx = 0; bool hasExit = false; Vector2 exitPos = {0, 0}; const char* endMsg = "";
    float menuYaw0 = pl.yaw, winTime = 0.0f;

    while (!WindowShouldClose() && !gQuit) {
        float dt = fminf(GetFrameTime(), 0.05f); time += dt;
        int W = GetScreenWidth(), H = GetScreenHeight();
        TouchState t = ReadTouch(W, H);
        float insane = Clamp(1.0f - pl.sanity / 40.0f, 0, 1);
        if (gMsgT > 0) gMsgT -= dt;

        if (state == ST_PLAY) {
            PlayerUpdate(pl, t, dt, settings.sensitivity);
            MapUpdate(pl.pos.x, pl.pos.z, settings.viewChunks + 1);
            float Lp = LightAt(pl.pos.x, pl.pos.z);

            if (Item* it = Level2IsActive() ? Level2ItemNear(pl.pos.x,pl.pos.z,0.9f)
                                             : ItemNear(pl.pos.x,pl.pos.z,0.9f)) {
                if (it->type == IT_WATER)   { pl.water++; Say(T("Almond Water +1 (restores sanity)", "Миндальная вода +1 (восстанавливает рассудок)")); }
                if (it->type == IT_BATTERY) { pl.battery = fminf(100, pl.battery + 50); Say(T("Battery: flashlight +50%", "Батарейка: фонарик +50%")); }
                if (it->type == IT_MEDKIT)  { pl.meds++; Say(T("Medkit +1 (M.E.G. cache)", "Аптечка +1 (тайник M.E.G.)")); }
                if(Level2IsActive()) Level2TakeItem(it); else TakeItem(it);
                Sfx(SFX_PICK);
            }
            if (t.tDrink && pl.water > 0) {                                 // Миндальная вода: +35 рассудка
                pl.water--; pl.emptyBottles++; pl.sanity = fminf(100, pl.sanity + 35); Sfx(SFX_DRINK, 0.8f);
                Say(T("Almond Water: you feel clearer.", "Миндальная вода: мысли проясняются."));
            }
            if (t.tThrow) {
                const bool doorHandled=Level2IsActive() && Level2Interact(pl);
                if(!doorHandled && pl.emptyBottles>0) EntitiesThrowBottle(pl);
            }
            if (t.tMed && pl.meds > 0 && pl.health < 100) { pl.meds--; pl.health = fminf(100, pl.health + 40); Sfx(SFX_PICK); }

            // рассудок: падает от блуждания и тьмы (фонарик замедляет падение), при 0 начинается безумие
            float rate = -0.10f - fminf(0.25f, pl.lost / 1500.0f);
            if (Lp < 0.25f) rate -= (pl.flash && pl.battery > 0) ? 0.30f : 1.3f;
            pl.lost += dt; pl.sanity = Clamp(pl.sanity + rate * dt, 0, 100);
            if (pl.sanity <= 0) pl.health -= 3.0f * dt;
            pl.hurt = fmaxf(0, pl.hurt - dt * 1.5f);

            EntitiesUpdate(pl, dt, insane, settings.otherEntities);
            if (Level2Update(pl, dt) && !gWonLevel2) {
                // Игрок открыл настоящий выход и прошёл через него: уровень завершён. Level2Update сообщает об этом ровно один раз;
                // gWonLevel2 и смена состояния исключают повторную обработку. Игровая логика с этого кадра не выполняется.
                gWonLevel2 = true; state = ST_WON; stateT = 0.0f; winTime = pl.lost;
                pl.flash = false; hasExit = false; gMsgT = 0.0f; radioT = 100000.0f;
                Haptic(250);
            }
            if (pl.sanity < 25 && !Level2IsActive()) {                  // фантомные звуки Level 0
                phantomT -= dt;
                if (phantomT <= 0) { phantomT = Frand(8, 18); Sfx(SFX_HOUND, 0.35f, Frand(0, 1)); }
            }

            scanT -= dt;
            if (scanT <= 0) {
                scanT = 0.5f;
                hasExit = !Level2IsActive() && NearestExit(pl.pos.x, pl.pos.z, &exitPos);
            }
            int cx = CellOf(pl.pos.x), cz = CellOf(pl.pos.z);               // люк Level 0
            if (!Level2IsActive() && IsExitCell(cx, cz) && hypotf((cx + 0.5f) * CELL - pl.pos.x, (cz + 0.5f) * CELL - pl.pos.z) < 1.0f) {
                if (pl.exitT == 0) Say(T("The hatch is open... hold still.", "Люк открывается... не двигайтесь."));
                pl.exitT += dt;
                if (pl.exitT > 1.2f) { state = ST_WON; stateT = 0; Haptic(200); }
            } else pl.exitT = 0;

            radioT -= dt;
            if (radioT <= 0) { radioT = Frand(55, 80); Say(T(RADIO_EN[radioIdx % 6], RADIO_RU[radioIdx % 6]), 5.0f); radioIdx++; }

            if (pl.health <= 0) {
                state = ST_DEAD; stateT = 0; Haptic(500);
                endMsg = pl.sanity <= 0 ? T("YOU LOST YOUR MIND", "ВЫ ПОТЕРЯЛИ РАССУДОК") : T("YOU DIED", "ВЫ ПОГИБЛИ");
            }
        } else if (state == ST_MENU || state == ST_LEVEL_SELECT || state == ST_SETTINGS) {
            // фон меню: медленное покачивание камеры (мир без ИИ); сам интерфейс - модуль menu_ui
            pl.yaw = menuYaw0 + 0.30f * sinf(time * 0.07f);
            pl.pitch = -0.01f + 0.012f * sinf(time * 0.11f);
            const ui::Screen scr = state == ST_MENU ? ui::Screen::Menu : state == ST_LEVEL_SELECT ? ui::Screen::Levels : ui::Screen::Settings;
            ui::Settings us{settings.viewChunks, settings.otherEntities, settings.sensitivity};
            const ui::Result r = ui::Update(scr, ui::Frame{W, H, t.pointerDown, t.pointerPos, dt, time}, us, true);
            if (r.settingsChanged) {
                settings.viewChunks = (int)Clamp((float)us.viewChunks, (float)VIEW_CHUNKS_MIN, (float)VIEW_CHUNKS_MAX);
                settings.otherEntities = us.otherEntities;
                settings.sensitivity = Clamp(us.sensitivity, SENS_MIN, SENS_MAX);
                settingsDirty = true;
            }
            if (r.settingsReleased && settingsDirty) SaveSettings();
            switch (r.action) {
                case ui::Action::NewGame:      NewGame(pl); radioT = 3; radioIdx = 0; state = ST_PLAY; break;
                case ui::Action::OpenLevels:   state = ST_LEVEL_SELECT; break;
                case ui::Action::OpenSettings: state = ST_SETTINGS; break;
                case ui::Action::PlayLevel0:   NewGame(pl); radioT = 3; radioIdx = 0; state = ST_PLAY; break;
                case ui::Action::PlayLevel2:   NewLevel2(pl); radioT = 100000.0f; radioIdx = 0; state = ST_PLAY; break;
                case ui::Action::Back:         if (settingsDirty) SaveSettings(); state = ST_MENU; break;
                case ui::Action::Exit:         if (settingsDirty) SaveSettings(); gQuit = true; break;
                default: break;
            }
        } else {                                                            // DEAD / WON
            stateT += dt;
            if (stateT > 1.5f && t.anyNew) { EnterMenu(pl); menuYaw0 = pl.yaw; state = ST_MENU; }
        }

        float lampVol = state == ST_PLAY ? 0.30f + 0.25f * insane : 0.25f;
        ProcMusicUpdate(lampVol, 1.0f - 0.25f * insane);

        BeginDrawing();
        ClearBackground(BLACK);
        RenderWorld(pl, time, insane, state == ST_PLAY, settings.otherEntities);
        Overlay(W, H, state == ST_PLAY ? insane : 0.0f, state == ST_PLAY ? pl.hurt : 0.0f);
        const ui::Frame uf{W, H, t.pointerDown, t.pointerPos, dt, time};
        if (state == ST_PLAY) DrawHud(pl, t, W, H, hasExit, exitPos);
        else if (state == ST_MENU || state == ST_LEVEL_SELECT || state == ST_SETTINGS) {
            const ui::Screen scr = state == ST_MENU ? ui::Screen::Menu : state == ST_LEVEL_SELECT ? ui::Screen::Levels : ui::Screen::Settings;
            ui::DrawBackdrop(uf, gA.vignette);
            ui::DrawScreen(scr, uf, ui::Settings{settings.viewChunks, settings.otherEntities, settings.sensitivity}, true);
        } else if (gWonLevel2) {
            char tbuf[48]; const int secs = (int)winTime;
            snprintf(tbuf, sizeof tbuf, "%s  %02d:%02d", T("TIME", "ВРЕМЯ"), secs / 60, secs % 60);
            ui::DrawEnd(ui::EndKind::Completed, T("LEVEL 2  /  TECHNICAL COMPLEX", "УРОВЕНЬ 2  /  ТЕХНИЧЕСКИЙ КОМПЛЕКС"), T("LEVEL COMPLETED", "УРОВЕНЬ ПРОЙДЕН"),
                        T("The door closes behind you. Something is still listening.", "Дверь закрывается за спиной. Что-то всё ещё слушает."), tbuf, stateT, uf, gA.vignette);
        } else if (state == ST_DEAD) {
            ui::DrawEnd(ui::EndKind::Died, nullptr, endMsg, nullptr, nullptr, stateT, uf, gA.vignette);
        } else {
            ui::DrawEnd(ui::EndKind::Escaped, nullptr, T("YOU ESCAPED TO LEVEL 1", "ВЫ СБЕЖАЛИ НА УРОВЕНЬ 1"),
                        T("Habitable Zone - M.E.G. outpost ahead.", "Обитаемая зона - впереди аванпост M.E.G."), nullptr, stateT, uf, gA.vignette);
        }
        EndDrawing();
    }
    if (settingsDirty) SaveSettings();
    EntitiesUnload();
    if (gPortrait.id > 0) UnloadTexture(gPortrait);
    if (gWallCaption.id > 0) UnloadTexture(gWallCaption);
    UnloadShader(sh);
    ProcFree(gA);
    Level2Unload();
    if (gRu) { UnloadFont(gFont); if (gTitleFontOwned) UnloadFont(gTitleFont); }
}
