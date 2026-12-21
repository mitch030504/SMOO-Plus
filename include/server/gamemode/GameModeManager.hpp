#pragma once

#include <sead/heap/seadDisposer.h>

#include "server/gamemode/GameModeBase.hpp"
#include "server/gamemode/GameModeInfoBase.hpp"

class GameModeManager {
    SEAD_SINGLETON_DISPOSER(GameModeManager)
    GameModeManager() = default;

public:
    // Applied when the next stage loads: a mode creates its layouts and actors with the scene
    void setMode(GameMode mode) { mNextMode = mode; }
    void initScene(const GameModeInitInfo& info);
    void update();

    GameMode getGameMode() const { return mCurMode; }
    GameMode getNextMode() const { return mNextMode; }

    template <class T>
    T* getMode() const {
        return static_cast<T*>(mCurModeBase);
    }

    template <class T>
    T* getInfo() const {
        return static_cast<T*>(mModeInfo);
    }

    template <class T>
    T* createModeInfo() {
        T* info = new T();
        mModeInfo = info;
        return info;
    }

    void toggleActive() { mActive = !mActive; }
    void setPaused(bool paused) { mPaused = paused; }

    bool isMode(GameMode mode) const { return mCurMode == mode; }
    bool isActive() const { return mActive && mCurModeBase; }
    bool isModeAndActive(GameMode mode) const { return isMode(mode) && isActive(); }
    bool isModeRequireUI() const { return isActive() && !mCurModeBase->isUseNormalUI(); }
    bool isPaused() const { return mPaused; }

private:
    bool mActive = false;
    bool mPaused = false;
    GameMode mNextMode = GameMode::HIDEANDSEEK;
    GameMode mCurMode = GameMode::NONE;
    GameModeBase* mCurModeBase = nullptr;
    GameModeInfoBase* mModeInfo = nullptr;
};
