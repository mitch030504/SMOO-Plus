#include "server/Client.hpp"

#include "saveManager.h"

#include "hk/diag/diag.h"

#include "nn/account.h"
#include "nn/os.h"
#include "nn/socket.h"

#include "sead/heap/seadHeapMgr.h"
#include "sead/prim/seadSafeString.h"

#include "al/Library/Base/StringUtil.h"
#include "al/Library/File/FileUtil.h"
#include "al/Library/Layout/LayoutActionFunction.h"
#include "al/Library/Layout/LayoutActorUtil.h"
#include "al/Library/LiveActor/ActorActionFunction.h"
#include "al/Library/LiveActor/ActorFlagFunction.h"
#include "al/Library/LiveActor/ActorPoseUtil.h"
#include "al/Library/Math/MathUtil.h"
#include "al/Library/Memory/HeapUtil.h"
#include "al/Library/Play/Layout/SimpleLayoutAppearWaitEnd.h"
#include "al/Library/Yaml/ByamlIter.h"
#include "al/Library/Yaml/ByamlUtil.h"

#include "game/MapObj/ChangeStageInfo.h"
#include "game/MapObj/CheckpointFlag.h"
#include "game/MapObj/CheckpointFlagWatcher.h"
#include "game/Player/HackCap.h"
#include "game/Player/PlayerAnimator.h"
#include "game/Player/PlayerAnimFrameCtrl.h"
#include "game/Player/PlayerHackKeeper.h"
#include "game/Scene/StageScene.h"
#include "game/Sequence/HakoniwaSequence.h"
#include "game/System/CustomGameDataFunction.h"
#include "game/System/GameDataFile.h"
#include "game/System/GameDataFunction.h"
#include "game/System/GameDataHolder.h"
#include "game/System/GameDataHolderAccessor.h"
#include "game/System/GameDataHolderWriter.h"
#include "game/System/UniqObjInfo.h"
#include "game/Util/AchievementUtil.h"
#include "game/Util/ActorDimensionKeeper.h"

#include <bit>
#include <cmath>
#include <cstring>
#include <experimental/memory>
#include <experimental/utility>
#include <netinet/in.h>
#include <sys/socket.h>

#include "helpers.hpp"
#include "layouts/PlayerEventLog.h"
#include "layouts/SpeedrunIcon.h"
#include "logger.hpp"
#include "main.hpp"
#include "packets/Packet.h"
#include "server/gamemode/GameModeManager.hpp"
#include "server/SocketClient.hpp"

SEAD_SINGLETON_DISPOSER_IMPL(Client)

/**
 * @brief Construct a new Client::Client object
 */
Client::Client() {
    sead::ScopedCurrentHeapSetter setter(gHeap);

    mReadThread = new al::AsyncFunctorThread("ClientReadThread", al::FunctorV0M(this, &Client::readFunc), 0,
                                             16_KB, sead::CoreId::cMain);

    mKeyboard = new Keyboard();

    mSocket = new SocketClient();

    mPuppetHolder = new PuppetHolder(MAXPUPINDEX);

    for (size_t i = 0; i < MAXPUPINDEX; i++) {
        mPuppetInfoArr[i] = new PuppetInfo();

        mPuppetInfoArr[i]->puppetName.format("Puppet%zu", i);
    }

    mConnectCount = 0;

    curCollectedShines.fill(-1);

    collectedShineCount = 0;

    mShineArray.allocBuffer(100, gHeap);  // max of 100 shine actors in buffer

    mCoinCollectArray.allocBuffer(100, gHeap);

    mCoinCollect2DArray.allocBuffer(25, gHeap);

    nn::account::GetLastOpenedUser(&mUserID);

    nn::account::Nickname playerName;
    nn::account::GetNickname(&playerName, mUserID);
    Logger::setLogName(playerName.m_Buffer);  // set Debug logger name to player name

    mUsername = playerName.m_Buffer;

    mUserID.print();

    hk::diag::logLine("Player Name: %s", playerName.m_Buffer);

    hk::diag::logLine("%s Build Number: %s", playerName.m_Buffer, BUILDVER);
}

/**
 * @brief initializes client class using initInfo obtained from StageScene::init
 *
 * @param initInfo init info used to create layouts used by client
 */
void Client::init(al::LayoutInitInfo const& initInfo, GameDataHolderAccessor holder) {
    {
        sead::ScopedCurrentHeapSetter setter(al::getSequenceHeap());
        mConnectStatus = new al::SimpleLayoutAppearWaitEnd("", "SaveMessage", initInfo, 0, false);
        SpeedrunIcon::sInstance = new SpeedrunIcon("SpeedrunIcon", initInfo);
    }

    sead::ScopedCurrentHeapSetter setter(gHeap);

    if (PlayerEventLog::instance())
        PlayerEventLog::deleteInstance();
    PlayerEventLog::createInstance(gHeap);

    if (mConnectStatus) {
        al::setPaneString(mConnectStatus, "TxtSave", u"Connecting to Server.", 0);
        al::setPaneString(mConnectStatus, "TxtSaveSh", u"Connecting to Server.", 0);
    }

    mHolder = holder;

    if (mServerIP.isEmpty())  // (a new player: no save yet, so nothing has read the settings)
        SaveManager::instance()->readServerChoice();

    startThread();

    // hk::diag::logLine("Heap Free Size: %f/%f", mHeap->getFreeSize() * 0.001f, mHeap->getSize() * 0.001f);
}

Client* Client::get() {
    return sInstance;
}

/**
 * @brief starts client read thread
 *
 * @return true if read thread was sucessfully started
 * @return false if read thread was unable to start, or thread was already started.
 */
bool Client::startThread() {
    if (mReadThread->isDone()) {
        mReadThread->start();
        hk::diag::logLine("Read Thread Sucessfully Started.");
        return true;
    } else {
        hk::diag::logLine("Read Thread has already started! Or other unknown reason.");
        return false;
    }
}

void Client::restartConnection() {
    sInstance->mIsRefused = false;
    sInstance->mSocket->setSocketClientState(SocketClient::SocketClientState::RESET);
}

/**
 * @brief starts a connection using client's TCP socket class, pulling up the software keyboard for
 * user inputted IP if save file does not have one saved.
 *
 * @return true if successful connection to server
 * @return false if connection was unable to establish
 */
