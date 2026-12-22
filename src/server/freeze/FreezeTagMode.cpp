#include "server/freeze/FreezeTagMode.hpp"

#include "al/Library/Controller/InputFunction.h"
#include "al/Library/LiveActor/ActorFlagFunction.h"
#include "al/Library/LiveActor/ActorMovementFunction.h"
#include "al/Library/LiveActor/ActorPoseUtil.h"
#include "al/Library/Math/MathUtil.h"
#include "al/Library/Nerve/NerveUtil.h"

#include "game/Player/PlayerActorHakoniwa.h"
#include "game/Player/PlayerFunction.h"
#include "game/System/GameDataFile.h"
#include "game/System/GameDataFunction.h"
#include "game/System/PlayerHitPointData.h"
#include "game/Util/ActorDimensionKeeper.h"

#include "imgui.h"
#include "packets/TagInf.h"
#include "server/Client.hpp"
#include "server/gamemode/GameModeManager.hpp"

FreezeTagMode::FreezeTagMode(const char* name) : GameModeBase(name) {
    mInfo = GameModeManager::instance()->createModeInfo<FreezeTagInfo>();
    mModeTimer.disableControl();
    mModeTimer.setTimerDirection(false);
}

void FreezeTagMode::init(const GameModeInitInfo& info) {
    GameModeBase::init(info);

    // Nothing that was going on in the previous scene goes on here
    if (mIsEndgameActive)
        mInfo->mIsPlayerRunner = true;
    mIsEndgameActive = false;
    mRecoveryEventFrames = 0;
    mFilterWarmUpFrames = 0;
    mInfo->mIsPlayerFreeze = FreezeState::ALIVE;
    mInfo->mRunnerPlayers.clear();
    mInfo->mChaserPlayers.clear();
    mSpectateCam.init(nullptr);

    mModeLayout = new FreezeTagIcon("FreezeTagIcon", *info.mActorInitInfo->layoutInitInfo);
    mInfo->mPlayerTagScore.setTargetLayout(mModeLayout);

    // Create main player's ice block
    mMainPlayerIceBlock = new FreezePlayerBlock("MainPlayerBlock");
    mMainPlayerIceBlock->init(*info.mActorInitInfo);

    // Create hint arrow
    mHintArrow = new FreezeHintArrow("ChaserHintArrow");
    mHintArrow->init(*info.mActorInitInfo);
}

void FreezeTagMode::begin() {
    GameModeBase::begin();

    mModeLayout->appear();
    mInvulnTime = 0.f;
    mIsScoreEventsValid = true;

    if (mInfo->mIsRound)
        mModeTimer.enableTimer();

    PlayerHitPointData* hit =
        GameDataHolderAccessor(mCurScene)->getGameDataFile()->getPlayerHitPointData();
    hit->mCurrentHealth = 3;

    sendState();

    mCurScene->stageSceneLayout->end();

    // The recomp builds the filter's shader when it is first drawn, which can take half a minute with a black picture.
    // Two frames of it now, and it is ready by the time someone is frozen.
    static bool sIsFilterUsed = false;
    if (!sIsFilterUsed) {
        sIsFilterUsed = true;
        mFilterWarmUpFrames = 2;
        trySetPostProcessingType(FreezePostProcessingType::PPFROZEN);
    }
}

void FreezeTagMode::end() {
    mModeLayout->tryEnd();

    mInvulnTime = 0.f;
    mIsScoreEventsValid = false;

    mCurScene->stageSceneLayout->start();

    if (mFilterWarmUpFrames) {
        mFilterWarmUpFrames = 0;
        trySetPostProcessingType(FreezePostProcessingType::PPDISABLED);
    }

    if (!GameModeManager::instance()->isPaused()) {
        if (mInfo->mIsPlayerFreeze)
            trySetPlayerRunnerState(FreezeState::ALIVE);

        mSpectateCam.end(mCurScene);
        thawIceBlock();
    }

    GameModeBase::end();
}

void FreezeTagMode::thawIceBlock() {
    if (al::isAlive(mMainPlayerIceBlock) && mMainPlayerIceBlock->mIsLocked) {
        mMainPlayerIceBlock->end();
        trySetPostProcessingType(FreezePostProcessingType::PPDISABLED);
    }
}

