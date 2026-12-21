#include "server/gamemode/SpectateCam.hpp"

#include "al/Library/Camera/CameraUtil.h"
#include "al/Library/Controller/InputFunction.h"
#include "al/Library/LiveActor/ActorPoseUtil.h"

#include "cameras/CameraPoserActorSpectate.h"
#include "server/Client.hpp"

void SpectateCam::init(al::CameraTicket* ticket) {
    mTicket = ticket;
    mIndex = -1;
}

void SpectateCam::start(StageScene* scene) {
    if (!mTicket || isActive())
        return;

    mIndex = -1;
    al::startCamera(scene, mTicket, -1);
    al::requestStopCameraVerticalAbsorb(scene);
}

void SpectateCam::end(StageScene* scene) {
    if (!isActive())
        return;

    al::endCamera(scene, mTicket, 0, false);
    al::requestStopCameraVerticalAbsorb(scene);
}

const char* SpectateCam::update(PlayerActorBase* player, bool isRunnersOnly, bool isLocked) {
    if (!isActive())
        return nullptr;

    auto isTarget = [isRunnersOnly](int index) {
        PuppetInfo* info = Client::getPuppetInfo(index);
        return info && info->isConnected && info->isInSameStage && (!isRunnersOnly || info->isFreezeTagRunner);
    };

    if (isLocked || (mIndex != -1 && !isTarget(mIndex))) {
        mIndex = -1;
    } else if (int direction = al::isPadTriggerRight(-1) - al::isPadTriggerLeft(-1)) {
        // -1 is always a target, so this ends after one round at most
        do {
            mIndex += direction;
            if (mIndex < -1)
                mIndex = MAXPUPINDEX - 1;
            else if (mIndex >= MAXPUPINDEX)
                mIndex = -1;
        } while (mIndex != -1 && !isTarget(mIndex));
    }

    PuppetInfo* target = mIndex == -1 ? nullptr : Client::getPuppetInfo(mIndex);

    // The ticket was made from this poser (gameModeHooks.cpp)
    auto* poser = static_cast<cc::CameraPoserActorSpectate*>(mTicket->mPoser);
    poser->setPlayer(player);
    poser->setTargetActor(target ? &target->playerPos : al::getTransPtr(player));

    return target ? target->puppetName.cstr() : nullptr;
}