bool Client::startConnection() {
    sead::ScopedCurrentHeapSetter setter(gHeap);
    bool isNeedSave = false;

    mServerFeatures = 0;  // nothing carries over from the last server

    if (mServerIP.isEmpty()) {
        mKeyboard->setHeaderText("IP Address");
        mKeyboard->setSubText("Please set a server IP address below.");
        mServerIP = "127.0.0.1";
        Client::openKeyboardIP();
        isNeedSave = true;
    }

    if (!mServerPort) {
        mKeyboard->setHeaderText("Port");
        mKeyboard->setSubText("Please set a server port below.");
        mServerPort = 1027;
        Client::openKeyboardPort();
        isNeedSave = true;
    }

    if (isNeedSave) {
        GameDataFunction::setRequireSave(mHolder.mData);
    }

    mSocket->init(mServerIP.cstr(), mServerPort);

    while (mSocket->getSocketClientState() == SocketClient::INIT) {
        hk::diag::logLine("log state: %s", mSocket->getStateChar());
        nn::os::YieldThread();
        nn::os::SleepThread(nn::TimeSpan::FromMilliSeconds(100));
    }

    mIsConnectionActive = mSocket->getLogState() == SockState::CONNECTED;

    if (mIsConnectionActive) {
        hk::diag::logLine("Successful Connection. Waiting to receive init packet.");

        while (true) {
            auto curPacket = mSocket->tryGetPacket();

            if (curPacket) {
                if (curPacket->mType == PacketType::CLIENTINIT) {
                    mIsConnectionActive = applyInitPacket(*static_cast<InitPacket*>(curPacket));
                    queueEvent(curPacket);
                    break;
                }

                delete curPacket;
            } else {
                hk::diag::logLine("Receive failed! Stopping Connection.");
                mIsConnectionActive = false;
                break;
            }
        }
    }

    return mIsConnectionActive;
}

/**
 * @brief Takes over the server's limits and features. The puppets follow with the event (resetPuppetInfo).
 * @return false if there is no place for us
 */
bool Client::applyInitPacket(const InitPacket& packet) {
    hk::diag::logLine("Server Max Player Size: %d", packet.maxPlayers);

    mServerFeatures = Handshake::isMarked(packet.hello) ? packet.features : 0;

    if (packet.maxPlayers <= 1) {
        refuse();
        return false;
    }

    maxPuppets = al::clamp(packet.maxPlayers - 1, 1, MAXPUPINDEX);
    return true;
}

/**
 * @brief Opens up OS's software keyboard in order to change the currently used server IP.
 * @returns whether or not a new IP has been defined and needs to be saved.
 */
bool Client::openKeyboardIP() {
    if (!sInstance) {
        hk::diag::logLine("Static Instance is null!");
        return false;
    }

    sInstance->mKeyboard->openKeyboard(sInstance->mServerIP.cstr(), [](nn::swkbd::KeyboardConfig& config) {
        config.keyboardMode = nn::swkbd::KeyboardMode::ModeASCII;
        config.textMaxLength = MAX_HOSTNAME_LENGTH;
        config.textMinLength = 1;
        config.isUseUtf8 = true;
        config.inputFormMode = nn::swkbd::InputFormMode::OneLine;
    });

    hostname prevIp = sInstance->mServerIP;

    while (true) {
        if (sInstance->mKeyboard->isDone()) {
            if (!sInstance->mKeyboard->isCancelled())
                sInstance->mServerIP = sInstance->mKeyboard->getResult();
            break;
        }
        nn::os::YieldThread();
    }

    bool isFirstConnect = prevIp != sInstance->mServerIP;

    // sInstance->mSocket->setIsFirstConn(isFirstConnect);

    return isFirstConnect;
}

/**
 * @brief Opens up OS's software keyboard in order to change the currently used server port.
 * @returns whether or not a new port has been defined and needs to be saved.
 */
bool Client::openKeyboardPort() {
    if (!sInstance) {
        hk::diag::logLine("Static Instance is null!");
        return false;
    }

    char buf[0x6];
    snprintf(buf, 0x6, "%u", sInstance->mServerPort);

    sInstance->mKeyboard->openKeyboard(buf, [](nn::swkbd::KeyboardConfig& config) {
        config.keyboardMode = nn::swkbd::KeyboardMode::ModeNumeric;
        config.textMaxLength = 5;
        config.textMinLength = 2;
        config.isUseUtf8 = true;
        config.inputFormMode = nn::swkbd::InputFormMode::OneLine;
    });

    int prevPort = sInstance->mServerPort;

    while (true) {
        if (sInstance->mKeyboard->isDone()) {
            if (!sInstance->mKeyboard->isCancelled())
                sInstance->mServerPort = atoi(sInstance->mKeyboard->getResult());
            break;
        }
        nn::os::YieldThread();
    }

    bool isFirstConnect = prevPort != sInstance->mServerPort;

    // sInstance->mSocket->setIsFirstConn(isFirstConnect);

    return isFirstConnect;
}

/**
 * @brief Sets the server IP address
 * @param ip The IP address or hostname to set
 */
void Client::setServerIP(const char* ip) {
    if (!sInstance) {
        hk::diag::logLine("Static Instance is null!");
        return;
    }

    hostname prevIp = sInstance->mServerIP;
    sInstance->mServerIP = ip;

    bool isFirstConnect = prevIp != sInstance->mServerIP;
    // sInstance->mSocket->setIsFirstConn(isFirstConnect);
}

/**
 * @brief Sets the server port
 * @param port The port number to set
 */
void Client::setServerPort(int port) {
    if (!sInstance) {
        hk::diag::logLine("Static Instance is null!");
        return;
    }

    int prevPort = sInstance->mServerPort;
    sInstance->mServerPort = port;

    bool isFirstConnect = prevPort != sInstance->mServerPort;
    // sInstance->mSocket->setIsFirstConn(isFirstConnect);
}

/**
 * @brief main thread function for read thread, responsible for processing packets from server
 *
 */
void Client::readFunc() {
    sead::ScopedCurrentHeapSetter setter(gHeap);

    hk::diag::logLine("Starting Client read thread");

    if (mConnectStatus) {
        al::setPaneString(mConnectStatus, "TxtSave", u"Connecting to Server.", 0);
        al::setPaneString(mConnectStatus, "TxtSaveSh", u"Connecting to Server.", 0);
        mConnectStatus->appear();
        al::startAction(mConnectStatus, "Loop", "Loop");
    }

    if (!startConnection()) {
        hk::diag::logLine("Failed to Connect to Server.");

        mSocket->signalReset();
        hk::diag::logLine("Client Read Thread ending.");

        if (mConnectStatus)
            mConnectStatus->end();

        return;
    }

    if (mConnectStatus)
        mConnectStatus->end();

    while (mIsConnectionActive) {
        HK_ABORT_UNLESS(mSocket != nullptr, "Client::mSocket was nullptr");
        auto curPacket = mSocket->tryGetPacket();

        if (curPacket) {
            if (curPacket->mType == PacketType::CLIENTINIT &&
                !applyInitPacket(*static_cast<InitPacket*>(curPacket)))
                mIsConnectionActive = false;

            queueEvent(curPacket);
        } else {
            hk::diag::logLine("SocketClient::tryGetPacket() returned nullptr! Errno: 0x%x",
                              mSocket->mSockErrno);
            break;
        }
    }

    auto* reset = new InitPacket;  // nobody is connected any more
    reset->mType = PacketType::CLIENTINIT;
    queueEvent(reset);

    mSocket->signalReset();
    hk::diag::logLine("Client Read Thread ending.");
}

