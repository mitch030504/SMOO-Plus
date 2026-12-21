#pragma once

#include "server/gamemode/GameMode.h"

class GameModeBase;

namespace GameModeFactory {
constexpr const char16_t* cModeNames[] = {u"Hide and Seek", u"Sardines", u"Freeze Tag"};
constexpr s32 cModeCount = sizeof(cModeNames) / sizeof(cModeNames[0]);

GameModeBase* create(GameMode mode);
}  // namespace GameModeFactory
