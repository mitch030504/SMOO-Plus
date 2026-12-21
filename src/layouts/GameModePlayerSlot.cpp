#include "layouts/GameModePlayerSlot.h"

#include "al/Library/Layout/LayoutActionFunction.h"
#include "al/Library/Layout/LayoutActorUtil.h"
#include "al/Library/Nerve/NerveUtil.h"

#include "game/Player/PlayerActorBase.h"
#include "game/Player/PlayerFunction.h"

#include <cstring>
#include <math/seadMathCalcCommon.h>

#include "puppets/PuppetInfo.h"
#include "server/Client.hpp"
#include "server/gamemode/GameModeManager.hpp"
#include "server/hns/HideAndSeekMode.hpp"
#include "server/snh/SardineMode.hpp"

GameModePlayerSlot::GameModePlayerSlot(const char* name, const al::LayoutInitInfo& initInfo, GameModePlayerSlotMode mode) : al::LayoutActor(name), mMode(mode) {
    // Use the same layout file for both modes
    al::initLayoutActor(this, initInfo, "GameModePlayerSlot", 0);

    if (GameModeManager::instance()->isMode(GameMode::HIDEANDSEEK)) {
        mMode = GameModePlayerSlotMode::HideAndSeek;
        mHnSInfo = GameModeManager::instance()->getInfo<HideAndSeekInfo>();
        // Hide Sardines-specific icons
        if (al::isExistPane(this, "PicPackIcon"))
            al::hidePane(this, "PicPackIcon");
        if (al::isExistPane(this, "PicSoloIcon"))
            al::hidePane(this, "PicSoloIcon");
    } else {
        mMode = GameModePlayerSlotMode::Sardine;
        mSardineInfo = GameModeManager::instance()->getInfo<SardineInfo>();
        // Hide Hide and Seek-specific icons
        if (al::isExistPane(this, "PicSeekerIcon"))
            al::hidePane(this, "PicSeekerIcon");
        if (al::isExistPane(this, "PicHiderIcon"))
            al::hidePane(this, "PicHiderIcon");
    }

    initNerve(&NrvGameModePlayerSlot.End, 0);
    kill();
}

void GameModePlayerSlot::init(int index) {
    al::setPaneLocalTrans(this, "PlayerSlot", {0.f, 270.f - (index * 30.f), 0.f});
    al::hidePane(this, "PlayerSlot");

    // Set temporary name string
    al::setPaneString(this, "TxtPlayerName", u"MaxLengthNameAaa", 0);

    mPlayerIndex = index;
    return;
}

void GameModePlayerSlot::appear() {
    al::startAction(this, "Appear", 0);
    al::setNerve(this, &NrvGameModePlayerSlot.Appear);
    al::LayoutActor::appear();
}

bool GameModePlayerSlot::tryEnd() {
    if (!al::isNerve(this, &NrvGameModePlayerSlot.End)) {
        al::setNerve(this, &NrvGameModePlayerSlot.End);
        return true;
    }
    return false;
}

bool GameModePlayerSlot::tryStart() {
    if (!al::isNerve(this, &NrvGameModePlayerSlot.Wait) && !al::isNerve(this, &NrvGameModePlayerSlot.Appear)) {
        appear();
        return true;
    }

    return false;
}

void GameModePlayerSlot::exeAppear() {
    if (al::isActionEnd(this, 0)) {
        al::setNerve(this, &NrvGameModePlayerSlot.Wait);
    }
}

void GameModePlayerSlot::exeWait() {
    if (al::isFirstStep(this)) {
        al::startAction(this, "Wait", 0);
    }

    // Hide slot if player is dead (applies to both Hide and Seek and Sardine modes)
    if (mScene) {
        PlayerActorBase* playerBase = (PlayerActorBase*)rs::getPlayerActor(mScene);
        if (playerBase && playerBase->getPlayerInfo() && PlayerFunction::isPlayerDeadStatus(playerBase)) {
            if (mIsVisible)
                hideSlot();
            return;
        }
    }

    // We come first, then everyone who is it, then the others
    const bool isHideAndSeek = mMode == GameModePlayerSlotMode::HideAndSeek;
    const char* name = nullptr;
    bool isIt = false;

    if (mPlayerIndex == 0) {
        name = Client::getClientName();
        isIt = isHideAndSeek ? mHnSInfo->mIsPlayerIt : mSardineInfo->mIsIt;
    } else {
        int rest = mPlayerIndex;
        for (int i = 0; i < MAXPUPINDEX * 2 && !name; i++) {
            PuppetInfo* puppet = Client::getPuppetInfo(i % MAXPUPINDEX);
            const bool isItTurn = i < MAXPUPINDEX;
            if (puppet && puppet->isConnected && puppet->isIt == isItTurn && --rest == 0) {
                name = puppet->puppetName.cstr();
                isIt = isItTurn;
            }
        }
    }

    if (!name) {
        if (mIsVisible)
            hideSlot();
        return;
    }
    if (!mIsVisible)
        showSlot();

    setSlotName(name);
    setIcon(isHideAndSeek ? "PicSeekerIcon" : "PicPackIcon", isIt);
    setIcon(isHideAndSeek ? "PicHiderIcon" : "PicSoloIcon", !isIt);
}

void GameModePlayerSlot::setIcon(const char* pane, bool isShow) {
    if (!al::isExistPane(this, pane) || al::isHidePane(this, pane) != isShow)
        return;

    if (isShow)
        al::showPane(this, pane);
    else
        al::hidePane(this, pane);
}

void GameModePlayerSlot::exeEnd() {
    if (al::isFirstStep(this)) {
        al::startAction(this, "End", 0);
    }

    if (al::isActionEnd(this, 0)) {
        kill();
    }
}

void GameModePlayerSlot::showSlot() {
    mIsVisible = true;
    al::showPane(this, "PlayerSlot");
}

void GameModePlayerSlot::hideSlot() {
    mIsVisible = false;
    al::hidePane(this, "PlayerSlot");
}

void GameModePlayerSlot::setSlotName(const char* name) {
    al::setPaneStringFormat(this, "TxtPlayerName", "%s", name);
}