namespace {
class SpinLock {
public:
    SpinLock(std::atomic_flag& flag) : mFlag(flag) {
        while (mFlag.test_and_set(std::memory_order_acquire))
            nn::os::YieldThread();
    }
    ~SpinLock() { mFlag.clear(std::memory_order_release); }

private:
    std::atomic_flag& mFlag;
};

// By its bits: -ffast-math removes comparisons with NaN and infinity
bool isInRange(f32 value, f32 max) {
    return (std::bit_cast<u32>(value) & 0x7FFFFFFF) <= std::bit_cast<u32>(max);
}

bool isValidPos(const sead::Vector3f& pos) {
    return isInRange(pos.x, 1000000.f) && isInRange(pos.y, 1000000.f) && isInRange(pos.z, 1000000.f);
}

bool isValidRot(const sead::Quatf& rot) {
    return isInRange(rot.x, 1.1f) && isInRange(rot.y, 1.1f) && isInRange(rot.z, 1.1f) &&
           isInRange(rot.w, 1.1f) &&
           rot.x * rot.x + rot.y * rot.y + rot.z * rot.z + rot.w * rot.w > 0.1f;
}
}  // namespace

/**
 * @brief Hands a packet to the game thread. Of a player's position and cap only the latest is kept, so that
 *        loading screens don't pile them up.
 */
void Client::queueEvent(Packet* packet) {
    Packet* unused = nullptr;
    {
        SpinLock lock(mEventLock);

        Packet* prev = nullptr;
        Packet* old = nullptr;
        if (packet->mType == PacketType::PLAYERINF || packet->mType == PacketType::HACKCAPINF) {
            for (old = mEventHead; old; prev = old, old = old->mNext) {
                if (old->mType == packet->mType && old->mUserID == packet->mUserID)
                    break;
            }
        }

        if (old) {
            packet->mNext = old->mNext;
            (prev ? prev->mNext : mEventHead) = packet;
            if (mEventTail == old)
                mEventTail = packet;
            unused = old;
        } else if (mEventCount < sMaxEvents) {
            packet->mNext = nullptr;
            (mEventTail ? mEventTail->mNext : mEventHead) = packet;
            mEventTail = packet;
            mEventCount++;
        } else {
            unused = packet;
        }
    }

    if (unused == packet)
        hk::diag::logLine("Event list is full, dropping a packet of type %hd", packet->mType);
    delete unused;
}

void Client::applyEvents() {
    Packet* packet;
    {
        SpinLock lock(mEventLock);
        packet = mEventHead;
        mEventHead = mEventTail = nullptr;
        mEventCount = 0;
    }

    while (packet) {
        Packet* next = packet->mNext;
        applyEvent(packet);
        delete packet;
        packet = next;
    }
}

void Client::applyEvent(Packet* packet) {
    switch (packet->mType) {
    case PacketType::CLIENTINIT:
        for (PuppetInfo* info : mPuppetInfoArr)
            resetPuppetInfo(info);
        mConnectCount = 0;
        mShouldStopRumble = true;
        queueCostumePacket();  // (now that we know what the server supports)
        break;
    case PacketType::PLAYERINF:
        updatePlayerInfo(static_cast<PlayerInf*>(packet));
        break;
    case PacketType::GAMEINF:
        updateGameInfo(static_cast<GameInf*>(packet));
        break;
    case PacketType::HACKCAPINF:
        updateHackCapInfo(static_cast<HackCapInf*>(packet));
        break;
    case PacketType::TAGINF:
        updateTagInfo(static_cast<TagInf*>(packet));
        break;
    case PacketType::PLAYERCON: {
        updatePlayerConnect(static_cast<PlayerConnect*>(packet));

        // Tell the new player about us
        if (lastGameInfPacket != emptyGameInfPacket) {
            lastGameInfPacket.mUserID = mUserID;
            mSocket->queuePacket(new (gHeap) GameInf(lastGameInfPacket));
        }

        lastPlayerInfPacket.mUserID = mUserID;
        mSocket->queuePacket(new (gHeap) PlayerInf(lastPlayerInfPacket));

        queueCostumePacket();

        if (GameModeManager::instance()->isActive())
            GameModeManager::instance()->getMode<GameModeBase>()->sendState();
        break;
    }
    case PacketType::COSTUMEINF:
        updateCostumeInfo(static_cast<CostumeInf*>(packet));
        break;
    case PacketType::SHINECOLL:
        updateShineInfo(static_cast<ShineCollect*>(packet));
        break;
    case PacketType::PLAYERDC:
        disconnectPlayer(static_cast<PlayerDC*>(packet));
        break;
    case PacketType::CHANGESTAGE:
        sendToStage(static_cast<ChangeStagePacket*>(packet));
        break;
    case PacketType::COINCOLLECTCOLL:
        updateCoinCollects(static_cast<CoinCollectCollect*>(packet));
        break;
    case PacketType::CHECKPOINTGET:
        updateCheckpoints(static_cast<CheckpointGet*>(packet));
        break;
    case PacketType::MOONROCKHIT:
        updateMoonRocks(static_cast<MoonRockHit*>(packet));
        break;
    case PacketType::GAMESTART:
        PlayerEventLog::addEvent(packet->mUserID, PlayerEventLog::START, "");
        break;
    default:
        break;
    }
}

/**
 * @brief Marks a slot as free, without anything of the player who had it.
 */
void Client::resetPuppetInfo(PuppetInfo* info) {
    info->isConnected = false;
    info->isInSameStage = false;
    info->scenarioNo = -1;
    info->stageName.clear();
    info->gameMode = -1;
    info->isCapThrow = false;

    info->isIt = false;
    info->seconds = 0;
    info->minutes = 0;
    info->freezeTagScore = 0;
    info->isFreezeTagRunner = true;
    info->isFreezeTagFreeze = false;
    info->isFreezeTagFallenOff = false;
}

/**
 * @brief The server doesn't want us (it is full, or we are banned): leave, and don't try again on our own.
 */
void Client::refuse() {
    hk::diag::logLine("The server refused us.");
    mIsRefused = true;
    mSocket->signalReset();
}

void Client::updateRefusedMessage() {
    constexpr s32 cFrames = 5 * 60;

    if (!mIsRefused || !mConnectStatus) {
        mRefusedMessageFrames = 0;
        return;
    }

    // (the read thread closes its own message when it ends)
    if (mRefusedMessageFrames > cFrames || !isThreadDone())
        return;

    if (mRefusedMessageFrames == 0) {
        al::setPaneString(mConnectStatus, "TxtSave", u"Server is full or refused you.", 0);
        al::setPaneString(mConnectStatus, "TxtSaveSh", u"Server is full or refused you.", 0);
        mConnectStatus->appear();
        al::startAction(mConnectStatus, "Loop", "Loop");
    } else if (mRefusedMessageFrames == cFrames) {
        mConnectStatus->end();
    }
    mRefusedMessageFrames++;
}

