#include "al/Library/LiveActor/ActorMovementFunction.h"
#include "al/Library/LiveActor/ActorPoseUtil.h"
#include "al/Library/Play/Layout/WipeHolder.h"
#include "al/Library/Scene/SceneUtil.h"

#include "al/Library/Math/MathUtil.h"

#include "game/Player/HackCap.h"
#include "game/Player/PlayerActorBase.h"
#include "game/Player/PlayerAnimator.h"
#include "game/Player/PlayerHackKeeper.h"
#include "game/Player/PlayerRecoverySafetyPoint.h"
#include "game/Util/ObjUtil.h"

#include "puppets/PuppetInfo.h"
#include "server/freeze/FreezeTagMode.hpp"
#include "server/gamemode/GameModeManager.hpp"

/*
    ROUND START AND END FUNCTIONS
*/

void FreezeTagMode::startRound(int roundMinutes) {
    mInfo->mIsRound = true;
    mInfo->mFreezeCount = 0;

    mModeTimer.enableTimer();

    // One second less than asked, to not instantly set off the score event
    roundMinutes = al::clamp(roundMinutes, 1, 60);
    mModeTimer.setTime(0.f, 59, roundMinutes - 1, 0);
    mInfo->mRoundTimer = mModeTimer.getTime();
}

void FreezeTagMode::endRound(bool isAbort) {
    mInfo->mIsRound = false;
    mInfo->mFreezeCount = 0;

    mModeTimer.disableTimer();

    if (!mIsEndgameActive) {
        if (!mInfo->mIsPlayerRunner) {
            mInfo->mIsPlayerRunner = true;
            sendState();
            return;
        }

        if (!isAbort)
            mInfo->mPlayerTagScore.eventScoreRunnerWin();

        if (mInfo->mIsPlayerFreeze)
            trySetPlayerRunnerState(FreezeState::ALIVE);
    }
}

/*
    SET THE RUNNER PLAYER'S FROZEN/ALIVE STATE
*/

bool FreezeTagMode::trySetPlayerRunnerState(FreezeState newState) {
    PlayerActorHakoniwa* player = getPlayerActorHakoniwa();
    if (!player)
        return false;

    if (mInfo->mIsPlayerFreeze == newState || !mInfo->mIsPlayerRunner)
        return false;

    HackCap* hackCap = player->mHackCap;

    mInvulnTime = 0.f;

    if (newState == FreezeState::ALIVE) {
        mInfo->mIsPlayerFreeze = FreezeState::ALIVE;
        player->endDemoPuppetable();
    } else {
        if (!mInfo->mIsRound)
            return false;

        mInfo->mIsPlayerFreeze = FreezeState::FREEZE;
        if (player->getPlayerHackKeeper()->mHackActor)
            player->getPlayerHackKeeper()->cancelHackArea();

        player->startDemoPuppetable();
        player->mAnimator->endSubAnim();
        player->mAnimator->startAnim("DeadIce");

        hackCap->forcePutOn();

        mInfo->mFreezeCount++;

        if (isAllRunnerFrozen(nullptr))
            tryStartEndgameEvent();
    }

    sendState();

    return true;
}

/*
    UPDATE PLAYER SCORES
    FUNCTION CALLED FROM client.cpp ON RECEIVING FREEZE TAG PACKETS
*/

void FreezeTagMode::tryScoreEvent(bool isFreeze, PuppetInfo* sourcePuppet) {
    if (!mCurScene || !sourcePuppet || !GameModeManager::instance()->isModeAndActive(GameMode::FREEZETAG))
        return;

    if (!mCurScene->mIsAlive)
        return;

    // Get the distance of the incoming player
    PlayerActorBase* playerBase = (PlayerActorBase*)rs::getPlayerActor(mCurScene);
    if (!playerBase)
        return;

    float puppetDistance = al::calcDistance(playerBase, sourcePuppet->playerPos);
    bool isInRange = puppetDistance < 600.f;  // Only apply this score event if player is less than this many units away

    if (isInRange) {
        // Check for unfreeze score event
        if ((mInfo->mIsPlayerRunner && !mInfo->mIsPlayerFreeze) && (sourcePuppet->isFreezeTagFreeze && !isFreeze)) {
            // Verify that the target puppet wasn't frozen via falling off the map
            if (!sourcePuppet->isFreezeTagFallenOff)
                mInfo->mPlayerTagScore.eventScoreUnfreeze();
        }

        // Check for freeze score event
        if ((!mInfo->mIsPlayerRunner) && (!sourcePuppet->isFreezeTagFreeze && isFreeze)) {
            mInfo->mPlayerTagScore.eventScoreFreeze();
        }
    }

    // Checks if every runner is frozen, starts endgame sequence if so
    if (mInfo->mIsRound && !sourcePuppet->isFreezeTagFreeze && isFreeze && isAllRunnerFrozen(sourcePuppet)) {
        tryStartEndgameEvent();
    }
}

/*
    HANDLE PLAYER RECOVERY
    Player recovery is started by entering a death area or an endgame (wipeout)
*/

