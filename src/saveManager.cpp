#include "saveManager.h"

#include <nn/fs.h>

#include "sead/heap/seadFrameHeap.h"
#include "sead/heap/seadHeapMgr.h"
#include "sead/mc/seadCoreInfo.h"
#include "sead/stream/seadRamStream.h"

#include "al/Library/Thread/FunctorV0M.h"
#include "al/Library/Yaml/ByamlUtil.h"

#include "game/System/GameConfigData.h"

#include <cstdlib>
#include <cstring>

#include "fsHelper.h"
#include "layouts/PlayerEventLog.h"
#include "main.hpp"
#include "Scene/StageSceneStateModConfig.hpp"
#include "server/Client.hpp"
#include "server/freeze/FreezeTagMode.hpp"
#include "server/gamemode/GameModeFactory.hpp"
#include "server/gamemode/GameModeManager.hpp"
#include "server/snh/SardineMode.hpp"

SEAD_SINGLETON_DISPOSER_IMPL(SaveManager)

SaveManager::SaveManager()
    : mThread("SaveManagerThread", al::FunctorV0M(this, &SaveManager::write), 20, 16_KB,
              sead::CoreId::cMain) {}

void SaveManager::startThread(GameConfigData* config) {
    if (config)
        mConfig = *config;

    if (mThread.isDone())
        mThread.start();
}

void SaveManager::write() {
    if (mHeap) {
        mHeap->destroy();
        mHeap = nullptr;
    }

    mHeap = sead::FrameHeap::create(16_KB, "SaveManagerHeap", gHeap);
    if (!mHeap)
        return;

    sead::ScopedCurrentHeapSetter setter(mHeap);

    al::ByamlWriter writer(mHeap, false);

    const char* serverIP = Client::getCurrentIP();
    const s32 serverPort = Client::getCurrentPort();
    const bool serverHidden = Client::isServerHidden();
    const bool capCollision = StageSceneStateModConfig::isCapCollisionEnabled();
    const bool capBounce = StageSceneStateModConfig::isCapBounceEnabled();
    const bool playerCollision = StageSceneStateModConfig::isPuppetCollisionEnabled();
    const bool playerBounce = StageSceneStateModConfig::isPuppetBounceEnabled();
    const bool costumeDoorsUnlocked = StageSceneStateModConfig::isCostumeDoorsUnlocked();
    const bool lowLatency = StageSceneStateModConfig::isLowLatencyEnabled();
    const s32 logLife = StageSceneStateModConfig::getSpeedrunLogLife();
    const bool log = PlayerEventLog::isShow();
    const bool shineCount = StageSceneStateModConfig::isShineCountEnabled();
    const bool music = !Client::isMusicDisabled();

    writer.pushHash();
    {
        writer.pushHash("SMOOData");
        {
            if (serverIP) {
                writer.addString("ServerIP", serverIP);
            } else {
                writer.addString("ServerIP", "127.0.0.1");
            }

            if (serverPort != -1) {
                writer.addInt("ServerPort", serverPort);
            } else {
                writer.addInt("ServerPort", 0);
            }

            writer.addBool("ServerHidden", serverHidden);
            writer.addBool("CapCollision", capCollision);
            writer.addBool("CapBounce", capBounce);
            writer.addBool("PlayerCollision", playerCollision);
            writer.addBool("PlayerBounce", playerBounce);
            writer.addBool("CostumeDoorsUnlocked", costumeDoorsUnlocked);
            writer.addBool("LowLatency", lowLatency);
            writer.addInt("LogLife", logLife);
            writer.addBool("Log", log);
            writer.addBool("ShineCount", shineCount);
            writer.addBool("Music", music);
            writer.addInt("GameMode", GameModeManager::instance()->getNextMode());
            writer.addInt("FreezeTagRound", FreezeTagMode::sRoundLength);
            writer.addBool("FreezeTagHost", FreezeTagMode::sIsHostMode);
            writer.addBool("SardineTether", SardineMode::sIsTether);
            writer.addBool("SardineTetherSnap", SardineMode::sIsTetherSnap);
            writer.pop();
        }

        writer.pushHash("GameConfigData");
        {
            writer.addInt("CameraStickSensitivityLevel", mConfig.mCameraStickSensitivityLevel);
            writer.addBool("IsCameraReverseInputH", mConfig.mIsCameraReverseInputH);
            writer.addBool("IsCameraReverseInputV", mConfig.mIsCameraReverseInputV);
            writer.addBool("IsValidCameraGyro", mConfig.mIsValidCameraGyro);
            writer.addInt("CameraGyroSensitivityLevel", mConfig.mCameraGyroSensitivityLevel);
            writer.addBool("IsUseOpenListAdditionalButton", mConfig.mIsUseOpenListAdditionalButton);
            writer.addBool("IsPadRumble", mConfig.mIsValidPadRumble);
            writer.addInt("PadRumbleLevel", mConfig.mPadRumbleLevel);
#ifdef SMO_141
            writer.addBool("BalloonNotice", mConfig.mIsBalloonNotice);
#endif
            writer.pop();
        }
        writer.pop();
    }

    u32 size = writer.calcPackSize();
    mBuffer = (u8*)mHeap->alloc(size);
    if (!mBuffer) {
        mHeap->destroy();
        mHeap = nullptr;
        return;
    }

    sead::RamStreamSrc ramStream(mBuffer, size);
    sead::WriteStream writeStream;
    writeStream.setSrc(&ramStream);
    writeStream.setMode(sead::Stream::Modes::Binary);
    writer.write(&writeStream);
    if (!FsHelper::isFileExist(sSettingsPath))
        nn::fs::CreateDirectory(sModFolder);
    FsHelper::writeFileToPath(mBuffer, size, sSettingsPath);

    if (mIsServerChoiceRead) {  // it is in the settings now
        nn::fs::DeleteFile(sServerChoicePath);
        mIsServerChoiceRead = false;
    }

    mHeap->destroy();
    mHeap = nullptr;
}