void FreezeTagMode::updatePuppets(PlayerActorHakoniwa* player) {
    const bool isPlayerDead = PlayerFunction::isPlayerDeadStatus(player);
    const bool isPlayer2D = player->mDimensionKeeper->mIs2D;
    const bool isCheckTouch = mInfo->mIsRound && mInvulnTime >= 3 && mInfo->mIsPlayerRunner && !isPlayerDead;
    const float unfreezeMinTime = al::clamp(3.f + (mInfo->mFreezeCount * 0.5f), 3.f, 7.f);

    PuppetInfo* closest = nullptr;
    float closestDistance = 0.f;
    bool isTouchChaser = false;
    bool isTouchRunner = false;

    mInfo->mRunnerPlayers.clear();
    mInfo->mChaserPlayers.clear();

    for (int i = 0; i < mPuppetHolder->getSize(); i++) {
        PuppetInfo* curInfo = Client::getPuppetInfo(i);
        if (!curInfo || !curInfo->isConnected)
            continue;

        if (curInfo->isFreezeTagRunner)
            mInfo->mRunnerPlayers.pushBack(curInfo);
        else
            mInfo->mChaserPlayers.pushBack(curInfo);

        if (!curInfo->isInSameStage)
            continue;

        const float distance = al::calcDistance(player, curInfo->playerPos);
        const bool isFreeRunner = curInfo->isFreezeTagRunner && !curInfo->isFreezeTagFreeze;

        if (isFreeRunner && (!closest || distance < closestDistance)) {
            closest = curInfo;
            closestDistance = distance;
        }

        if (isPlayer2D == curInfo->is2D) {
            isTouchChaser |= !curInfo->isFreezeTagRunner && distance < 250.f;
            isTouchRunner |= isFreeRunner && distance < 200.f;
        }
    }

    // The arrow points chasers to the closest runner
    mHintArrow->setTarget(mInfo->mIsRound && closest ? &closest->playerPos : nullptr);

    if (!isCheckTouch)
        return;

    if (!mInfo->mIsPlayerFreeze) {
        if (isTouchChaser)
            trySetPlayerRunnerState(FreezeState::FREEZE);
    } else if (isTouchRunner && mInvulnTime >= unfreezeMinTime) {
        trySetPlayerRunnerState(FreezeState::ALIVE);
    }
}

void FreezeTagMode::update() {
    PlayerActorHakoniwa* player = getPlayerActorHakoniwa();
    if (!player)
        return;

    mModeTimer.updateTimer();

    // Check for a decrease in the minute value (how survival time score is awarded)
    if (mInfo->mIsRound && mInfo->mIsPlayerRunner &&
        mInfo->mRoundTimer.mMinutes > mModeTimer.getTime().mMinutes)
        mInfo->mPlayerTagScore.eventScoreSurvivalTime();

    mInfo->mRoundTimer = mModeTimer.getTime();

    if (mModeTimer.isEnabled() && mModeTimer.getTimeCombined() <= 0.f)
        endRound(false);

    mInvulnTime += cStepTime;
    updatePuppets(player);

    // Update recovery event timer
    if (mRecoveryEventFrames > 0) {
        mRecoveryEventFrames--;
        if (mRecoveryEventFrames == 0)
            tryEndRecoveryEvent();
    }

    // Update endgame event
    if (mIsEndgameActive) {
        mEndgameTimer += cStepTime;
        if (mEndgameTimer > 6.f) {
            mInfo->mIsPlayerRunner = true;
            mInvulnTime = 0.f;
            sendState();

            mIsEndgameActive = false;
            tryStartRecoveryEvent(true);
        }
    }

    // Update other players if your score changes
    FreezeTagScore& score = mInfo->mPlayerTagScore;
    if (score.mScore != score.mPrevScore) {
        score.mPrevScore = score.mScore;
        sendState();
    }

    // Main player's ice block state and post processing
    if (mInfo->mIsPlayerFreeze) {
        if (!al::isAlive(mMainPlayerIceBlock)) {
            mMainPlayerIceBlock->appear();
            trySetPostProcessingType(FreezePostProcessingType::PPFROZEN);
        }

        // Lock block onto player
        al::setTrans(mMainPlayerIceBlock, al::getTrans(player));
        al::setQuat(mMainPlayerIceBlock, al::getQuat(player));
    } else {
        thawIceBlock();
    }

    if (mFilterWarmUpFrames && --mFilterWarmUpFrames == 0 && !mInfo->mIsPlayerFreeze)
        trySetPostProcessingType(FreezePostProcessingType::PPDISABLED);

    updateInput();

    // Verify standard hud is hidden
    if (!mCurScene->stageSceneLayout->isEnd())
        mCurScene->stageSceneLayout->end();

    if (mInfo->mIsPlayerFreeze) {
        mSpectateCam.start(mCurScene);
        const char* target = mSpectateCam.update(player, true, mIsEndgameActive);
        mModeLayout->setSpectateString(target ? target : "Spectate");
    } else {
        mSpectateCam.end(mCurScene);
    }
}

