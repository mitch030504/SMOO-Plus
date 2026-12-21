#pragma once

#include "al/Library/Camera/CameraTicket.h"

#include "game/Player/PlayerActorBase.h"
#include "game/Scene/StageScene.h"

#include "puppets/PuppetInfo.h"

// Camera that follows another player in the same stage, chosen with the D-pad.
class SpectateCam {
public:
    void init(al::CameraTicket* ticket);
    bool isActive() const { return mTicket && mTicket->mIsActiveCamera; }
    void start(StageScene* scene);
    void end(StageScene* scene);

    // isLocked: look at ourselves. Returns the name of who is being watched, nullptr for ourselves.
    const char* update(PlayerActorBase* player, bool isRunnersOnly = false, bool isLocked = false);

private:
    al::CameraTicket* mTicket = nullptr;
    int mIndex = -1;  // of the PuppetInfo, -1: ourselves
};
