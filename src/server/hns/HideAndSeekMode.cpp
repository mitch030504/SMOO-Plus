#include "server/hns/HideAndSeekMode.hpp"

#include "al/Library/Controller/InputFunction.h"
#include "al/Library/LiveActor/ActorMovementFunction.h"
#include "al/Library/LiveActor/ActorPoseUtil.h"

#include "game/Player/PlayerActorBase.h"
#include "game/Player/PlayerActorHakoniwa.h"
#include "game/Player/PlayerAnimator.h"
#include "game/Player/PlayerFunction.h"
#include "game/System/GameDataFunction.h"
#include "game/Util/ActorDimensionKeeper.h"
#include "game/Util/ObjUtil.h"

#include "imgui.h"
#include "packets/TagInf.h"
#include "server/Client.hpp"
#include "server/gamemode/GameModeManager.hpp"

HideAndSeekMode::HideAndSeekMode(const char* name) : GameModeBase(name) {
    mInfo = GameModeManager::instance()->createModeInfo<HideAndSeekInfo>();
}

void HideAndSeekMode::init(const GameModeInitInfo& info) {
    GameModeBase::init(info);

    mIsSpectating = false;
    mSpectateCam.init(nullptr);

    mModeLayout = new HideAndSeekIcon("HideAndSeekIcon", *info.mActorInitInfo->layoutInitInfo);
    mModeLayout->setCurScene(mCurScene);
}

void HideAndSeekMode::begin() {
    GameModeBase::begin();

    mModeLayout->appear();
    updateRole();
}

void HideAndSeekMode::end() {
    setSpectating(false);
    mModeLayout->tryEnd();
    mModeTimer.disableTimer();

    GameModeBase::end();
}

void HideAndSeekMode::updateRole() {
    mInvulnTime = 0.0f;

    if (mInfo->mIsPlayerIt) {
        mModeTimer.disableTimer();
        mModeLayout->showSeeking();
    } else {
        mModeTimer.enableTimer();
        mModeLayout->showHiding();
    }
}

void HideAndSeekMode::setPlayerIt(bool isIt) {
    if (mInfo->mIsPlayerIt == isIt)
        return;

    mInfo->mIsPlayerIt = isIt;
    if (mIsActive)
        updateRole();
}

void HideAndSeekMode::setSpectating(bool isSpectating) {
    mIsSpectating = isSpectating;
    if (isSpectating)
        mSpectateCam.start(mCurScene);
    else
        mSpectateCam.end(mCurScene);
}

bool HideAndSeekMode::isCaught(PlayerActorBase* playerBase, bool isYukimaru) {
    if (isYukimaru)
        return false;

    auto* player = (PlayerActorHakoniwa*)playerBase;

    for (int i = 0; i < mPuppetHolder->getSize(); i++) {
        PuppetInfo* seeker = Client::getPuppetInfo(i);
        if (!seeker || !seeker->isConnected || !seeker->isInSameStage || !seeker->isIt)
            continue;

        // Dying while a seeker is in the stage counts as caught
        if (PlayerFunction::isPlayerDeadStatus(playerBase))
            return true;

        if (al::calcDistance(playerBase, seeker->playerPos) < 200.f &&
            player->mDimensionKeeper->mIs2D == seeker->is2D) {
            GameDataFunction::killPlayer(GameDataHolderWriter(this));
            playerBase->startDemoPuppetable();
            al::setVelocityZero(playerBase);
            rs::faceToCamera(playerBase);
            player->mAnimator->endSubAnim();
            player->mAnimator->startAnimDead();
            return true;
        }
    }

    return false;
}

void HideAndSeekMode::update() {
    auto* playerBase = (PlayerActorBase*)rs::getPlayerActor(mCurScene);
    if (!playerBase)
        return;

    // if PlayerInfo is a nullptr, that means we're dealing with the bound bowl racer
    const bool isYukimaru = !playerBase->getPlayerInfo();

    if (al::isPadHoldR(-1) && al::isPadTriggerUp(-1))
        setSpectating(!mIsSpectating);

    if (mIsSpectating)
        mSpectateCam.update(playerBase);

    if (mInfo->mIsPlayerIt) {
        if (!mIsSpectating)
            mModeTimer.timerControl();
    } else {
        if (mInvulnTime < 5) {
            mInvulnTime += cStepTime;
        } else if (isCaught(playerBase, isYukimaru)) {
            setSpectating(false);
            setPlayerIt(true);
            sendState();
        }

        if (!mIsSpectating)
            mModeTimer.updateTimer();
    }

    if (isTriggerUpOnly()) {
        setPlayerIt(!mInfo->mIsPlayerIt);
        sendState();
    }

    mInfo->mHidingTime = mModeTimer.getTime();
}

void HideAndSeekMode::sendState() {
    const GameTime time = mModeTimer.getTime();
    Client::sendTagInfPacket(TagUpdateType::STATE | TagUpdateType::TIME, mInfo->mIsPlayerIt, time.mSeconds,
                             time.mMinutes + time.mHours * 60);
}

void HideAndSeekMode::receiveTag(const TagInf& packet, PuppetInfo* info) {
    if (packet.getUpdateType() & TagUpdateType::STATE) {
        if (info)
            info->isIt = packet.state;
        else
            setPlayerIt(packet.state);
    }

    if (packet.getUpdateType() & TagUpdateType::TIME) {
        if (info) {
            info->seconds = packet.detail;
            info->minutes = packet.value;
        } else {
            mModeTimer.setTime(0.f, packet.detail % 60, packet.value % 60, packet.value / 60);
            mInfo->mHidingTime = mModeTimer.getTime();
        }
    }
}

void HideAndSeekMode::debugMenuControls() {
    ImGui::Text("- L + ← | Enable/disable Hide & Seek [H&S]\n");
    ImGui::Text("- [H&S] ↑ | Switch between hider and seeker\n");
    ImGui::Text("- [H&S] R + ↑ | Toggle Spectator Mode [Spectator]\n");
    ImGui::Text("- [H&S] ← / → | Change hiding time\n");
    ImGui::Text("- [H&S] L + ↓ | Reset hiding time\n");
    ImGui::Text("- [H&S][Spectator] ← / → | Switch target\n");
}
