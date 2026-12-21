#include "helpers.hpp"

#include "hk/util/Algorithm.h"

#include "al/Library/Base/StringUtil.h"
#include "al/Library/File/FileUtil.h"
#include "al/Library/Math/MathUtil.h"

bool isCostume141(const char* costumeName) {
    for (const char* name : costumeNames141)
        if (al::isEqualString(name, costumeName))
            return true;
    return false;
}

// Another player's outfit: one we know, whose files this game version has ("%sCap" for caps: some outfits have none)
static const char* checkCostume(const char* costumeName, const char* fileFormat) {
    bool isKnown = isCostume141(costumeName);
    for (const char* name : costumeNames)
        isKnown |= al::isEqualString(name, costumeName);

    return isKnown && al::isExistFile(al::StringTmp<0x80>(fileFormat, costumeName).cstr()) ? costumeName : "Mario";
}

const char* tryGetPuppetCapName(PuppetInfo* info) {
    return checkCostume(info->costumeHead.cstr(), "ObjectData/%sCap.szs");
}

const char* tryGetPuppetBodyName(PuppetInfo* info) {
    return checkCostume(info->costumeBody.cstr(), "ObjectData/%s.szs");
}

const char* tryConvertName(const char* className) {
    for (size_t i = 0; i < hk::util::arraySize(classHackNames); i++) {
        if (al::isEqualString(classHackNames[i].className, className)) {
            return classHackNames[i].hackName;
        }
    }
    return className;
}

// Unity Classes
// Ultra-smooth exponential interpolation
float VisualUtils::SmoothMove(Transform moveTransform, Transform targetTransform, float timeDelta,
                              float closingSpeed, float maxAngularSpeed) {
    // Very responsive with minimal smoothing
    const float positionSmoothTime = 0.02f;
    const float rotationSmoothTime = 0.02f;

    float posLerpFactor = 1.0f - sead::Mathf::exp(-timeDelta / positionSmoothTime);
    al::lerpVec(moveTransform.position, *moveTransform.position, *targetTransform.position, posLerpFactor);

    if (moveTransform.rotation) {
        float rotLerpFactor = 1.0f - sead::Mathf::exp(-timeDelta / rotationSmoothTime);
        al::slerpQuat(moveTransform.rotation, *moveTransform.rotation, *targetTransform.rotation,
                      rotLerpFactor);
    }

    sead::Vector3f posDiff = *targetTransform.position - *moveTransform.position;
    return posDiff.length() / positionSmoothTime;
}
