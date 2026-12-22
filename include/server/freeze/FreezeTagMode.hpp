#pragma once

#include "game/Player/PlayerActorBase.h"
#include "game/Player/PlayerActorHakoniwa.h"
#include "game/Sequence/HakoniwaSequence.h"


#include "layouts/FreezeTagIcon.h"
#include "puppets/PuppetInfo.h"
#include "server/freeze/FreezeHintArrow.h"
#include "server/freeze/FreezePlayerBlock.h"
#include "server/freeze/FreezeTagInfo.h"
#include "server/freeze/FreezeTagScore.hpp"
#include "server/gamemode/GameModeBase.hpp"
#include "server/gamemode/GameModeTimer.hpp"
#include "server/gamemode/SpectateCam.hpp"

namespace al {
class WipeHolder;
}

enum FreezeUpdateType : u8 {  // Type of packets to send between players
    PLAYER = 1 << 0,
    ROUNDSTART = 1 << 1,
    ROUNDCANCEL = 1 << 2,
    FALLOFF = 1 << 3
};

enum FreezePostProcessingType : u8 {  // Snapshot mode post processing state
    PPDISABLED = 0,
    PPFROZEN = 1,
    PPENDGAMELOSE = 2,
    PPENDGAMEWIN = 3
};

class FreezeTagMode : public GameModeBase {
public:
    FreezeTagMode(const char* name);

    void init(const GameModeInitInfo& info) override;

    void begin() override;
    void update() override;
    void end() override;

    void sendState() override { sendUpdate(FreezeUpdateType::PLAYER); }
    void receiveTag(const TagInf& packet, PuppetInfo* info) override;
    bool isNameTagVisible(const PuppetInfo& info) const override {
        return mInfo->mIsPlayerRunner == info.isFreezeTagRunner;
    }
    void setCameraTicket(al::CameraTicket* ticket) override { mSpectateCam.init(ticket); }

    void debugMenuControls() override;

    bool isEndgameActive() const { return mIsEndgameActive; }  // While the WIPEOUT message is on screen
    PlayerActorHakoniwa* getPlayerActorHakoniwa();  // Returns nullptr if the player is not a PlayerActorHakoniwa

    bool tryStartRecoveryEvent(bool isEndgame);  // Returns player to a chaser's position or last stood
                                                 // position, unless endgame variant
    void setWipeHolder(al::WipeHolder* wipe) { mWipeHolder = wipe; }  // Used in the recovery event

    // Set in the mod menu
    static inline bool sIsHostMode = false;
    static inline u8 sRoundLength = 10;  // Length of rounds in minutes

private:
    void sendUpdate(FreezeUpdateType updateType);

    void startRound(int roundMinutes);  // Activates round on this specific client
    void endRound(bool isAbort);        // Ends round, isAbort: not a natural end (used for scoring)

    void updatePuppets(PlayerActorHakoniwa* player);
    void updateInput();

    bool isAllRunnerFrozen(PuppetInfo* changingPuppet);  // changingPuppet: is about to be frozen
    bool trySetPlayerRunnerState(FreezeState state);  // Sets runner to alive or frozen, many safety checks
    void tryStartEndgameEvent();                      // Starts the WIPEOUT message event
    bool tryEndRecoveryEvent();                       // Called after the fade of the recovery event
    void tryScoreEvent(bool isFreeze, PuppetInfo* sourcePuppet);   // Attempt score gain when getting a packet
    bool trySetPostProcessingType(FreezePostProcessingType type);  // Also used for disabling
    void warpToRecoveryPoint(al::LiveActor* actor);  // To a chaser OR if impossible, last standing position
    void thawIceBlock();

    GameModeTimer mModeTimer;
    FreezeTagIcon* mModeLayout = nullptr;  // HUD layout (creates sub layout actors for runner and chaser)
    FreezeTagInfo* mInfo = nullptr;
    al::WipeHolder* mWipeHolder = nullptr;

    // Scene actors
    FreezePlayerBlock* mMainPlayerIceBlock = nullptr;  // Visual block around player's when frozen
    FreezeHintArrow* mHintArrow = nullptr;             // Arrow that points to nearest runner while in chaser

    // Recovery event info
    int mRecoveryEventFrames = 0;
    int mFilterWarmUpFrames = 0;
    static constexpr int mRecoveryEventLength = 60;  // Length of recovery event in frames
    sead::Vector3f mRecoverySafetyPoint = sead::Vector3f::zero;

    // Endgame info
    bool mIsEndgameActive = false;
    float mEndgameTimer = -1.f;

    float mInvulnTime = 0.0f;
    bool mIsScoreEventsValid = false;
    SpectateCam mSpectateCam;
};
