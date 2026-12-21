#include "server/snh/SardineMode.hpp"

#include "al/Library/Controller/InputFunction.h"
#include "al/Library/LiveActor/ActorMovementFunction.h"
#include "al/Library/LiveActor/ActorPoseUtil.h"
#include "al/Library/Math/MathUtil.h"

#include "game/Player/PlayerActorBase.h"
#include "game/Player/PlayerActorHakoniwa.h"
#include "game/Player/PlayerFunction.h"
#include "game/Util/ActorDimensionKeeper.h"
#include "game/Util/ObjUtil.h"

#include "imgui.h"
#include "packets/TagInf.h"
#include "server/Client.hpp"
#include "server/gamemode/GameModeManager.hpp"

SardineMode::SardineMode(const char* name) : GameModeBase(name) {
    mInfo = GameModeManager::instance()->createModeInfo<SardineInfo>();
}

void SardineMode::init(const GameModeInitInfo& info) {
    GameModeBase::init(info);

    mModeLayout = new SardineIcon("SardineIcon", *info.mActorInitInfo->layoutInitInfo);
    mModeLayout->setCurScene(mCurScene);
}

void SardineMode::begin() {
    GameModeBase::begin();

    mModeLayout->appear();
    updateRole();
}

void SardineMode::end() {
    mModeLayout->tryEnd();
    mModeTimer.disableTimer();

    GameModeBase::end();
}

void SardineMode::updateRole() {
    if (mInfo->mIsIt) {
        mModeTimer.enableTimer();
        mModeLayout->showPack();
    } else {
        mModeTimer.disableTimer();
        mModeLayout->showSolo();
    }
}

void SardineMode::setPlayerIt(bool isIt) {
    if (mInfo->mIsIt == isIt)
        return;

    mInfo->mIsIt = isIt;
    if (mIsActive)
        updateRole();
}

void SardineMode::update() {
    auto* playerBase = (PlayerActorBase*)rs::getPlayerActor(mCurScene);
    if (!playerBase)
        return;

    // if PlayerInfo is a nullptr, that means we're dealing with the bound bowl racer
    const bool isYukimaru = !playerBase->getPlayerInfo();
    const bool isDead = !isYukimaru && PlayerFunction::isPlayerDeadStatus(playerBase);

    PuppetInfo* farthest = nullptr;
    float farDistance = -1.f;
    bool isAnyIt = false;

    for (int i = 0; i < mPuppetHolder->getSize(); i++) {
        PuppetInfo* curInfo = Client::getPuppetInfo(i);
        if (!curInfo || !curInfo->isConnected || !curInfo->isIt)
            continue;

        isAnyIt = true;
        if (!curInfo->isInSameStage)
            continue;

        const float distance = al::calcDistance(playerBase, curInfo->playerPos);
        if (distance > farDistance) {
            farDistance = distance;
            farthest = curInfo;
        }

        if (!mInfo->mIsIt && !isYukimaru && !isDead && distance < 300.f &&
            ((PlayerActorHakoniwa*)playerBase)->mDimensionKeeper->mIs2D == curInfo->is2D) {
            setPlayerIt(true);
            sendState();
        }
    }

    mModeTimer.updateTimer();

    // Tin detaching
    if (mInfo->mIsIt && (isDead || (sIsTether && sIsTetherSnap && farDistance > cPullDistanceMax))) {
        setPlayerIt(false);
        sendState();
    }

    // Player pulling
    if (mInfo->mIsIt && sIsTether && farthest && farDistance >= cPullDistanceMin) {
        sead::Vector3f* playerPos = al::getTransPtr(playerBase);
        sead::Vector3f direction = farthest->playerPos - *playerPos;
        al::normalize(&direction);

        playerPos->add(direction * ((farDistance - cPullDistanceMin) / cPullPowerRate));
    }

    if (isTriggerUpOnly()) {
        setPlayerIt(!mInfo->mIsIt && !isAnyIt);
        sendState();
    }

    mInfo->mHidingTime = mModeTimer.getTime();
}

void SardineMode::sendState() {
    const GameTime time = mModeTimer.getTime();
    Client::sendTagInfPacket(TagUpdateType::STATE | TagUpdateType::TIME, mInfo->mIsIt, time.mSeconds,
                             time.mMinutes + time.mHours * 60);
}

void SardineMode::receiveTag(const TagInf& packet, PuppetInfo* info) {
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

void SardineMode::debugMenuControls() {
    ImGui::Text("- L + ← | Enable/disable Sardines [S]\n");
    ImGui::Text("- [S] ↑ | Switch between sardine and pack\n");
    ImGui::Text("- [S] ← / → | Change pack time\n");
    ImGui::Text("- [S] L + ↓ | Reset pack time\n");
}