void Client::sendPlayerInfPacket(const PlayerActorBase* playerBase, bool isYukimaru) {
    sead::ScopedCurrentHeapSetter setter(gHeap);
    if (!sInstance) {
        hk::diag::logLine("Static Instance is Null!");
        return;
    }

    if (!playerBase) {
        hk::diag::logLine("Error: Null Player Reference");
        return;
    }

    auto packet = new PlayerInf;
    packet->mUserID = sInstance->mUserID;

    packet->playerPos = al::getTrans(playerBase);

    al::calcQuat(&packet->playerRot, playerBase);

    if (!isYukimaru) {
        PlayerActorHakoniwa* player = (PlayerActorHakoniwa*)playerBase;

        for (size_t i = 0; i < 6; i++) {
            packet->animBlendWeights[i] = player->mAnimator->getBlendWeight(i);
        }

        const char* hackName = player->mHackKeeper->getCurrentHackName();

        if (hackName != nullptr) {
            sInstance->isClientCaptured = true;

            const char* actName = al::getActionName(player->mHackKeeper->mHackActor);

            if (actName) {
                packet->actName = PlayerAnims::FindType(actName);
                packet->subActName = PlayerAnims::Type::Unknown;
            } else {
                packet->actName = PlayerAnims::Type::Unknown;
                packet->subActName = PlayerAnims::Type::Unknown;
            }
        } else {
            packet->actName = PlayerAnims::FindType(player->mAnimator->mAnimFrameCtrl->getActionName());
            packet->subActName = PlayerAnims::FindType(player->mAnimator->mCurSubAnim.cstr());

            sInstance->isClientCaptured = false;
        }

    } else {
        // TODO: implement YukimaruRacePlayer syncing

        for (size_t i = 0; i < 6; i++) {
            packet->animBlendWeights[i] = 0;
        }

        sInstance->isClientCaptured = false;

        packet->actName = PlayerAnims::Type::Unknown;
        packet->subActName = PlayerAnims::Type::Unknown;
    }

    if (sInstance->lastPlayerInfPacket != *packet) {
        sInstance->lastPlayerInfPacket = *packet;
        sInstance->mSocket->queuePacket(packet);
    } else {
        delete packet;
    }
}

/**
 * @brief sends info related to player's cap actor to server
 *
 * @param hackCap pointer to cap actor, used to get translation, animation, and state info
 */
void Client::sendHackCapInfPacket(const HackCap* hackCap) {
    if (!sInstance) {
        hk::diag::logLine("Static Instance is Null!");
        return;
    }

    bool isFlying = hackCap->isFlying();

    if (isFlying) {
        auto packet = new (gHeap) HackCapInf;
        packet->mUserID = sInstance->mUserID;
        packet->capPos = al::getTrans(hackCap);

        packet->isCapVisible = isFlying;

        packet->capJointRot.x = hackCap->mJointKeeper->mJointRot.x;
        packet->capJointRot.y = hackCap->mJointKeeper->mJointRot.y;
        packet->capJointRot.z = hackCap->mJointKeeper->mJointRot.z;
        packet->capJointRot.w = hackCap->mJointKeeper->mSkew;
        packet->capRot = al::getQuat(hackCap);

        packet->capAnim = al::getActionName(hackCap);

        sInstance->mSocket->queuePacket(packet);

        sInstance->isSentHackInf = true;

    } else if (sInstance->isSentHackInf) {
        auto packet = new (gHeap) HackCapInf;
        packet->mUserID = sInstance->mUserID;
        packet->isCapVisible = false;
        packet->capPos = sead::Vector3f::zero;
        packet->capJointRot = sead::Quatf::unit;
        packet->capRot = sead::Quatf::unit;
        sInstance->mSocket->queuePacket(packet);
        sInstance->isSentHackInf = false;
    }
}

static s8 getWireGameMode() {
    GameModeManager* manager = GameModeManager::instance();
    return manager->isActive() ? s8(manager->getGameMode()) + 1 : -1;
}

/**
 * @brief Sends both stage info and player 2D info to the server.
 * @param player
 * @param holder
 */
void Client::sendGameInfPacket(const PlayerActorHakoniwa* player, GameDataHolderAccessor holder) {
    if (!sInstance) {
        hk::diag::logLine("Static Instance is Null!");
        return;
    }

    auto packet = new (gHeap) GameInf;
    packet->mUserID = sInstance->mUserID;

    if (player) {
        packet->is2D = player->mDimensionKeeper->mIs2D;
    } else {
        packet->is2D = false;
    }

    packet->scenarioNo = holder.mData->getGameDataFile()->getScenarioNo();

    packet->stageName = GameDataFunction::getCurrentStageName(holder);

    packet->gameMode = getWireGameMode();

    if (*packet != sInstance->lastGameInfPacket) {
        sInstance->lastGameInfPacket = *packet;
        sInstance->mSocket->queuePacket(packet);
    } else
        delete packet;
}

/**
 * @brief Sends only stage info to the server.
 * @param holder
 */
void Client::sendGameInfPacket(GameDataHolderAccessor holder) {
    if (!sInstance) {
        hk::diag::logLine("Static Instance is Null!");
        return;
    }

    auto packet = new (gHeap) GameInf;
    packet->mUserID = sInstance->mUserID;

    packet->is2D = false;

    packet->scenarioNo = holder.mData->getGameDataFile()->getScenarioNo();

    packet->stageName = GameDataFunction::getCurrentStageName(holder);

    packet->gameMode = getWireGameMode();

    sInstance->lastGameInfPacket = *packet;

    sInstance->mSocket->queuePacket(packet);
}

/**
 * @brief Sends costume info packet.
 * @param body
 * @param cap
 */
void Client::sendCostumeInfPacket(const char* body, const char* cap) {
    if (!sInstance) {
        hk::diag::logLine("Static Instance is Null!");
        return;
    }

    sInstance->lastCostumeInfPacket.bodyModel = body;
    sInstance->lastCostumeInfPacket.capModel = cap;
    sInstance->queueCostumePacket();
}

void Client::queueCostumePacket() {
    if (lastCostumeInfPacket.bodyModel.isEmpty())
        return;

    auto packet = new (gHeap) CostumeInf(lastCostumeInfPacket);
    packet->mUserID = mUserID;
    if (!isServerFeature(Handshake::FEATURE_GAME_141)) {
        if (isCostume141(packet->bodyModel.cstr()))
            packet->bodyModel = "Mario";
        if (isCostume141(packet->capModel.cstr()))
            packet->capModel = "Mario";
    }
    mSocket->queuePacket(packet);
}

/**
 * @brief Sends capture info packet.
 * @param player
 */
/*void Client::sendCaptureInfPacket(const PlayerActorHakoniwa* player) {
    if (!sInstance) {
        hk::diag::logLine("Static Instance is Null!");
        return;
    }

    if (sInstance->isClientCaptured && !sInstance->isSentCaptureInf) {
        auto packet = new (gHeap) CaptureInf;
        packet->mUserID = sInstance->mUserID;
        packet->hackName = tryConvertName(player->mHackKeeper->getCurrentHackName());
        sInstance->mSocket->queuePacket(packet);
        sInstance->isSentCaptureInf = true;
    } else if (!sInstance->isClientCaptured && sInstance->isSentCaptureInf) {
        auto packet = new (gHeap) CaptureInf;
        packet->mUserID = sInstance->mUserID;
        packet->hackName.clear();
        sInstance->mSocket->queuePacket(packet);
        sInstance->isSentCaptureInf = false;
    }
}*/