void FreezeTagMode::updateInput() {
    const bool isBusy = mInfo->mIsPlayerFreeze || mRecoveryEventFrames != 0 || mIsEndgameActive;

    if (isTriggerUpOnly() && !isBusy && !mInfo->mIsRound) {
        mInfo->mIsPlayerRunner = !mInfo->mIsPlayerRunner;
        mInvulnTime = 0.f;

        sendState();
    }

    if (al::isPadHoldL(-1) && al::isPadTriggerDown(-1) && !isBusy)
        mInfo->mPlayerTagScore.resetScore();

    if (sIsHostMode && al::isPadHoldR(-1)) {
        if (al::isPadTriggerUp(-1) && !mInfo->mIsRound) {
            startRound(sRoundLength);
            Client::sendTagInfPacket(FreezeUpdateType::ROUNDSTART, sRoundLength, 0, 0);
        } else if (al::isPadTriggerDown(-1) && mInfo->mIsRound) {
            endRound(true);
            Client::sendTagInfPacket(FreezeUpdateType::ROUNDCANCEL, 0, 0, 0);
        }
    }
}

void FreezeTagMode::sendUpdate(FreezeUpdateType updateType) {
    Client::sendTagInfPacket(updateType, mInfo->mIsPlayerRunner, mInfo->mIsPlayerFreeze,
                             mInfo->mPlayerTagScore.mScore);
}

void FreezeTagMode::receiveTag(const TagInf& packet, PuppetInfo* info) {
    const u8 type = packet.getUpdateType();

    // Not mIsActive: that is off while the game is paused
    const bool isActive = GameModeManager::instance()->isActive();

    // These are only ever sent on their own: servers send 3 to reset a player's tag state
    if (type == FreezeUpdateType::ROUNDSTART) {
        if (isActive)
            startRound(packet.state);
        return;
    }
    if (type == FreezeUpdateType::ROUNDCANCEL) {
        if (isActive)
            endRound(true);
        return;
    }

    const bool isRunner = packet.state;
    const bool isFreeze = packet.detail;

    if (!info) {
        if (!isActive)
            return;
        if (!isRunner || !isFreeze)
            trySetPlayerRunnerState(FreezeState::ALIVE);
        mInfo->mIsPlayerRunner = isRunner;
        if (isRunner && isFreeze)
            trySetPlayerRunnerState(FreezeState::FREEZE);
        return;
    }

    if (mIsScoreEventsValid)
        tryScoreEvent(isFreeze, info);

    if (type & FreezeUpdateType::FALLOFF)
        info->isFreezeTagFallenOff = true;
    else if (!isFreeze)
        info->isFreezeTagFallenOff = false;

    info->isFreezeTagFreeze = isFreeze;
    info->isFreezeTagRunner = isRunner;
    info->freezeTagScore = packet.value;
}

void FreezeTagMode::debugMenuControls() {
    ImGui::Text("- L + ← | Enable/disable Freeze Tag [FT]\n");
    ImGui::Text("- [FT] ↑ | Switch between runners and chasers\n");
    ImGui::Text("- [FT] L + ↓ | Reset score\n");

    if (sIsHostMode) {
        ImGui::Text("- [FT][Host] R + ↑ | Start round\n");
        ImGui::Text("- [FT][Host] R + ↓ | End round\n");
    }

    ImGui::Text("- [FT][Frozen] ← / → | Spectate another player\n");
}
