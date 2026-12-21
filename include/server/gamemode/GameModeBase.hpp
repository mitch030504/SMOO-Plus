#pragma once

#include "al/Library/HostIO/IUseName.h"
#include "al/Library/LiveActor/ActorInitInfo.h"
#include "al/Library/Scene/Scene.h"
#include "al/Library/Scene/SceneObjHolder.h"

#include "game/Scene/StageScene.h"

#include <math.h>

#include "Library/Layout/LayoutInitInfo.h"
#include "prim/seadSafeString.h"
#include "puppets/PuppetHolder.hpp"
#include "server/gamemode/GameMode.h"

// struct containing info about the games state for use in gamemodes
struct GameModeInitInfo {
    al::ActorInitInfo* mActorInitInfo;
    al::Scene* mScene;
    PuppetHolder* mPuppetHolder;
};

namespace al {
class CameraTicket;
}
struct TagInf;

// base class for all gamemodes, must inherit from this to have a functional gamemode
class GameModeBase : public al::IUseName, public al::IUseSceneObjHolder {
public:
    // Seconds per logic step. Not Time::deltaTime: that is the time between drawn frames.
    static constexpr float cStepTime = 1.f / 60.f;

    GameModeBase(const char* name) { mName = name; }
    virtual ~GameModeBase() = default;

    const char* getName() const override { return mName.cstr(); }
    al::SceneObjHolder* getSceneObjHolder() const override { return mSceneObjHolder; }

    bool isModeActive() const { return mIsActive; }
    virtual bool isUseNormalUI() const { return false; }

    virtual void init(const GameModeInitInfo& info);
    virtual void begin();
    virtual void update() {}
    virtual void end();

    // Tells the other players about our own state
    virtual void sendState() {}
    // info: the player the packet is about, nullptr for ourselves
    virtual void receiveTag(const TagInf& packet, PuppetInfo* info) {}
    virtual bool isNameTagVisible(const PuppetInfo& info) const { return true; }
    virtual void setCameraTicket(al::CameraTicket* ticket) {}

    virtual void debugMenuControls() {}

protected:
    // The D-pad without a shoulder button: the ones with one are the debug menu, event log and so on
    static bool isTriggerUpOnly();

    sead::FixedSafeString<0x10> mName;
    al::SceneObjHolder* mSceneObjHolder = nullptr;
    StageScene* mCurScene = nullptr;
    PuppetHolder* mPuppetHolder = nullptr;
    bool mIsActive = false;
};
