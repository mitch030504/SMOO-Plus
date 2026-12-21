#pragma once

#include "sead/container/seadPtrArray.h"

#include "main.hpp"
#include "puppets/PuppetInfo.h"
#include "server/freeze/FreezeTagScore.hpp"
#include "server/gamemode/GameModeInfoBase.hpp"
#include "server/gamemode/GameModeTimer.hpp"

enum FreezeState {  // Runner team player's state
    ALIVE = 0,
    FREEZE = 1
};

struct FreezeTagInfo : GameModeInfoBase {
    FreezeTagInfo() {
        mRunnerPlayers.allocBuffer(MAXPUPINDEX, gHeap);
        mChaserPlayers.allocBuffer(MAXPUPINDEX, gHeap);
    }
    ~FreezeTagInfo() override {
        mRunnerPlayers.freeBuffer();
        mChaserPlayers.freeBuffer();
    }

    bool mIsPlayerRunner = true;
    float mFreezeIconSize = 0.f;
    FreezeState mIsPlayerFreeze = FreezeState::ALIVE;

    bool mIsRound = false;
    int mFreezeCount = 0;
    FreezeTagScore mPlayerTagScore;
    GameTime mRoundTimer;

    sead::PtrArray<PuppetInfo> mRunnerPlayers;
    sead::PtrArray<PuppetInfo> mChaserPlayers;
};