/**
 * @brief The server picked in the recomp's own menu ("host|port"). It wins over the saved one, once.
 */
void SaveManager::readServerChoice() {
    if (!FsHelper::isFileExist(sServerChoicePath))
        return;

    FsHelper::LoadData data = {.path = sServerChoicePath};
    FsHelper::loadFileFromPath(data);

    char* savePtr = nullptr;
    const char* host = strtok_r(reinterpret_cast<char*>(data.buffer), "|\r\n", &savePtr);
    const char* port = strtok_r(nullptr, "|\r\n", &savePtr);
    const s32 portNum = port ? atoi(port) : 0;
    if (host && portNum > 0 && portNum < 65536) {
        Client::setLastUsedIP(host);
        Client::setLastUsedPort(portNum);
    }
    mIsServerChoiceRead = true;

    delete[] data.buffer;
}

void SaveManager::read(GameConfigData* config) {
    readSettings(config);

    readServerChoice();
    if (mIsServerChoiceRead)
        startThread(config);
}

void SaveManager::readSettings(GameConfigData* config) {
    if (!FsHelper::isFileExist(sSettingsPath)) {
        nn::fs::CreateDirectory(sModFolder);
        return;
    }

    const char* serverIP = "";
    s32 serverPort = 0;
    bool serverHidden = false;
    bool capCollision = false;
    bool capBounce = false;
    bool playerCollision = true;
    bool playerBounce = true;
    bool costumeDoorsUnlocked = true;
    bool lowLatency = false;
    s32 logLife = 0;
    bool log = true;
    bool shineCount = true;
    bool music = true;

    FsHelper::LoadData data = {.path = sSettingsPath};
    FsHelper::loadFileFromPath(data);

    if (!data.buffer)
        return;

    al::ByamlIter rootIter(data.buffer);
    al::ByamlIter smooIter;
    al::ByamlIter gameIter;

    if (al::tryGetByamlIterByKey(&smooIter, rootIter, "SMOOData")) {
        if (al::tryGetByamlString(&serverIP, smooIter, "ServerIP"))
            Client::setLastUsedIP(serverIP);
        if (al::tryGetByamlS32(&serverPort, smooIter, "ServerPort"))
            Client::setLastUsedPort(serverPort);
        if (al::tryGetByamlBool(&serverHidden, smooIter, "ServerHidden"))
            Client::setServerHidden(serverHidden);
        if (al::tryGetByamlBool(&capCollision, smooIter, "CapCollision"))
            StageSceneStateModConfig::setCapCollisionEnabled(capCollision);
        if (al::tryGetByamlBool(&capBounce, smooIter, "CapBounce"))
            StageSceneStateModConfig::setCapBounceEnabled(capBounce);
        if (al::tryGetByamlBool(&playerCollision, smooIter, "PlayerCollision"))
            StageSceneStateModConfig::setPuppetCollisionEnabled(playerCollision);
        if (al::tryGetByamlBool(&playerBounce, smooIter, "PlayerBounce"))
            StageSceneStateModConfig::setPuppetBounceEnabled(playerBounce);
        if (al::tryGetByamlBool(&costumeDoorsUnlocked, smooIter, "CostumeDoorsUnlocked"))
            StageSceneStateModConfig::setCostumeDoorsUnlocked(costumeDoorsUnlocked);
        if (al::tryGetByamlBool(&lowLatency, smooIter, "LowLatency"))
            StageSceneStateModConfig::setLowLatencyEnabled(lowLatency);
        if (al::tryGetByamlS32(&logLife, smooIter, "LogLife"))
            StageSceneStateModConfig::setSpeedrunLogLife((StageSceneStateModConfig::SpeedrunLogLife)logLife);
        if (al::tryGetByamlBool(&log, smooIter, "Log"))
            PlayerEventLog::setShow(log);
        if (al::tryGetByamlBool(&shineCount, smooIter, "ShineCount"))
            StageSceneStateModConfig::setShineCountEnabled(shineCount);
        s32 value = 0;
        if (al::tryGetByamlS32(&value, smooIter, "GameMode") && value >= 0 &&
            value < GameModeFactory::cModeCount)
            GameModeManager::instance()->setMode(static_cast<GameMode>(value));
        if (al::tryGetByamlS32(&value, smooIter, "FreezeTagRound") && value >= 1 && value <= 60)
            FreezeTagMode::sRoundLength = value;
        al::tryGetByamlBool(&FreezeTagMode::sIsHostMode, smooIter, "FreezeTagHost");
        al::tryGetByamlBool(&SardineMode::sIsTether, smooIter, "SardineTether");
        al::tryGetByamlBool(&SardineMode::sIsTetherSnap, smooIter, "SardineTetherSnap");
        if (al::tryGetByamlBool(&music, smooIter, "Music")) {
            if (Client::isMusicDisabled() != !music) {
                Client::toggleMusicDisabled();
            }
        }
    }
    if (al::tryGetByamlIterByKey(&gameIter, rootIter, "GameConfigData")) {
        al::tryGetByamlS32(&config->mCameraStickSensitivityLevel, gameIter, "CameraStickSensitivityLevel");
        al::tryGetByamlBool(&config->mIsCameraReverseInputH, gameIter, "IsCameraReverseInputH");
        al::tryGetByamlBool(&config->mIsCameraReverseInputV, gameIter, "IsCameraReverseInputV");
        al::tryGetByamlBool(&config->mIsValidCameraGyro, gameIter, "IsValidCameraGyro");
        al::tryGetByamlS32(&config->mCameraGyroSensitivityLevel, gameIter, "CameraGyroSensitivityLevel");
        al::tryGetByamlBool(&config->mIsUseOpenListAdditionalButton, gameIter,
                            "IsUseOpenListAdditionalButton");
        al::tryGetByamlBool(&config->mIsValidPadRumble, gameIter, "IsPadRumble");
        al::tryGetByamlS32(&config->mPadRumbleLevel, gameIter, "PadRumbleLevel");
#ifdef SMO_141
        al::tryGetByamlBool(&config->mIsBalloonNotice, gameIter, "BalloonNotice");
#endif
    }

    // gHeap->free(data.buffer);
    delete[] data.buffer;
}