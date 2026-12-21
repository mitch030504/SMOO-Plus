#pragma once

#include "layouts/HideAndSeekIcon.h"
#include "server/gamemode/GameModeBase.hpp"
#include "server/gamemode/GameModeInfoBase.hpp"
#include "server/gamemode/GameModeTimer.hpp"
#include "server/gamemode/SpectateCam.hpp"

struct HideAndSeekInfo : GameModeInfoBase {
    bool mIsPlayerIt = false;
    GameTime mHidingTime;
};

class HideAndSeekMode : public GameModeBase {
public:
    HideAndSeekMode(const char* name);

    void init(const GameModeInitInfo& info) override;

    void begin() override;
    void update() override;
    void end() override;

    void sendState() override;
    void receiveTag(const TagInf& packet, PuppetInfo* info) override;
    bool isNameTagVisible(const PuppetInfo& info) const override { return mInfo->mIsPlayerIt && info.isIt; }
    void setCameraTicket(al::CameraTicket* ticket) override { mSpectateCam.init(ticket); }

    void debugMenuControls() override;

private:
    void setPlayerIt(bool isIt);
    void updateRole();
    void setSpectating(bool isSpectating);
    bool isCaught(PlayerActorBase* playerBase, bool isYukimaru);

    float mInvulnTime = 0.0f;
    bool mIsSpectating = false;
    GameModeTimer mModeTimer;
    HideAndSeekIcon* mModeLayout = nullptr;
    HideAndSeekInfo* mInfo = nullptr;
    SpectateCam mSpectateCam;
};
