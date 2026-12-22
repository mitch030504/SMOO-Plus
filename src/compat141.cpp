// Game 1.4.1: small functions of 1.0.0's that its compiler folded into their callers, written out again (each is what
// 1.0.0's does, on 1.4.1's fields), and the ones that only exist there under another shape.
#ifdef SMO_141

#include "al/Library/Controller/InputFunction.h"
#include "al/Library/LiveActor/ActorActionFunction.h"
#include "al/Library/LiveActor/ActorAnimFunction.h"
#include "al/Library/LiveActor/ActorSceneInfo.h"
#include "al/Library/LiveActor/LiveActor.h"
#include "al/Library/Nerve/NerveUtil.h"

#include "game/Item/ShineInfo.h"
#include "game/MapObj/CheckpointFlag.h"
#include "game/Player/HackCap/HackCapJointControlKeeper.h"
#include "game/Player/PlayerCostumeInfo.h"
#include "game/Player/PlayerFunction.h"
#include "game/Scene/StageScene.h"
#include "game/Scene/StageSceneStatePauseMenu.h"
#include "game/System/GameDataFile.h"
#include "game/System/GameDataFunction.h"
#include "game/System/GameDataHolder.h"
#include "game/System/UniqObjInfo.h"

#include "sead/container/seadPtrArray.h"
#include "sead/controller/seadControllerMgr.h"
#include "sead/stream/seadRamStream.h"

namespace al {
void setSklAnimBlendWeight(LiveActor* actor, f32 weight, s32 index) {
    // (the model keeper's skeletal player: +0x20 in both versions)
    AnimPlayerSkl* player = *(AnimPlayerSkl**)((uintptr_t)actor->mModelKeeper + 0x20);
    player->setSklAnimBlendWeight(index, weight);
    player->calcSklAnim();
}

bool isPadHoldLeft(s32 port) {
    return isPadHold(port, 1 << 18);
}

// ponytail: always "yes". Its one caller stops the music next, which does nothing when none plays.
bool isPlayingBgm(const IUseAudioKeeper*) {
    return true;
}
}  // namespace al

namespace alPadRumbleFunction {
al::PadRumbleDirector* getPadRumbleDirector(const al::LiveActor* actor) {
    return actor->getSceneInfo()->padRumbleDirector;
}
}  // namespace alPadRumbleFunction

void GameDataFile::setGotShine(const HintInfo* hint) {
    ShineInfo info;
    info.init(hint->stageName.cstr(), hint->objId.cstr(), "", nullptr, 0);
    setGotShine(&info);
}

bool GameDataFunction::isGotShine(GameDataHolderAccessor accessor, const ShineInfo* info) {
    return accessor.mData->getGameDataFile()->isGotShine(info);
}

void GameDataHolder::resetLocationName() {
    mLocationName->clear();
}

extern "C" char R_checkpointFlagNrvAfter[];  // the game's own "After" state

void CheckpointFlag::setAfter() {
    al::startAction(this, "After");
    if (mIsZeroGravity)
        al::setActionFrameRate(this, 0.2f);
    al::setNerve(this, (const al::Nerve*)R_checkpointFlagNrvAfter);
}

bool PlayerFunction::isInvisibleCap(const PlayerCostumeInfo* info) {
    return info->mHeadInfo->isInvisibleHead;
}

PlayerCostumeInfo::PlayerCostumeInfo() = default;

void PlayerCostumeInfo::init(const PlayerBodyCostumeInfo* body, const PlayerHeadCostumeInfo* head) {
    mBodyInfo = body;
    mHeadInfo = head;
}

HackCapJointControlKeeper::HackCapJointControlKeeper() = default;

bool StageScene::isPause() const {
    return !mStagePauseMenu->isDead();
}

namespace sead {
bool PtrArrayImpl::tryAllocBuffer(s32 ptrNumMax, Heap* heap, s32 alignment) {
    void* buffer = ptrNumMax > 0 ? new (heap, alignment, std::nothrow) u8[ptrNumMax * sizeof(void*)] : nullptr;
    if (!buffer)
        return false;
    mPtrNum = 0;
    mPtrNumMax = ptrNumMax;
    mPtrs = (void**)buffer;
    return true;
}

RamStreamSrc::RamStreamSrc(void* buffer, u32 bufferSize) : mBuffer((u8*)buffer), mBufferSize(bufferSize) {}
}  // namespace sead

#endif
