#!/bin/sh
# Грубая проверка синтаксиса правок в game.cpp/player.cpp/map_gen.cpp/menu_ui.cpp/level2*.cpp против ЗАГЛУШКИ raylib (stub/).
# Это не настоящая компиляция: сигнатуры raylib здесь воспроизведены по памяти; entities.cpp проверяется частично (код загрузки моделей не покрыт).
cd "$(dirname "$0")/../../app/src/main/cpp" || exit 1
for f in game.cpp player.cpp map_gen.cpp menu_ui.cpp level2.cpp level2_geom.cpp; do
  printf '%s: ' "$f"; g++ -std=c++17 -Wall -Wextra -fsyntax-only -I../../../../tools/game_syntax/stub -I. "$f" 2>&1 | grep -c "error\|warning" ; done
