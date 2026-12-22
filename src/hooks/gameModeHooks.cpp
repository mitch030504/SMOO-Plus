#include "hk/hook/Replace.h"
#include "hk/hook/Trampoline.h"

#include "al/Library/Camera/CameraDirector.h"
#include "al/Library/Camera/CreateCameraPoserFunction.h"
#include "al/Library/Controller/InputFunction.h"
#include "al/Library/LiveActor/ActorAreaFunction.h"
#include "al/Library/Play/Layout/SimpleLayoutAppearWaitEnd.h"

#include "game/Item/Shine.h"
#include "game/Layout/CoinCounter.h"
#include "game/Player/HackCap.h"
#include "game/Player/PlayerActorHakoniwa.h"
#include "game/Scene/ProjectCameraPoserFactory.h"
#include "game/Scene/StageScene.h"
#include "game/System/PlayerHitPointData.h"

#include <cstring>
#include <typeinfo>

#include "cameras/CameraPoserActorSpectate.h"
#include "main.hpp"
#include "server/freeze/FreezeTagMode.hpp"
#include "server/gamemode/GameModeManager.hpp"

static bool isFreezeTag() {
    return GameModeManager::instance()->isModeAndActive(GameMode::FREEZETAG);
}

// ===== HUD =====

HkTrampoline startCoinCounterHook = [](TrampolineStatic(), CoinCounter* counter) -> void {
    if (!GameModeManager::instance()->isModeRequireUI())
        orig(counter);
};

// Stands in for isModeE3Rom, which leaves out the parts of the HUD that a mode replaces
static bool modeE3Hook() {
    return GameModeManager::instance()->isModeRequireUI();
}

// The mode ended the play guide already
static void playGuideEndHook(al::SimpleLayoutAppearWaitEnd* layout) {
    if (!GameModeManager::instance()->isModeRequireUI())
        layout->end();
}

// ===== CAMERA =====

// Snapshot mode: modes use D-pad down with L
static bool snapShotModeHook(const al::IUseSceneObjHolder*) {
    if (isFreezeTag())
        return false;
    return al::isPadTriggerDown(-1) && !(GameModeManager::instance()->isActive() && al::isPadHoldL(-1));
}

constexpr const char* cSpectateCameraName = "CameraPoserActorSpectate";

HkTrampoline cameraFactoryHook = [](TrampolineStatic(), ProjectCameraPoserFactory* factory) -> void {
    orig(factory);

    const s32 count = factory->mNumFactoryEntries;
    auto* entries = new al::NameToCreator<al::CameraPoserCreatorFunction>[count + 1];
    for (s32 i = 0; i < count; i++)
        entries[i] = factory->mFactoryEntries[i];
    entries[count] = {cSpectateCameraName, &al::createCameraPoserFunction<cc::CameraPoserActorSpectate>};

    factory->mFactoryEntries = entries;
    factory->mNumFactoryEntries = count + 1;
};

HkTrampoline stageSceneInitHook = [](TrampolineStatic(), StageScene* scene,
                                     const al::SceneInitInfo& initInfo) -> void {
    orig(scene, initInfo);

    auto* mode = GameModeManager::instance()->getMode<GameModeBase>();
    al::CameraDirector* director = scene->getCameraDirector();
    if (mode && director && director->mPoserFactory)
        mode->setCameraTicket(director->createCameraFromFactory(cSpectateCameraName, nullptr, 0, 5,
                                                                sead::Matrix34f::ident));
};

// ===== FREEZE TAG =====

HkTrampoline deathAreaHook = [](TrampolineStatic(), const al::LiveActor* actor) -> bool {
    // (by name: the game has its own type information)
    if (!isFreezeTag() || strcmp(typeid(*actor).name(), typeid(PlayerActorHakoniwa).name()) != 0)
        return orig(actor);

    auto* mode = GameModeManager::instance()->getMode<FreezeTagMode>();
    if (al::isInAreaObj(actor, "DeathArea") && !mode->isEndgameActive())
        mode->tryStartRecoveryEvent(false);
    return false;
};

HkTrampoline damageHook = [](TrampolineStatic(), PlayerHitPointData* hitPoint) -> void {
    if (!isFreezeTag())
        orig(hitPoint);
};

HkTrampoline rescuePlayerHook = [](TrampolineStatic(), const HackCap* hackCap) -> bool {
    return isFreezeTag() || orig(hackCap);
};

HkTrampoline shineAppearHook = [](TrampolineStatic(), Shine* shine) -> void {
    if (!GameModeManager::instance()->isMode(GameMode::FREEZETAG))
        orig(shine);
};

static bool checkpointWarpHook(const void*) {
    return !isFreezeTag();
}

void installGameModeHooks() {
    startCoinCounterHook.installAtSym<"_ZN11CoinCounter8tryStartEv">();
#ifdef SMO_141
    hk::hook::writeBranchLinkAtMainOffset(0x1e79dc, modeE3Hook);  // StageSceneLayout::start: play guide
    hk::hook::writeBranchLinkAtMainOffset(0x1e78ec, modeE3Hook);  // StageSceneLayout::start: compass
    hk::hook::writeBranchLinkAtMainOffset(0x1e7f18, modeE3Hook);  // StageSceneLayout::exeEnd: compass
    hk::hook::writeBranchLinkAtMainOffset(0x1e7f0c, playGuideEndHook);  // StageSceneLayout::exeEnd
#else
    hk::hook::writeBranchLinkAtMainOffset(0x20cb4c, modeE3Hook);  // StageSceneLayout::start: play guide
    hk::hook::writeBranchLinkAtMainOffset(0x20ca5c, modeE3Hook);  // StageSceneLayout::start: compass
    hk::hook::writeBranchLinkAtMainOffset(0x20d160, modeE3Hook);  // StageSceneLayout::exeEnd: compass
    hk::hook::writeBranchLinkAtMainOffset(0x20d154, playGuideEndHook);  // StageSceneLayout::exeEnd
#endif

    hk::hook::replace(snapShotModeHook)
        .installAtSym<"_ZN2rs21isTriggerSnapShotModeEPKN2al18IUseSceneObjHolderE">();
    cameraFactoryHook.installAtSym<"_ZN25ProjectCameraPoserFactoryC2Ev">();
    stageSceneInitHook.installAtSym<"_ZN10StageScene4initERKN2al13SceneInitInfoE">();

    deathAreaHook.installAtSym<"_ZN2al13isInDeathAreaEPKNS_9LiveActorE">();
    damageHook.installAtSym<"_ZN18PlayerHitPointData6damageEv">();
    rescuePlayerHook.installAtSym<"_ZNK7HackCap20isEnableRescuePlayerEv">();
    shineAppearHook.installAtSym<"_ZN5Shine14makeActorAliveEv">();
    hk::hook::replace(checkpointWarpHook).installAtSym<"_ZNK9MapLayout22isEnableCheckpointWarpEv">();
}
