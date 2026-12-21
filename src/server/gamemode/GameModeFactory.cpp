#include "server/gamemode/GameModeFactory.hpp"

#include "server/freeze/FreezeTagMode.hpp"
#include "server/hns/HideAndSeekMode.hpp"
#include "server/snh/SardineMode.hpp"

GameModeBase* GameModeFactory::create(GameMode mode) {
    switch (mode) {
    case GameMode::HIDEANDSEEK:
        return new HideAndSeekMode("HideAndSeek");
    case GameMode::SARDINE:
        return new SardineMode("Sardines");
    case GameMode::FREEZETAG:
        return new FreezeTagMode("FreezeTag");
    default:
        return nullptr;
    }
}
