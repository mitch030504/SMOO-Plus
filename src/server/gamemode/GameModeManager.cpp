#include "server/gamemode/GameModeManager.hpp"

#include "sead/heap/seadHeapMgr.h"

#include "al/Library/Memory/HeapUtil.h"

#include "main.hpp"
#include "server/gamemode/GameModeFactory.hpp"

SEAD_SINGLETON_DISPOSER_IMPL(GameModeManager)

void GameModeManager::update() {
    if (!mCurModeBase)
        return;

    sead::ScopedCurrentHeapSetter heapSetter(gHeap);

    const bool isRun = mActive && !mPaused;
    if (isRun && !mCurModeBase->isModeActive())
        mCurModeBase->begin();
    else if (!isRun && mCurModeBase->isModeActive())
        mCurModeBase->end();

    if (isRun)
        mCurModeBase->update();
}

void GameModeManager::initScene(const GameModeInitInfo& info) {
    if (mNextMode != mCurMode) {
        sead::ScopedCurrentHeapSetter heapSetter(gHeap);

        delete mCurModeBase;
        delete mModeInfo;
        mModeInfo = nullptr;
        mCurMode = mNextMode;
        mCurModeBase = GameModeFactory::create(mCurMode);
    }

    if (mCurModeBase) {
        sead::ScopedCurrentHeapSetter heapSetter(al::getSceneHeap());
        mCurModeBase->init(info);
    }
}