bool FreezeTagMode::tryStartRecoveryEvent(bool isEndgame) {
    PlayerActorHakoniwa* player = getPlayerActorHakoniwa();
    if (!player)
        return false;

    if (mRecoveryEventFrames > 0 || !mWipeHolder)
        return false;  // Something isn't applicable here, return fail

    mRecoveryEventFrames = (mRecoveryEventLength / 2) * (isEndgame + 1);
    mWipeHolder->startClose("FadeBlack", (mRecoveryEventLength / 4) * (isEndgame + 1));

    if (!isEndgame) {
        mRecoverySafetyPoint = player->mRecoverySafetyPoint->getSafetyPoint();
        if (mInfo->mIsPlayerRunner && mInfo->mIsRound)
            sendUpdate(FreezeUpdateType::FALLOFF);
    } else {
        mRecoverySafetyPoint = sead::Vector3f::zero;
    }


    return true;
}

bool FreezeTagMode::tryEndRecoveryEvent() {
    if (!mWipeHolder)
        return false;  // Recovery event is already started, return fail

    mWipeHolder->startOpen(mRecoveryEventLength / 2);

    PlayerActorHakoniwa* player = getPlayerActorHakoniwa();
    if (!player)
        return false;

    // Set the player to frozen if they are a runner AND they had a valid recovery point
    if (mInfo->mIsPlayerRunner && mRecoverySafetyPoint != sead::Vector3f::zero && mInfo->mIsRound) {
        trySetPlayerRunnerState(FreezeState::FREEZE);
        warpToRecoveryPoint(player);
    } else {
        trySetPlayerRunnerState(FreezeState::ALIVE);
        trySetPostProcessingType(FreezePostProcessingType::PPDISABLED);
    }

    // If player is a chaser with a valid recovery point, teleport (and disable collisions)
    if (!mInfo->mIsPlayerRunner || !mInfo->mIsRound) {
        player->startDemoPuppetable();
        if (mRecoverySafetyPoint != sead::Vector3f::zero)
            warpToRecoveryPoint(player);

        trySetPostProcessingType(FreezePostProcessingType::PPDISABLED);
    }

    // If player is being made alive, force end demo puppet state
    if (!mInfo->mIsPlayerFreeze)
        player->endDemoPuppetable();

    if (!mIsEndgameActive)
        mModeLayout->hideEndgameScreen();

    return true;
}

void FreezeTagMode::warpToRecoveryPoint(al::LiveActor* actor) {
    if (mInfo->mChaserPlayers.size() == 0 || !mInfo->mIsPlayerRunner || !mInfo->mIsRound) {
        al::setTrans(actor, mRecoverySafetyPoint);
        return;
    }

    PuppetInfo* inf = mInfo->mChaserPlayers.at(al::getRandom(mInfo->mChaserPlayers.size()));
    if (!inf->isInSameStage || !inf->isConnected) {
        al::setTrans(actor, mRecoverySafetyPoint);
        return;
    }

    al::setTrans(actor, inf->playerPos);
}

/*
    START AN ENDGAME EVENT (wipeout)
*/

void FreezeTagMode::tryStartEndgameEvent() {
    mIsEndgameActive = true;
    mEndgameTimer = 0.f;
    mModeLayout->showEndgameScreen();

    PlayerActorHakoniwa* player = getPlayerActorHakoniwa();
    if (!player)
        return;

    if (player->getPlayerHackKeeper()->mHackActor)
        player->getPlayerHackKeeper()->cancelHackArea();

    player->startDemoPuppetable();
    rs::faceToCamera(player);
    player->mAnimator->endSubAnim();
    if (mInfo->mIsPlayerRunner) {
        player->mAnimator->startAnim("RaceResultLose");
        trySetPostProcessingType(FreezePostProcessingType::PPENDGAMELOSE);
    } else {
        player->mAnimator->startAnim("RaceResultWin");
        trySetPostProcessingType(FreezePostProcessingType::PPENDGAMEWIN);
        mInfo->mPlayerTagScore.eventScoreWipeout();
    }

    endRound(false);
}

/*
    SET THE POST PROCESSING STYLE IN THE GAMEMODE
*/

bool FreezeTagMode::trySetPostProcessingType(FreezePostProcessingType type) {
    u8 ppIdx = type;
    if (!mCurScene)
        return false;

    u32 curIdx = al::getPostProcessingFilterPresetId(mCurScene);

    if (ppIdx == curIdx)
        return false;

    if (type == FreezePostProcessingType::PPDISABLED) {
        while (curIdx != ppIdx) {
            al::incrementPostProcessingFilterPreset(mCurScene);
            curIdx = (curIdx + 1) % 18;
        }

        al::invalidatePostProcessingFilter(mCurScene);
        return true;  // Disabled current post processing mode
    }

    while (curIdx != ppIdx) {
        al::incrementPostProcessingFilterPreset(mCurScene);
        curIdx = (curIdx + 1) % 18;
    }

    al::validatePostProcessingFilter(mCurScene);


    return true;  // Set post processing mode to on at desired index
}