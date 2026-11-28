// menu_ui.h - главное меню, выбор уровня, настройки и экраны завершения (LEVEL COMPLETED / смерть / люк Level 0).
// Модуль только рисует и обрабатывает касания: состояние игры (ST_MENU/ST_LEVEL_SELECT/ST_SETTINGS/...) остаётся в game.cpp,
// настройки хранит game.cpp (сюда передаётся копия). Сцена за меню - обычный рендер мира без ИИ (см. game.cpp).
#pragma once
#include "raylib.h"

namespace ui {

enum class Screen { Menu, Levels, Settings };
enum class Action { None, NewGame, OpenLevels, OpenSettings, Back, PlayLevel0, PlayLevel2, Exit };

// Диапазоны настроек (те же, что используются в игре).
constexpr int   CHUNKS_MIN = 1, CHUNKS_MAX = 3;
constexpr float SENS_MIN = 0.0010f, SENS_MAX = 0.0080f, SENS_DEFAULT = 0.0035f;

struct Settings { int viewChunks; bool otherEntities; float sensitivity; };
struct Fonts { Font text; Font title; bool ru; };
// Один кадр ввода/времени. down/pos - первый активный палец (pointerDown/pointerPos из TouchState).
struct Frame { int W, H; bool down; Vector2 pos; float dt; float time; };

struct Result {
    Action action = Action::None;
    bool settingsChanged = false;     // значение настройки изменилось в этом кадре
    bool settingsReleased = false;    // палец отпущен после перетаскивания ползунка: пора сохранять
};

void Init(const Fonts& fonts);
void ResetScreen(Screen s);                              // запуск вступительной анимации экрана
Result Update(Screen s, const Frame& f, Settings& st, bool canExit);
void DrawBackdrop(const Frame& f, Texture2D vignette);   // затемнение, туман, пылинки, виньетка поверх 3D-сцены
void DrawScreen(Screen s, const Frame& f, const Settings& st, bool canExit);

enum class EndKind { Completed, Died, Escaped };
// Экран итога. title/subtitle/kicker/detail могут быть nullptr. t - секунды с момента показа (для анимации и подсказки «коснитесь»).
void DrawEnd(EndKind kind, const char* kicker, const char* title, const char* subtitle, const char* detail, float t, const Frame& f, Texture2D vignette);

// ---- раскладка (вынесена для офлайн-проверок на разных разрешениях) ----
struct MenuLayout { float u; bool landscape; Rectangle titleArea; Rectangle btn[4]; Rectangle version; };
struct LevelsLayout { float u; Rectangle header; Rectangle card[2]; Rectangle play[2]; Rectangle back; };
struct SettingsLayout { float u; Rectangle panel, view, viewTrack, entities, toggle, sens, sensTrack, note, back; };
MenuLayout LayoutMenu(int W, int H, bool canExit);
LevelsLayout LayoutLevels(int W, int H);
SettingsLayout LayoutSettings(int W, int H);

} // namespace ui
