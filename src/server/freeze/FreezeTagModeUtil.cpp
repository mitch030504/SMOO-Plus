#include "Player/PlayerActorBase.h"
#include "server/freeze/FreezeTagMode.hpp"

bool FreezeTagMode::isAllRunnerFrozen(PuppetInfo* changingPuppet) {
    if (mInfo->mRunnerPlayers.size() < 2 - mInfo->mIsPlayerRunner)
        return false;  // Verify there is at least two runners (including yourself), otherwise
                       // disable this functionality

    if (mInfo->mIsPlayerRunner && !mInfo->mIsPlayerFreeze)
        return false;  // If you are a runner but aren't frozen then skip

    for (int i = 0; i < mInfo->mRunnerPlayers.size(); i++) {
        PuppetInfo* inf = mInfo->mRunnerPlayers.at(i);
        if (changingPuppet == inf)
            continue;  // If the puppet getting updated is the one currently being checked, skip
                       // this one

        if (!inf->isFreezeTagFreeze)
            return false;  // Found a non-frozen player on the runner team, cancel
    }

    return true;  // All runners are frozen!
}

PlayerActorHakoniwa* FreezeTagMode::getPlayerActorHakoniwa() {
    PlayerActorBase* playerBase = (PlayerActorBase*)rs::getPlayerActor(mCurScene);
    // No player info: the bound bowl racer
    if (!playerBase || !playerBase->getPlayerInfo())
        return nullptr;

    return (PlayerActorHakoniwa*)playerBase;
}