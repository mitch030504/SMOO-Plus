#pragma once

#include "sead/container/seadPtrArray.h"

#include "actors/PuppetActor.h"

class PuppetHolder {
public:
    PuppetHolder(int size);

    void update();

    bool tryRegisterPuppet(PuppetActor* puppet);

    bool checkInfoIsInStage(PuppetInfo* info);

    int getSize() { return mPuppetArr.size(); }

    PuppetActor* getPuppetActor(int idx) {
        return idx >= 0 && idx < mPuppetArr.size() ? mPuppetArr[idx] : nullptr;
    }

    void setStageInfo(const char* stageName, u8 scenarioNo);

    void clearPuppets() { mPuppetArr.clear(); }

private:
    sead::PtrArray<PuppetActor> mPuppetArr = sead::PtrArray<PuppetActor>();

    sead::FixedSafeString<0x40> mStageName;

    u8 mScenarioNo = 0;
};