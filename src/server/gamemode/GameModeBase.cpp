#include "server/gamemode/GameModeBase.hpp"

#include "al/Library/Controller/InputFunction.h"
#include "al/Library/Play/Layout/SimpleLayoutAppearWaitEnd.h"

#include "game/Layout/CoinCounter.h"
#include "game/Layout/MapMini.h"

void GameModeBase::init(const GameModeInitInfo& info) {
    mSceneObjHolder = info.mActorInitInfo->actorSceneInfo.sceneObjHolder;
    mCurScene = (StageScene*)info.mScene;
    mPuppetHolder = info.mPuppetHolder;
    mIsActive = false;  // begin() again in the new scene
}

void GameModeBase::begin() {
    mIsActive = true;

    if (!isUseNormalUI()) {
        CoinCounter* coinCollect = mCurScene->stageSceneLayout->mCoinCollectLyt;
        CoinCounter* coinCounter = mCurScene->stageSceneLayout->mCoinCountLyt;
        MapMini* compass = mCurScene->stageSceneLayout->mMapMiniLyt;
        al::SimpleLayoutAppearWaitEnd* playGuideLyt = mCurScene->stageSceneLayout->mPlayGuideMenuLyt;

        if (coinCounter->mIsAlive)
            coinCounter->tryEnd();
        if (coinCollect->mIsAlive)
            coinCollect->tryEnd();
        if (compass->mIsAlive)
            compass->end();
        if (playGuideLyt->mIsAlive)
            playGuideLyt->end();
    }
}

void GameModeBase::end() {
    mIsActive = false;

    if (!isUseNormalUI()) {
        CoinCounter* coinCollect = mCurScene->stageSceneLayout->mCoinCollectLyt;
        CoinCounter* coinCounter = mCurScene->stageSceneLayout->mCoinCountLyt;
        MapMini* compass = mCurScene->stageSceneLayout->mMapMiniLyt;
        al::SimpleLayoutAppearWaitEnd* playGuideLyt = mCurScene->stageSceneLayout->mPlayGuideMenuLyt;

        if (!coinCounter->mIsAlive)
            coinCounter->tryStart();
        if (!coinCollect->mIsAlive)
            coinCollect->tryStart();
        if (!compass->mIsAlive)
            compass->appearSlideIn();
        if (!playGuideLyt->mIsAlive)
            playGuideLyt->appear();
    }
}

bool GameModeBase::isTriggerUpOnly() {
    return al::isPadTriggerUp(-1) && !al::isPadHoldL(-1) && !al::isPadHoldR(-1) && !al::isPadHoldZL(-1) &&
           !al::isPadHoldZR(-1);
}
