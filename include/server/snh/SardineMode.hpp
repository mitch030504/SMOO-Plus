#pragma once

#include "layouts/SardineIcon.h"
#include "server/gamemode/GameModeBase.hpp"
#include "server/gamemode/GameModeInfoBase.hpp"
#include "server/gamemode/GameModeTimer.hpp"

struct SardineInfo : GameModeInfoBase {
    bool mIsIt = false;
    GameTime mHidingTime;
};

class SardineMode : public GameModeBase {
public:
    SardineMode(const char* name);

    void init(const GameModeInitInfo& info) override;

    void begin() override;
    void update() override;
    void end() override;

    void sendState() override;
    void receiveTag(const TagInf& packet, PuppetInfo* info) override;
    bool isNameTagVisible(const PuppetInfo& info) const override { return mInfo->mIsIt && info.isIt; }

    void debugMenuControls() override;

    // Set in the mod menu
    static inline bool sIsTether = false;
    static inline bool sIsTetherSnap = false;

private:
    void setPlayerIt(bool isIt);
    void updateRole();

    GameModeTimer mModeTimer;
    SardineIcon* mModeLayout = nullptr;
    SardineInfo* mInfo = nullptr;

    static constexpr float cPullDistanceMax = 2250.f;
    static constexpr float cPullDistanceMin = 1000.f;
    static constexpr float cPullPowerRate = 75.f;
};