/**
 * @brief Sends shine collect packet.
 * @param shineID
 */
void Client::sendShineCollectPacket(int shineID) {
    if (!sInstance) {
        hk::diag::logLine("Static Instance is Null!");
        return;
    }

    if (sInstance->lastCollectedShine != shineID) {
        auto packet = new (gHeap) ShineCollect;
        packet->mUserID = sInstance->mUserID;
        packet->shineId = shineID;

        sInstance->lastCollectedShine = shineID;

        sInstance->mSocket->queuePacket(packet);
    }
}

/**
 * @brief Sends coin collect packet.
 * @param placeID
 * @param worldID
 * @param stage
 */
void Client::sendCoinCollectCollectPacket(const char* placeID, int worldID, const char* stage) {
    if (!sInstance) {
        hk::diag::logLine("Static Instance is Null!");
        return;
    }

    auto packet = new (gHeap) CoinCollectCollect;
    packet->mUserID = sInstance->mUserID;
    packet->placeID = placeID;
    packet->worldID = worldID;
    packet->stage = stage;

    sInstance->mSocket->queuePacket(packet);
}

/**
 * @brief Sends checkpoint get packet.
 * @param objId
 */
void Client::sendCheckpointGetPacket(const char* objId) {
    if (!sInstance) {
        hk::diag::logLine("Static Instance is Null!");
        return;
    }

    auto packet = new (gHeap) CheckpointGet;
    packet->mUserID = sInstance->mUserID;
    packet->objId = objId;

    sInstance->mSocket->queuePacket(packet);
}

/**
 * @brief Sends moon rock hit packet.
 * @param worldid
 */

void Client::sendMoonRockHitPacket(int worldId) {
    if (!sInstance) {
        hk::diag::logLine("Static Instance is Null!");
        return;
    }

    auto packet = new (gHeap) MoonRockHit;
    packet->mUserID = sInstance->mUserID;
    packet->worldId = worldId;

    sInstance->mSocket->queuePacket(packet);
}

/**
 * @brief Sends game start packet.
 */
void Client::sendGameStartPacket() {
    if (!sInstance) {
        hk::diag::logLine("Static Instance is Null!");
        return;
    }

    auto packet = new (gHeap) GameStart;
    packet->mUserID = sInstance->mUserID;

    sInstance->mSocket->queuePacket(packet);
}

/**
 * @brief Sends our state in the current gamemode. What the values mean is up to the mode (TagInf.h).
 */
void Client::sendTagInfPacket(u8 type, u8 state, u8 detail, u16 value) {
    if (!sInstance)
        return;

    auto packet = new (gHeap) TagInf;
    packet->mUserID = sInstance->mUserID;
    packet->type = type;
    packet->state = state;
    packet->detail = detail;
    packet->value = value;

    sInstance->mSocket->queuePacket(packet);
}

/**
 * @brief Gives a gamemode packet to the current mode, if it is meant for it.
 */
void Client::updateTagInfo(TagInf* packet) {
    GameModeManager* manager = GameModeManager::instance();
    auto* mode = manager->getMode<GameModeBase>();
    if (!mode || !packet->isForMode(s32(manager->getGameMode())))
        return;

    // Server commands (tag time, tag seeking...) are about ourselves
    if (packet->mUserID == mUserID) {
        mode->receiveTag(*packet, nullptr);
        return;
    }

    if (PuppetInfo* info = findPuppetInfo(packet->mUserID, false))
        mode->receiveTag(*packet, info);
}

/**
 * @brief Updates player info from packet.
 * @param packet
 */
void Client::updatePlayerInfo(PlayerInf* packet) {
    if (!packet)
        return;

    PuppetInfo* curInfo = findPuppetInfo(packet->mUserID, false);

    if (!curInfo)
        return;

    if (!curInfo->isConnected)
        curInfo->isConnected = true;

    if (isValidPos(packet->playerPos))
        curInfo->playerPos = packet->playerPos;

    if (isValidRot(packet->playerRot))
        curInfo->playerRot = packet->playerRot;

    if (packet->actName != PlayerAnims::Type::Unknown) {
        curInfo->curAnimStr = PlayerAnims::FindStr(packet->actName);
        if (curInfo->curAnimStr.isEmpty())
            hk::diag::logLine("[ERROR] %s: actName was out of bounds: %d", __func__, packet->actName);
    } else {
        curInfo->curAnimStr = "Wait";
    }

    if (packet->subActName != PlayerAnims::Type::Unknown) {
        curInfo->curSubAnimStr = PlayerAnims::FindStr(packet->subActName);
        if (curInfo->curSubAnimStr.isEmpty())
            hk::diag::logLine("[ERROR] %s: subActName was out of bounds: %d", __func__, packet->subActName);
    } else {
        curInfo->curSubAnimStr.clear();
    }

    curInfo->curAnim = packet->actName;
    curInfo->curSubAnim = packet->subActName;

    for (size_t i = 0; i < 6; i++) {
        if (isInRange(packet->animBlendWeights[i], 1.f) && packet->animBlendWeights[i] >= 0.f) {
            curInfo->blendWeights[i] = packet->animBlendWeights[i];
        }
    }

    if (!curInfo->isCapThrow) {
        curInfo->capPos = curInfo->playerPos;
    }
}

/**
 * @brief Updates hack cap info from packet.
 * @param packet
 */
void Client::updateHackCapInfo(HackCapInf* packet) {
    if (!packet)
        return;

    PuppetInfo* curInfo = findPuppetInfo(packet->mUserID, false);
    if (!curInfo)
        return;

    if (isValidPos(packet->capPos))
        curInfo->capPos = packet->capPos;
    // (degrees and a skew, not a rotation)
    const sead::Quatf& joint = packet->capJointRot;
    if (isInRange(joint.x, 1000000.f) && isInRange(joint.y, 1000000.f) && isInRange(joint.z, 1000000.f) &&
        isInRange(joint.w, 1000000.f))
        curInfo->capRot = joint;
    if (isValidRot(packet->capRot))
        curInfo->capQuat = packet->capRot;
    curInfo->isCapThrow = packet->isCapVisible;
    curInfo->capAnim = packet->capAnim;
}

/**
 * @brief Updates capture info from packet.
 * @param packet
 */
/*void Client::updateCaptureInfo(CaptureInf* packet) {
    if (!packet)
        return;

    PuppetInfo* curInfo = findPuppetInfo(packet->mUserID, false);

    if (!curInfo)
        return;

    curInfo->isCaptured = packet->hackName.calcLength() > 0;

    if (curInfo->isCaptured)
        curInfo->curHack = packet->hackName;
}*/

/**
 * @brief Updates costume info from packet.
 * @param packet
 */
void Client::updateCostumeInfo(CostumeInf* packet) {
    if (!packet)
        return;

    PuppetInfo* curInfo = findPuppetInfo(packet->mUserID, false);

    if (!curInfo)
        return;

    curInfo->costumeBody = packet->bodyModel;
    curInfo->costumeHead = packet->capModel;
}

