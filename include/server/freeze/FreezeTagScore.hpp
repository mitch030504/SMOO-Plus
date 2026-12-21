#pragma once

#include "al/Library/Math/MathUtil.h"

#include <stdint.h>

#include "layouts/FreezeTagIcon.h"

class FreezeTagScore {
public:
    uint16_t mScore = 0;
    uint16_t mPrevScore = 0;

    void setTargetLayout(FreezeTagIcon* icon) { mIcon = icon; };

    void addScore(int add, const char* description) {
        mScore = al::clamp(mScore + add, 0, 9999);
        mIcon->queueScoreEvent(add, description);
    };

    void resetScore() { mScore = 0; };

    // Events
    void eventScoreSurvivalTime() { addScore(1, "Survival Time"); }
    void eventScoreUnfreeze() { addScore(2, "Rescued"); }
    void eventScoreFreeze() { addScore(2, "Caught"); }
    void eventScoreFallOff() { addScore(2, "Fell Off L"); }
    void eventScoreRunnerWin() { addScore(4, "Survived!"); }
    void eventScoreWipeout() { addScore(20, "Wipeout!"); }

private:
    FreezeTagIcon* mIcon = nullptr;
};