void Client::updateShineInfo(ShineCollect* packet) {
    if (packet->shineId < 0 || collectedShineCount >= curCollectedShines.size() ||
        isShineCollected(packet->shineId))
        return;

    const char* message;
    if (packet->shineId >= 2000 && packet->shineId <= 2060) {
        message = PlayerEventLog::getAchievementMessage(toadetteMoons[packet->shineId - 2000]);
    } else {
        GameDataFile::HintInfo* hintInfo =
            CustomGameDataFunction::getHintInfoByUniqueID(mHolder, packet->shineId);
        if (!hintInfo)  // not a moon of this game version
            return;
        message = PlayerEventLog::getShineMessage(hintInfo->stageName, hintInfo->objId);
    }

    curCollectedShines[collectedShineCount++] = packet->shineId;
    PlayerEventLog::addEvent(packet->mUserID, PlayerEventLog::SHINE, message);
}

/**
 * @brief Updates player connect info from packet.
 * @param packet
 */
void Client::updatePlayerConnect(PlayerConnect* packet) {
    if (!packet)
        return;

    PuppetInfo* curInfo = findPuppetInfo(packet->mUserID, true);

    if (!curInfo) {
        return;
    }

    if (curInfo->isConnected) {
        hk::diag::logLine("Info is already being used by another connected player!");
        packet->mUserID.print("Connection ID");
        curInfo->playerID.print("Target Info");

    } else {
        packet->mUserID.print("Player Connected! ID");

        curInfo->playerID = packet->mUserID;
        curInfo->isConnected = true;
        curInfo->puppetName = packet->clientName;

        mConnectCount++;

        PlayerEventLog::addEvent(packet->mUserID, PlayerEventLog::CONNECT, "");
    }
}

/**
 * @brief Updates game info from packet, and handles scenario sync.
 * @param packet
 */
void Client::updateGameInfo(GameInf* packet) {
    if (!packet)
        return;

    PuppetInfo* curInfo = findPuppetInfo(packet->mUserID, false);

    if (!curInfo)
        return;

    if (curInfo->isConnected) {
        curInfo->scenarioNo = packet->scenarioNo;

        if (!packet->stageName.isEmpty() && packet->stageName.calcLength() > 3)
            curInfo->stageName = packet->stageName;

        curInfo->is2D = packet->is2D;
        curInfo->gameMode = packet->gameMode;
    }
}

/**
 * @brief Sends the player to a new stage as directed by a ChangeStagePacket.
 * @param packet
 */
void Client::sendToStage(ChangeStagePacket* packet) {
    if (!packet)
        return;

    // Servers get rid of full or banned clients with a stage that doesn't exist, which crashes the game
    if (!al::isExistFile(sead::FormatFixedSafeString<0x80>("StageData/%sMap.szs", packet->changeStage.cstr()))) {
        refuse();
        return;
    }

    GameDataHolderWriter accessor(mHolder);

    hk::diag::logLine("Sending Player to %s at Entrance %s in Scenario %d", packet->changeStage.cstr(),
                      packet->changeID.cstr(), packet->scenarioNo);

    ChangeStageInfo info(accessor.mData, packet->changeID.cstr(), packet->changeStage.cstr(), false,
                         packet->scenarioNo,
                         static_cast<ChangeStageInfo::SubScenarioType>(packet->subScenarioType));
    info.setWipeType("FadeBlack");
    GameDataFunction::tryChangeNextStage(accessor, &info);
}

/**
 * @brief Handles a player disconnect packet.
 * @param packet
 */
void Client::disconnectPlayer(PlayerDC* packet) {
    if (!packet)
        return;

    PuppetInfo* curInfo = findPuppetInfo(packet->mUserID, false);

    if (!curInfo || !curInfo->isConnected) {
        return;
    }

    resetPuppetInfo(curInfo);

    mConnectCount--;
    mShouldStopRumble = true;

    PlayerEventLog::addEvent(packet->mUserID, PlayerEventLog::DISCONNECT, "");
}

/**
 * @brief Checks if a shine has already been collected this session.
 * @param shineId
 */
bool Client::isShineCollected(int shineId) {
    for (size_t i = 0; i < curCollectedShines.size(); i++) {
        if (curCollectedShines[i] >= 0) {
            if (curCollectedShines[i] == shineId) {
                return true;
            }
        }
    }

    return false;
}

/**
 * @brief Finds a PuppetInfo slot by user ID.
 * @param id
 * @param isFindAvailable if true, returns first free slot when no match found
 */
PuppetInfo* Client::findPuppetInfo(const nn::account::Uid& id, bool isFindAvailable) {
    if (!sInstance)
        return nullptr;

    PuppetInfo* firstAvailable = nullptr;

    for (s32 i = 0; i < getMaxPlayerCount() - 1; i++) {
        PuppetInfo* curInfo = sInstance->mPuppetInfoArr[i];

        if (curInfo->playerID == id) {
            return curInfo;
        } else if (isFindAvailable && !firstAvailable && !curInfo->isConnected) {
            firstAvailable = curInfo;
        }
    }

    // if (!firstAvailable) {
    //     hk::diag::logLine("Unable to find Assigned Puppet for Player!");
    //     id.print("User ID");
    // }

    return firstAvailable;
}

/**
 * @brief Sets the current stage name and scenario number, and updates the puppet holder.
 * @param holder
 */
void Client::setStageInfo(HakoniwaSequence* sequence) {
    if (sInstance) {
        sInstance->mCurStageScene = (StageScene*)sequence->mCurrentScene;
        sInstance->mStageName = sequence->mStageName;
        sInstance->mScenario = sInstance->mHolder->getGameDataFile()->getScenarioNo();

        sInstance->mPuppetHolder->setStageInfo(sInstance->mStageName.cstr(), sInstance->mScenario);
    }
}

bool Client::tryAddPuppet(PuppetActor* puppet) {
    if (sInstance) {
        return sInstance->mPuppetHolder->tryRegisterPuppet(puppet);
    } else {
        return false;
    }
}

PuppetActor* Client::getPuppet(int idx) {
    if (sInstance) {
        return sInstance->mPuppetHolder->getPuppetActor(idx);
    } else {
        return nullptr;
    }
}

PuppetInfo* Client::getLatestInfo() {
    if (sInstance) {
        return Client::getPuppetInfo(sInstance->mPuppetHolder->getSize() - 1);
    } else {
        return nullptr;
    }
}

PuppetInfo* Client::getPuppetInfo(int idx) {
    if (!sInstance || idx < 0 || idx >= MAXPUPINDEX)
        return nullptr;
    return sInstance->mPuppetInfoArr[idx];
}

void Client::resetCollectedShines() {
    collectedShineCount = 0;
    curCollectedShines.fill(-1);
}

bool Client::isNeedUpdateShines() {
    return sInstance ? sInstance->collectedShineCount > 0 : false;
}

struct storyShine {
    s32 uid;
    s32 worldId;
    const char* homeStage;
    s32 scenario;
};

struct moonRock {
    s32 worldId;
    s32 scenario;
};

inline constexpr storyShine scenarioSyncList[16] = {
    {218, 1, "WaterfallWorldHomeStage", 2},  {495, 2, "SandWorldHomeStage", 2},
    {560, 2, "SandWorldHomeStage", 3},       {130, 3, "ForestWorldHomeStage", 2},
    {181, 3, "ForestWorldHomeStage", 3},     {424, 4, "LakeWorldHomeStage", 2},
    {37, 7, "CityWorldHomeStage", 2},        {95, 7, "CityWorldHomeStage", 4},
    {437, 8, "SeaWorldHomeStage", 2},        {1020, 9, "SnowWorldHomeStage", 2},
    {292, 10, "LavaWorldHomeStage", 2},      {290, 10, "LavaWorldHomeStage", 3},
    {795, 11, "BossRaidWorldHomeStage", 2},  {332, 12, "SkyWorldHomeStage", 2},
    {1055, 15, "Special1WorldHomeStage", 2}, {1061, 16, "Special2WorldHomeStage", 2}};

inline constexpr s32 moonRockScenarios[14] = {4, 4, 5, 5, 4, 4, 4, 8, 4, 4, 8, 4, 4, 3};

void Client::updateMoonRocks(MoonRockHit* packet) {
    if (packet->worldId < 0 || packet->worldId >= SNumMoonRocks)
        return;

    PlayerEventLog::addEvent(packet->mUserID, PlayerEventLog::MOONROCK, worldNames[packet->worldId]);

    if (!GameDataFunction::isGameClear(mHolder)) {
        mPendingMoonRocks[packet->worldId] = true;
        return;
    }

    GameDataFile* gdf = Client::instance()->getHolder()->getGameDataFile();

    if (!gdf) {
        hk::diag::logLine("hitOneMoonRock: GameDataFile null, dropping");
        return;
    }

    // sub scenarios like kfr are reflected in getScenarioNo but not in the scenario array; dont wanna warp
    // someone out of kfr
    bool isSubScenario = gdf->getScenarioNumArr()[packet->worldId] != gdf->getScenarioNo();
    // dont warp if youre already in the scenario
    bool isAlreadyMoonRock = gdf->getScenarioNumArr()[packet->worldId] == moonRockScenarios[packet->worldId];

    gdf->getScenarioNumArr()[packet->worldId] = moonRockScenarios[packet->worldId];

    if (!isSubScenario && !isAlreadyMoonRock &&
        al::isEqualString(homeStageNames[packet->worldId], gdf->getStageNameCurrent())) {
        ChangeStageInfo info(Client::instance()->getHolder(), "MoonRock", gdf->getStageNameCurrent());
        info.mWipeType = "FadeWhite";
        GameDataFunction::tryChangeNextStage(gdf->getGameDataHolder(), &info);
    }
}

void Client::saveMoonRocks(al::ByamlWriter* writer) {
    writer->pushHash("ScenarioSyncMoonRockData");

    for (s32 i = 0; i < SNumMoonRocks; i++) {
        writer->addBool(mPendingMoonRocks[i]);
    }

    writer->pop();
}

void Client::readMoonRocks(const al::ByamlIter& save) {
    al::ByamlIter moonRockIter;
    if (al::tryGetByamlIterByKey(&moonRockIter, save, "ScenarioSyncMoonRockData")) {
        for (s32 i = 0; i < SNumMoonRocks; i++) {
            mPendingMoonRocks[i] = false;
            moonRockIter.tryGetBoolByIndex(&mPendingMoonRocks[i], i);
        }
    }
}

/**
 * @brief Processes all pending collected shines on the game thread.
 *        Must only be called when mCurStageScene is valid.
 */
void Client::updateShines() {
    if (!sInstance) {
        hk::diag::logLine("Client Null!");
        return;
    }

    if (!(sInstance->mCurStageScene && gIsSceneAlive)) {
        hk::diag::logLine("updateShines: scene not ready, skipping");
        return;
    }

    // skip shine sync if player is in cap kingdom scenario zero (very start of the game)
    if (sInstance->mStageName == "CapWorldHomeStage" &&
        (sInstance->mScenario == 0 || sInstance->mScenario == 1)) {
        return;
    }

    GameDataHolderAccessor accessor = sInstance->mHolder;

    for (size_t i = 0; i < sInstance->getCollectedShinesCount(); i++) {
        int shineID = sInstance->getShineID(i);

        if (shineID < 0)
            continue;

        hk::diag::logLine("Shine UID: %d", shineID);

        for (const storyShine& shine : scenarioSyncList) {
            if (shine.uid == shineID) {
                s32& scenarioNum =
                    Client::instance()->getHolder()->getGameDataFile()->getScenarioNumArr()[shine.worldId];

                if (scenarioNum < shine.scenario) {
                    bool isSubScenario = scenarioNum != accessor->getGameDataFile()->getScenarioNo();

                    scenarioNum = shine.scenario;

                    if (!isSubScenario &&
                        al::isEqualString(shine.homeStage, GameDataFunction::getCurrentStageName(accessor))) {
                        ChangeStageInfo info(accessor, "start",
                                             GameDataFunction::getCurrentStageName(accessor));
                        info.mWipeType = "FadeWhite";
                        // avoid setting mIsStageChanging because we want to allow checkpoint warps to
                        // override the scenario sync warp. this is why we aren't using
                        // GameDataFunction::tryChangeNextStage()
                        if (!accessor->mIsStageChanging) {
                            accessor->getGameDataFile()->changeNextStage(&info, 0);
                            accessor->resetLocationName();
                        }
                    }
                }

                break;
            }
        }

        if (shineID >= 2000 && shineID <= 2060) {
            if (!rs::checkGetAchievement(sInstance->mCurStageScene, toadetteMoons[shineID - 2000])) {
                sInstance->getHolder()->getGameDataFile()->getAchievement(toadetteMoons[shineID - 2000]);
            }
            continue;
        }

        GameDataFile::HintInfo* shineInfo = CustomGameDataFunction::getHintInfoByUniqueID(accessor, shineID);

        if (shineInfo) {
            if (!GameDataFunction::isGotShine(accessor, shineInfo->stageName.cstr(),
                                              shineInfo->objId.cstr())) {
                Shine* stageShine = findStageShine(shineID);

                if (stageShine) {
                    if (al::isDead(stageShine)) {
                        stageShine->makeActorAlive();
                    }

                    stageShine->getDirect();
                    stageShine->onSwitchGet();
                }

                accessor->getGameDataFile()->setGotShine(shineInfo);
            }
        }
    }

    sInstance->resetCollectedShines();
    sInstance->mCurStageScene->stageSceneLayout->startShineCountAnim(false);
    sInstance->mCurStageScene->stageSceneLayout->updateCounterParts();
}

/**
 * @brief Core logic for applying a received coin collect to game state and killing the actor.
 *
 * @param placeID placement ID string of the coin collect
 * @param worldID world ID
 * @param stage   stage name string
 */
void Client::applyOneCoinCollect(const char* placeID, int worldID, const char* stage) {
    al::PlacementId pid(placeID, nullptr, nullptr);
    GameDataFile* gdf = sInstance->getHolder()->getGameDataFile();
    if (!gdf) {
        hk::diag::logLine("applyOneCoinCollect: GameDataFile null, dropping");
        return;
    }

    gdf->customAddCoinCollect(&pid, worldID, stage);

    if (gdf->isGotCoinCollect(&pid)) {
        for (s32 i = 0; i < sInstance->mCoinCollectArray.size(); i++) {
            if (sInstance->mCoinCollectArray[i] && sInstance->mCoinCollectArray[i]->mPlacementId &&
                sInstance->mCoinCollectArray[i]->mPlacementId->isEqual(pid)) {
                sInstance->mCoinCollectArray[i]->makeActorDead();
                return;
            }
        }
        for (s32 i = 0; i < sInstance->mCoinCollect2DArray.size(); i++) {
            if (sInstance->mCoinCollect2DArray[i] && sInstance->mCoinCollect2DArray[i]->mPlacementId &&
                sInstance->mCoinCollect2DArray[i]->mPlacementId->isEqual(pid)) {
                sInstance->mCoinCollect2DArray[i]->makeActorDead();
                return;
            }
        }
    }
}

void Client::updateCoinCollects(CoinCollectCollect* packet) {
    if (packet->worldID < 0 || packet->worldID >= hk::util::arraySize(worldNames))
        return;

    PlayerEventLog::addEvent(packet->mUserID, PlayerEventLog::PURPLE, worldNames[packet->worldID]);
    applyOneCoinCollect(packet->placeID.cstr(), packet->worldID, packet->stage.cstr());
}

/**
 * @brief Core logic for marking a checkpoint as collected and warpable when a checkpoint get packet is
 * received from the read thread.
 *
 * @param objId
 */
void Client::getOneCheckpoint(const char* objId) {
    GameDataFile* gdf = sInstance->getHolder()->getGameDataFile();

    if (!gdf) {
        hk::diag::logLine("updateCheckpoints: GameDataFile null, dropping");
        return;
    }
    al::PlacementId placeId(objId, nullptr, nullptr);
    UniqObjInfo* info = gdf->customSetCheckpointId(&placeId);
    if (info && al::isEqualString(info->getStageName(), sInstance->mStageName.cstr())) {
        CheckpointFlag* checkpoint = rs::tryFindCheckpointFlag(sInstance->mCurStageScene, objId);
        if (checkpoint) {
            al::startHitReaction(checkpoint, "取得");
            al::startAction(checkpoint, "Get");
            rs::requestHideCheckpointFlagBalloon(checkpoint);
            checkpoint->getCheckpoint();
            checkpoint->setAfter();
        }
    }
}

void Client::updateCheckpoints(CheckpointGet* packet) {
    PlayerEventLog::addEvent(packet->mUserID, PlayerEventLog::CHECKPOINT,
                             PlayerEventLog::getCheckpointMessage(packet->objId));
    getOneCheckpoint(packet->objId.cstr());
}

/**
 * @brief Main per-frame update. Runs on the game thread.
 */
void Client::update() {
    if (!sInstance)
        return;

    if (sInstance->mCurStageScene && gIsSceneAlive)
        sInstance->applyEvents();

    sInstance->updateRefusedMessage();
    sInstance->mPuppetHolder->update();

    if (isNeedUpdateShines())
        updateShines();

    // Moon rocks that others hit before we had beaten the game
    if (GameDataFunction::isGameClear(sInstance->mHolder)) {
        for (s32 i = 0; i < SNumMoonRocks; i++) {
            if (sInstance->mPendingMoonRocks[i]) {
                sInstance->mHolder->getGameDataFile()->getScenarioNumArr()[i] = moonRockScenarios[i];
                sInstance->mPendingMoonRocks[i] = false;
            }
        }
    }
}

/**
 * @brief Clears puppet, shine, and coin collect arrays. Called on scene exit.
 */
void Client::clearArrays() {
    if (sInstance) {
        sInstance->mPuppetHolder->clearPuppets();
        sInstance->mShineArray.clear();
        sInstance->mCoinCollectArray.clear();
        sInstance->mCoinCollect2DArray.clear();
    }
}

/*void Client::setNeedUpdateHealthCoins(bool value) {
    if (!sInstance) {
        return;
    }

    sInstance->mNeedsUpdateHealthCoins = value;
}

void Client::updateHealthCoins(HealthCoins* packet) {
    if (!sInstance) {
        return;
    }

    sInstance->mHealth = packet->health;
    sInstance->mCoins = packet->coins;
    sInstance->isKids = packet->isKids;
    sInstance->mNeedsUpdateHealthCoins = true;
}*/

Keyboard* Client::getKeyboard() {
    if (sInstance) {
        return sInstance->mKeyboard;
    }
    return nullptr;
}

const char* Client::getCurrentIP() {
    if (sInstance) {
        return sInstance->mServerIP.cstr();
    }
    return nullptr;
}

const int Client::getCurrentPort() {
    if (sInstance) {
        return sInstance->mServerPort;
    }
    return -1;
}

bool Client::hasServerChanged() {
    if (!sInstance) {
        return false;
    }
    hk::diag::logLine("client port: %d\n socket port: %d\n client ip: %s\n socket ip: %s", getCurrentPort(),
                      sInstance->mSocket->getPort(), getCurrentIP(), sInstance->mSocket->getIP());
    return (getCurrentPort() != sInstance->mSocket->getPort() ||
            !al::isEqualString(getCurrentIP(), sInstance->mSocket->getIP()));
}

void Client::setLastUsedIP(const char* ip) {
    if (sInstance) {
        sInstance->mServerIP = ip;
    }
}

void Client::setLastUsedPort(const int port) {
    if (sInstance) {
        sInstance->mServerPort = port;
    }
}

bool Client::tryRegisterShine(Shine* shine) {
    if (sInstance) {
        if (!sInstance->mShineArray.isFull()) {
            if (!shine->isGot()) {
                sInstance->mShineArray.pushBack(shine);
                return true;
            }
        }
    }
    return false;
}

void Client::tryRegisterCoinCollect(CoinCollect* coin) {
    if (sInstance) {
        if (!sInstance->mCoinCollectArray.isFull()) {
            sInstance->mCoinCollectArray.pushBack(coin);
        }
    }
}

void Client::tryRegisterCoinCollect2D(CoinCollect2D* coin) {
    if (sInstance) {
        if (!sInstance->mCoinCollect2DArray.isFull()) {
            sInstance->mCoinCollect2DArray.pushBack(coin);
        }
    }
}

Shine* Client::findStageShine(int shineID) {
    if (sInstance) {
        for (int i = 0; i < sInstance->mShineArray.size(); i++) {
            Shine* curShine = sInstance->mShineArray[i];

            if (curShine) {
                auto hintInfo = CustomGameDataFunction::getHintInfoByIndex(curShine, curShine->mShineIdx);

                if (hintInfo->uniqueId == shineID) {
                    return curShine;
                }
            }
        }
    }
    return nullptr;
}
