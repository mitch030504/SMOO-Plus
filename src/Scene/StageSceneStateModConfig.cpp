#include "Scene/StageSceneStateModConfig.hpp"

#include "sead/container/seadPtrArray.h"
#include "sead/container/seadSafeArray.h"
#include "sead/heap/seadHeapMgr.h"
#include "sead/prim/seadSafeString.h"

#include "al/Library/Layout/LayoutActionFunction.h"
#include "al/Library/Layout/LayoutActorUtil.h"
#include "al/Library/Layout/LayoutInitInfo.h"
#include "al/Library/LiveActor/ActorInitInfo.h"
#include "al/Library/Memory/HeapUtil.h"
#include "al/Library/Nerve/NerveUtil.h"
#include "al/Library/Play/Layout/RollParts.h"

#include "game/Layout/CommonVerticalList.h"
#include "game/Layout/FooterParts.h"
#include "game/Layout/SimpleLayoutMenu.h"
#include "game/MapObj/ChangeStageInfo.h"
#include "game/System/GameDataFile.h"
#include "game/System/GameDataFunction.h"
#include "game/System/GameDataHolderAccessor.h"
#include "game/System/SaveDataAccessFunction.h"
#include "game/Util/StageInputFunction.h"

#include <cstdlib>
#include <cstring>

#include "fsHelper.h"
#include "layouts/PlayerEventLog.h"
#include "main.hpp"
#include "server/Client.hpp"
#include "server/freeze/FreezeTagMode.hpp"
#include "server/gamemode/GameModeFactory.hpp"
#include "server/gamemode/GameModeManager.hpp"
#include "server/snh/SardineMode.hpp"

// ============================================================================
// Static Configuration Variables
// ============================================================================

bool StageSceneStateModConfig::sCapCollisionEnabled = true;
bool StageSceneStateModConfig::sCapBounceEnabled = true;
bool StageSceneStateModConfig::sPuppetCollisionEnabled = true;
bool StageSceneStateModConfig::sPuppetBounceEnabled = true;
bool StageSceneStateModConfig::sCostumeDoorsUnlocked = true;
bool StageSceneStateModConfig::sLowLatencyEnabled = false;
bool StageSceneStateModConfig::sSpeedrunModeEnabled = true;
StageSceneStateModConfig::SpeedrunLogLife StageSceneStateModConfig::sLogLife = StageSceneStateModConfig::INF;
bool StageSceneStateModConfig::sShineCountEnabled = true;
bool StageSceneStateModConfig::sSpeedrunNonStopEnabled = false;

// ============================================================================
// ServerBrowser Implementation
// ============================================================================

ServerBrowser::ServerBrowser() : name(al::getSceneHeap(), ""), ip(al::getSceneHeap(), ""), port(0) {}

ServerBrowser::ServerBrowser(const char* n, const char* i, int p)
    : name(al::getSceneHeap(), n), ip(al::getSceneHeap(), i), port(p) {}

ServerBrowser::ServerBrowser(const ServerBrowser& other)
    : name(al::getSceneHeap(), other.name), ip(al::getSceneHeap(), other.ip), port(other.port) {}

ServerBrowser& ServerBrowser::operator=(const ServerBrowser& other) {
    if (this != &other) {
        name.copy(other.name);
        ip.copy(other.ip);
        port = other.port;
    }
    return *this;
}

// ============================================================================
// Server List Loader
// ============================================================================

void StageSceneStateModConfig::loadServersFromFile() {
    mServerBrowserServers.allocBuffer(256, al::getSceneHeap());
    FsHelper::LoadData loadData = {.path = "sd:/SMOO-Plus/ServerList.txt"};
    if (!FsHelper::isFileExist(loadData.path)) {
        mServerBrowserServers.pushBack(new (al::getSceneHeap())
                                           ServerBrowser("No ServerList.txt found.", "", 0));
        return;
    }
    FsHelper::loadFileFromPath(loadData);

    char* buffer = reinterpret_cast<char*>(loadData.buffer);
    char* savePtr = nullptr;
    char* line = strtok_r(buffer, "\n\r", &savePtr);

    while (line) {
        // Skip whitespace and comments
        while (*line == ' ' || *line == '\t')
            line++;
        if (*line == '\0' || *line == '#') {
            line = strtok_r(nullptr, "\n\r", &savePtr);
            continue;
        }

        // Parse "Name|IP|Port"
        char* savePtr2 = nullptr;
        char* name = strtok_r(line, "|", &savePtr2);
        char* ip = strtok_r(nullptr, "|", &savePtr2);
        char* portStr = strtok_r(nullptr, "|", &savePtr2);

        if (name && ip && portStr) {
            int port = atoi(portStr);
            if (port > 0 && port < 65536) {
                mServerBrowserServers.pushBack(new (al::getSceneHeap()) ServerBrowser(name, ip, port));
            }
        }

        line = strtok_r(nullptr, "\n\r", &savePtr);
    }

    // gHeap->free(loadData.buffer);
    delete[] loadData.buffer;

    if (mServerBrowserServers.isEmpty()) {
        mServerBrowserServers.pushBack(new (al::getSceneHeap())
                                           ServerBrowser("ERROR: Empty or Invalid File", "", 0));
    }
}

// ============================================================================
// Helper: does the current menu have roll parts on the selected item?
// ============================================================================

bool StageSceneStateModConfig::isRollPartsSelected() const {
    if (mCurrentMenu == menuList[MENU_GAMEPLAY]) {
        switch (mCurrentList->mCurSelected) {
        case GP_PLAYERCOL:
            return true;
        case GP_CAPCOL:
            return true;
        }
        return false;
    }

    if (mCurrentMenu == menuList[MENU_GAMEMODE])
        return mCurrentList->mCurSelected == GM_MODE || mCurrentList->mCurSelected == GM_ROUNDLENGTH;

    if (mCurrentMenu == menuList[MENU_SPEEDRUN_CONFIG]) {
        switch (mCurrentList->mCurSelected) {
        case SPEEDRUN_LOGLIFE:
            return true;
        }
        return false;
    }

    return false;
}

// ============================================================================
// Constructor
// ============================================================================

StageSceneStateModConfig::StageSceneStateModConfig(const char* name, al::Scene* scene,
                                                   const al::LayoutInitInfo& initInfo,
                                                   FooterParts* footerParts, GameDataHolder* dataHolder)
    : al::HostStateBase<al::Scene>(name, scene) {
    sead::ScopedCurrentHeapSetter setter(al::getSceneHeap());

    mFooterParts = footerParts;
    mGameDataHolder = dataHolder;
    mInput = new InputSeparator(mHost, true);

    // Load server list
    loadServersFromFile();
    mServerBrowserCount = mServerBrowserServers.size();

    for (int i = 0; i < menuCount; i++) {
        msgList[i] = new sead::SafeArray<sead::WFixedSafeString<0x200>, maxMsgCount>();
    }

    // Initialize all menus
    initMainMenu(initInfo);
    initNetworkMenu(initInfo);
    initServerBrowserMenu(initInfo);
    initGameplayMenu(initInfo);
    initGameModeMenu(initInfo);
    initSpeedrunConfigMenu(initInfo);

    mCurrentList = optionsList[MENU_MAIN];
    mCurrentMenu = menuList[MENU_MAIN];
}

// ============================================================================
// Main Menu
// ============================================================================

void StageSceneStateModConfig::initMainMenu(const al::LayoutInitInfo& initInfo) {
    sead::ScopedCurrentHeapSetter setter(al::getSceneHeap());

    menuList[MENU_MAIN] = new SimpleLayoutMenu("ModConfigMenu", "OptionModCheck", initInfo, 0, false);
    optionsList[MENU_MAIN] = new CommonVerticalList(menuList[MENU_MAIN], initInfo, true);
    al::setPaneString(menuList[MENU_MAIN], "TxtOption", u"Mod Configuration", 0);
    optionsList[MENU_MAIN]->initDataNoResetSelected(mMainMenuOptionsCount);
    updateMainMenuOptions();
    optionsList[MENU_MAIN]->addStringData(msgList[MENU_MAIN]->mBuffer, "TxtContent");

    for (int i = 0; i < mMainMenuOptionsCount; i++) {
        setMenuItemBase(optionsList[MENU_MAIN]->mListPartsArr[i + 1]);
    }
}

void StageSceneStateModConfig::updateMainMenuOptions() {
    msgList[MENU_MAIN]->mBuffer[MAIN_NETWORK_SETTINGS].copy(u"Network Settings");
    msgList[MENU_MAIN]->mBuffer[MAIN_GAMEPLAY_SETTINGS].copy(u"Gameplay Settings");
    msgList[MENU_MAIN]->mBuffer[MAIN_GAMEMODE_SETTINGS].copy(u"Game Mode Settings");
    msgList[MENU_MAIN]->mBuffer[MAIN_SPEEDRUN_SETTINGS].copy(u"Speedrun Settings");
}

void StageSceneStateModConfig::exeMainMenu() {
    // Always set current list/menu on first step so mCurrentList is never null
    // when handleMenuInput() is called, regardless of how this nerve was entered.
    if (al::isFirstStep(this)) {
        mCurrentList = optionsList[MENU_MAIN];
        mCurrentMenu = menuList[MENU_MAIN];
        activateInput();
    }

    handleMenuInput();

    if (rs::isTriggerUiCancel(mHost)) {
        kill();
        GameDataFunction::setRequireSave(mGameDataHolder);
    }

    if (mIsDecideConfig && mCurrentList->isDecideEnd()) {
        switch (mCurrentList->mCurSelected) {
        case MAIN_NETWORK_SETTINGS:
            al::setNerve(this, &NrvStageSceneStateModConfig.NetworkSettings);
            break;
        case MAIN_GAMEPLAY_SETTINGS:
            al::setNerve(this, &NrvStageSceneStateModConfig.GameplaySettings);
            break;
        case MAIN_GAMEMODE_SETTINGS:
            al::setNerve(this, &NrvStageSceneStateModConfig.GameModeSettings);
            break;
        case MAIN_SPEEDRUN_SETTINGS:
            al::setNerve(this, &NrvStageSceneStateModConfig.SpeedrunConfig);
            break;
        }
    }
}

// ============================================================================
// Network Menu
// ============================================================================

void StageSceneStateModConfig::initNetworkMenu(const al::LayoutInitInfo& initInfo) {
    sead::ScopedCurrentHeapSetter setter(al::getSceneHeap());

    menuList[MENU_NETWORK] = new SimpleLayoutMenu("NetworkMenu", "OptionModCheck", initInfo, 0, false);
    optionsList[MENU_NETWORK] = new CommonVerticalList(menuList[MENU_NETWORK], initInfo, true);
    al::setPaneString(menuList[MENU_NETWORK], "TxtOption", u"Network Settings", 0);
    optionsList[MENU_NETWORK]->initDataNoResetSelected(mNetworkMenuOptionsCount);
    updateNetworkSettingsOptions();
    optionsList[MENU_NETWORK]->addStringData(msgList[MENU_NETWORK]->mBuffer, "TxtContent");

    for (int i = 0; i < mNetworkMenuOptionsCount; i++) {
        setMenuItemBase(optionsList[MENU_NETWORK]->mListPartsArr[i + 1]);
    }
}

void StageSceneStateModConfig::updateNetworkSettingsOptions() {
    msgList[MENU_NETWORK]->mBuffer[NETW_SERVERLIST].copy(u"Browse Server List");
    msgList[MENU_NETWORK]->mBuffer[NETW_SERVERIP].copy(u"Change Server IP");
    msgList[MENU_NETWORK]->mBuffer[NETW_SERVERPORT].copy(u"Change Server Port");
    msgList[MENU_NETWORK]->mBuffer[NETW_RECONNECT].copy(u"Reconnect to Server");
}

void StageSceneStateModConfig::exeNetworkSettings() {
    if (al::isFirstStep(this)) {
        mCurrentList = optionsList[MENU_NETWORK];
        mCurrentMenu = menuList[MENU_NETWORK];
        subMenuStart();
    }

    subMenuUpdate();

    if (mIsDecideConfig && mCurrentList->isDecideEnd()) {
        switch (mCurrentList->mCurSelected) {
        case NETW_SERVERLIST:
            al::setNerve(this, &NrvStageSceneStateModConfig.ServerBrowserSelect);
            break;
        case NETW_SERVERIP:
            al::setNerve(this, &NrvStageSceneStateModConfig.OpenKeyboardIP);
            break;
        case NETW_SERVERPORT:
            al::setNerve(this, &NrvStageSceneStateModConfig.OpenKeyboardPort);
            break;
        case NETW_RECONNECT:
            Client::restartConnection();
            updateNetworkSettingsOptions();
            activateInput();
            break;
        }
    }
}

void StageSceneStateModConfig::exeOpenKeyboardIP() {
    if (al::isFirstStep(this)) {
        mCurrentList->deactivate();
        Client::getKeyboard()->setHeaderText("Enter Server IP Address");
        Client::getKeyboard()->setSubText("");
        Client::openKeyboardIP();

        al::startHitReaction(mCurrentMenu, "リセット", 0);
        mCurrentList->activate();
        mCurrentList->appearCursor();
        al::setNerve(this, &NrvStageSceneStateModConfig.NetworkSettings);
    }
}

void StageSceneStateModConfig::exeOpenKeyboardPort() {
    if (al::isFirstStep(this)) {
        mCurrentList->deactivate();
        Client::getKeyboard()->setHeaderText("Enter Server Port");
        Client::getKeyboard()->setSubText("");
        Client::openKeyboardPort();

        al::startHitReaction(mCurrentMenu, "リセット", 0);
        mCurrentList->activate();
        mCurrentList->appearCursor();
        al::setNerve(this, &NrvStageSceneStateModConfig.NetworkSettings);
    }
}

// ============================================================================
// Server Browser Menu
// ============================================================================

void StageSceneStateModConfig::initServerBrowserMenu(const al::LayoutInitInfo& initInfo) {
    sead::ScopedCurrentHeapSetter setter(al::getSceneHeap());

    menuList[MENU_SERVERBROWSER] =
        new SimpleLayoutMenu("ServerBrowserMenu", "OptionModCheck", initInfo, 0, false);
    optionsList[MENU_SERVERBROWSER] = new CommonVerticalList(menuList[MENU_SERVERBROWSER], initInfo, true);
    al::setPaneString(menuList[MENU_SERVERBROWSER], "TxtOption", u"Server List (SMOO-Plus/ServerList.txt)",
                      0);
    optionsList[MENU_SERVERBROWSER]->initDataNoResetSelected(mServerBrowserCount);

    mServerBrowserOptions = new sead::WFixedSafeString<0x200>[mServerBrowserCount];
    for (int i = 0; i < mServerBrowserCount; i++) {
        mServerBrowserOptions[i].convertFromMultiByteString(mServerBrowserServers[i]->name,
                                                            (mServerBrowserServers[i]->name.calcLength()));
    }
    optionsList[MENU_SERVERBROWSER]->addStringData(mServerBrowserOptions, "TxtContent");

    // The list scrolls: the layout has fewer rows than there can be servers
    for (int i = 0; i < mServerBrowserCount && i + 1 < optionsList[MENU_SERVERBROWSER]->mListPartsNum; i++) {
        setMenuItemBase(optionsList[MENU_SERVERBROWSER]->mListPartsArr[i + 1]);
    }
}

void StageSceneStateModConfig::exeServerBrowserSelect() {
    if (al::isFirstStep(this)) {
        mCurrentList = optionsList[MENU_SERVERBROWSER];
        mCurrentMenu = menuList[MENU_SERVERBROWSER];
        subMenuStart();
    }

    subMenuUpdate();

    if (mIsDecideConfig && mCurrentList->isDecideEnd()) {
        int selected = mCurrentList->mCurSelected;
        if (selected >= 0 && selected < mServerBrowserCount) {
            Client::setServerIP(mServerBrowserServers[selected]->ip.cstr());
            Client::setServerPort(mServerBrowserServers[selected]->port);
            endSubMenuToParent(menuList[MENU_NETWORK], optionsList[MENU_NETWORK]);
        }
    }
}

// ============================================================================
// Gameplay Menu
// ============================================================================

void StageSceneStateModConfig::initGameplayMenu(const al::LayoutInitInfo& initInfo) {
    sead::ScopedCurrentHeapSetter setter(al::getSceneHeap());

    menuList[MENU_GAMEPLAY] = new SimpleLayoutMenu("GameplayMenu", "OptionModCheck", initInfo, 0, false);
    optionsList[MENU_GAMEPLAY] = new CommonVerticalList(menuList[MENU_GAMEPLAY], initInfo, true);
    al::setPaneString(menuList[MENU_GAMEPLAY], "TxtOption", u"Gameplay Settings", 0);
    optionsList[MENU_GAMEPLAY]->initDataNoResetSelected(mGameplayMenuOptionsCount);

    setMenuItemRoll(optionsList[MENU_GAMEPLAY]->mListPartsArr[GP_PLAYERCOL + 1]);
    setMenuItemRoll(optionsList[MENU_GAMEPLAY]->mListPartsArr[GP_CAPCOL + 1]);
    setMenuItemCheck(optionsList[MENU_GAMEPLAY]->mListPartsArr[GP_COSTUMEDOORS + 1]);
    setMenuItemCheck(optionsList[MENU_GAMEPLAY]->mListPartsArr[GP_LATENCY + 1]);
    setMenuItemCheck(optionsList[MENU_GAMEPLAY]->mListPartsArr[GP_MUSIC + 1]);

    optionsList[MENU_GAMEPLAY]->startLoopActionAll("Loop", "Loop");
    RollPartsData* dataColPlayer =
        new RollPartsData(4, new const char16_t*[]{u"Off", u"Collision", u"Bounce", u"Collision + Bounce"},
                          (sPuppetCollisionEnabled + (sPuppetBounceEnabled << 1)), true);
    RollPartsData* dataColCap =
        new RollPartsData(4, new const char16_t*[]{u"Off", u"Collision", u"Bounce", u"Collision + Bounce"},
                          (sCapCollisionEnabled + (sCapBounceEnabled << 1)), true);
    RollPartsData* dataEmpty = new RollPartsData(0, new const char16_t*[]{u""});
    optionsList[MENU_GAMEPLAY]->setRollPartsData(
        new RollPartsData[]{*dataColPlayer, *dataColCap, *dataEmpty, *dataEmpty, *dataEmpty});

    optionsList[MENU_GAMEPLAY]->addStringData(msgList[MENU_GAMEPLAY]->mBuffer, "TxtContent");
    updateGameplaySettingsOptions();
}

void StageSceneStateModConfig::updateGameplaySettingsOptions() {
    msgList[MENU_GAMEPLAY]->mBuffer[GP_PLAYERCOL].copy(u"Player Interaction");
    msgList[MENU_GAMEPLAY]->mBuffer[GP_CAPCOL].copy(u"Cappy Interaction");
    msgList[MENU_GAMEPLAY]->mBuffer[GP_COSTUMEDOORS].copy(u"Unlock Costume Doors");
    al::startAction(optionsList[MENU_GAMEPLAY]->mListPartsArr[GP_COSTUMEDOORS + 1],
                    sCostumeDoorsUnlocked ? "On" : "Off", "State");

    msgList[MENU_GAMEPLAY]->mBuffer[GP_LATENCY].copy(u"Reduce Player Latency");
    al::startAction(optionsList[MENU_GAMEPLAY]->mListPartsArr[GP_LATENCY + 1],
                    sLowLatencyEnabled ? "On" : "Off", "State");

    msgList[MENU_GAMEPLAY]->mBuffer[GP_MUSIC].copy(u"In-Game Music");
    al::startAction(optionsList[MENU_GAMEPLAY]->mListPartsArr[GP_MUSIC + 1],
                    Client::isMusicDisabled() ? "Off" : "On", "State");
}

void StageSceneStateModConfig::exeGameplaySettings() {
    if (al::isFirstStep(this)) {
        mCurrentList = optionsList[MENU_GAMEPLAY];
        mCurrentMenu = menuList[MENU_GAMEPLAY];
        subMenuStart();
    }

    subMenuUpdate();

    if (mIsDecideConfig && mCurrentList->isDecideEnd()) {
        switch (mCurrentList->mCurSelected) {
        case GP_COSTUMEDOORS:
            sCostumeDoorsUnlocked = !sCostumeDoorsUnlocked;
            break;
        case GP_LATENCY:
            sLowLatencyEnabled = !sLowLatencyEnabled;
            break;
        case GP_MUSIC:
            Client::toggleMusicDisabled();
            break;
        }

        updateGameplaySettingsOptions();
        activateInput();
    }
}

// ============================================================================
// Game Mode Menu
// ============================================================================

static constexpr u8 cRoundLengths[] = {5, 10, 15, 20, 30, 45, 60};

void StageSceneStateModConfig::initGameModeMenu(const al::LayoutInitInfo& initInfo) {
    sead::ScopedCurrentHeapSetter setter(al::getSceneHeap());

    menuList[MENU_GAMEMODE] = new SimpleLayoutMenu("GameModeMenu", "OptionModCheck", initInfo, 0, false);
    optionsList[MENU_GAMEMODE] = new CommonVerticalList(menuList[MENU_GAMEMODE], initInfo, true);
    al::setPaneString(menuList[MENU_GAMEMODE], "TxtOption", u"Game Mode Settings", 0);
    optionsList[MENU_GAMEMODE]->initDataNoResetSelected(mGameModeMenuOptionsCount);

    setMenuItemRoll(optionsList[MENU_GAMEMODE]->mListPartsArr[GM_MODE + 1]);
    setMenuItemCheck(optionsList[MENU_GAMEMODE]->mListPartsArr[GM_ACTIVE + 1]);
    setMenuItemCheck(optionsList[MENU_GAMEMODE]->mListPartsArr[GM_TETHER + 1]);
    setMenuItemCheck(optionsList[MENU_GAMEMODE]->mListPartsArr[GM_TETHERSNAP + 1]);
    setMenuItemCheck(optionsList[MENU_GAMEMODE]->mListPartsArr[GM_HOST + 1]);
    setMenuItemRoll(optionsList[MENU_GAMEMODE]->mListPartsArr[GM_ROUNDLENGTH + 1]);

    optionsList[MENU_GAMEMODE]->startLoopActionAll("Loop", "Loop");

    constexpr int lengthCount = sizeof(cRoundLengths) / sizeof(cRoundLengths[0]);
    int lengthIdx = 0;
    while (lengthIdx < lengthCount - 1 && cRoundLengths[lengthIdx] < FreezeTagMode::sRoundLength)
        lengthIdx++;

    auto** modeNames = new const char16_t*[GameModeFactory::cModeCount];
    for (int i = 0; i < GameModeFactory::cModeCount; i++)
        modeNames[i] = GameModeFactory::cModeNames[i];

    RollPartsData dataMode(GameModeFactory::cModeCount, modeNames,
                           GameModeManager::instance()->getNextMode(), true);
    RollPartsData dataLength(lengthCount,
                             new const char16_t*[]{u"5 Minutes", u"10 Minutes", u"15 Minutes", u"20 Minutes",
                                                   u"30 Minutes", u"45 Minutes", u"60 Minutes"},
                             lengthIdx, true);
    RollPartsData dataEmpty(0, new const char16_t*[]{u""});
    optionsList[MENU_GAMEMODE]->setRollPartsData(
        new RollPartsData[]{dataMode, dataEmpty, dataEmpty, dataEmpty, dataEmpty, dataLength});

    optionsList[MENU_GAMEMODE]->addStringData(msgList[MENU_GAMEMODE]->mBuffer, "TxtContent");
    updateGameModeOptions();
}

void StageSceneStateModConfig::updateGameModeOptions() {
    auto setCheck = [this](int option, const char16_t* text, bool isOn) {
        msgList[MENU_GAMEMODE]->mBuffer[option].copy(text);
        al::startAction(optionsList[MENU_GAMEMODE]->mListPartsArr[option + 1], isOn ? "On" : "Off", "State");
    };

    msgList[MENU_GAMEMODE]->mBuffer[GM_MODE].copy(u"Game Mode");
    msgList[MENU_GAMEMODE]->mBuffer[GM_ROUNDLENGTH].copy(u"Freeze Tag: Round");
    setCheck(GM_ACTIVE, u"Play (L + Left)", GameModeManager::instance()->isActive());
    setCheck(GM_TETHER, u"Sardines: Tether", SardineMode::sIsTether);
    setCheck(GM_TETHERSNAP, u"Sardines: Tether Snaps", SardineMode::sIsTetherSnap);
    setCheck(GM_HOST, u"Freeze Tag: Host Controls", FreezeTagMode::sIsHostMode);
}

void StageSceneStateModConfig::exeGameModeSettings() {
    if (al::isFirstStep(this)) {
        mCurrentList = optionsList[MENU_GAMEMODE];
        mCurrentMenu = menuList[MENU_GAMEMODE];
        subMenuStart();
        updateGameModeOptions();
    }

    subMenuUpdate();

    if (mIsDecideConfig && mCurrentList->isDecideEnd()) {
        switch (mCurrentList->mCurSelected) {
        case GM_ACTIVE:
            GameModeManager::instance()->toggleActive();
            break;
        case GM_TETHER:
            SardineMode::sIsTether = !SardineMode::sIsTether;
            break;
        case GM_TETHERSNAP:
            SardineMode::sIsTetherSnap = !SardineMode::sIsTetherSnap;
            break;
        case GM_HOST:
            FreezeTagMode::sIsHostMode = !FreezeTagMode::sIsHostMode;
            break;
        }

        updateGameModeOptions();
        activateInput();
    }
}

// ============================================================================
// Speedrun Menu
// ============================================================================

void StageSceneStateModConfig::initSpeedrunConfigMenu(const al::LayoutInitInfo& initInfo) {
    sead::ScopedCurrentHeapSetter setter(al::getSceneHeap());

    menuList[MENU_SPEEDRUN_CONFIG] =
        new SimpleLayoutMenu("SpeedrunMenu", "OptionModCheck", initInfo, nullptr, false);
    optionsList[MENU_SPEEDRUN_CONFIG] =
        new CommonVerticalList(menuList[MENU_SPEEDRUN_CONFIG], initInfo, true);
    al::setPaneString(menuList[MENU_SPEEDRUN_CONFIG], "TxtOption", u"Speedrun Settings", 0);
    optionsList[MENU_SPEEDRUN_CONFIG]->initDataNoResetSelected(mSpeedrunConfigOptionsCount);

    setMenuItemRoll(optionsList[MENU_SPEEDRUN_CONFIG]->mListPartsArr[SPEEDRUN_LOGLIFE + 1]);
    setMenuItemCheck(optionsList[MENU_SPEEDRUN_CONFIG]->mListPartsArr[SPEEDRUN_LOG + 1]);
    setMenuItemCheck(optionsList[MENU_SPEEDRUN_CONFIG]->mListPartsArr[SPEEDRUN_SHINECOUNT + 1]);

    // Non-stop likely isn't coming for a while, so I removed it from the menu for this release.
    // setMenuItemCheck(optionsList[MENU_SPEEDRUN_CONFIG]->mListPartsArr[SPEEDRUN_NON_STOP + 1]);

    optionsList[MENU_SPEEDRUN_CONFIG]->startLoopActionAll("Loop", "Loop");

    RollPartsData* dataLogLife = new RollPartsData(
        4, new const char16_t*[]{u"Never", u"After 15 Seconds", u"After 10 Seconds", u"After 5 Seconds"},
        sLogLife, true);
    RollPartsData* dataEmpty = new RollPartsData(0, new const char16_t*[]{u""});

    optionsList[MENU_SPEEDRUN_CONFIG]->setRollPartsData(
        new RollPartsData[]{*dataLogLife, *dataEmpty, *dataEmpty});

    optionsList[MENU_SPEEDRUN_CONFIG]->addStringData(msgList[MENU_SPEEDRUN_CONFIG]->mBuffer, "TxtContent");
    updateSpeedrunConfig();
}

void StageSceneStateModConfig::updateSpeedrunConfig() {
    // Non-stop likely isn't coming for a while, so I removed it from the menu for this release.
    // msgList[MENU_SPEEDRUN_CONFIG]->mBuffer[SPEEDRUN_NON_STOP].copy(u"Nonstop (WIP)");
    // al::startAction(optionsList[MENU_SPEEDRUN_CONFIG]->mListPartsArr[SPEEDRUN_NON_STOP + 1],
    //                sSpeedrunNonStopEnabled ? "On" : "Off", "State");

    msgList[MENU_SPEEDRUN_CONFIG]->mBuffer[SPEEDRUN_LOGLIFE].copy(u"Clear Log Entries");

    msgList[MENU_SPEEDRUN_CONFIG]->mBuffer[SPEEDRUN_LOG].copy(u"Player Event Log");
    al::startAction(optionsList[MENU_SPEEDRUN_CONFIG]->mListPartsArr[SPEEDRUN_LOG + 1],
                    PlayerEventLog::isShow() ? "On" : "Off", "State");

    msgList[MENU_SPEEDRUN_CONFIG]->mBuffer[SPEEDRUN_SHINECOUNT].copy(u"Moon Counter");
    al::startAction(optionsList[MENU_SPEEDRUN_CONFIG]->mListPartsArr[SPEEDRUN_SHINECOUNT + 1],
                    sShineCountEnabled ? "On" : "Off", "State");
}

void StageSceneStateModConfig::exeSpeedrunConfig() {
    if (al::isFirstStep(this)) {
        mCurrentList = optionsList[MENU_SPEEDRUN_CONFIG];
        mCurrentMenu = menuList[MENU_SPEEDRUN_CONFIG];
        subMenuStart();
        updateSpeedrunConfig();
    }

    subMenuUpdate();

    if (mIsDecideConfig && mCurrentList->isDecideEnd()) {
        // ChangeStageInfo info =
        //     ChangeStageInfo(Client::get()->getHolder(),
        //                     Client::get()->getHolder()->getGameDataFile()->getPlayerStartId().cstr(),
        //                     GameDataFunction::getCurrentStageName(Client::get()->getHolder()), false, -1,
        //                     ChangeStageInfo::SubScenarioType::NO_SUB_SCENARIO);
        switch (mCurrentList->mCurSelected) {
        case SPEEDRUN_NON_STOP:
            sSpeedrunNonStopEnabled = false;
            // Client::get()->getHolder()->changeNextStage(&info, 0);
            break;
        case SPEEDRUN_LOG:
            PlayerEventLog::toggleShow();
            break;
        case SPEEDRUN_SHINECOUNT:
            sShineCountEnabled = !sShineCountEnabled;
            break;
        }
        updateSpeedrunConfig();
        activateInput();
    }
}

// ============================================================================
// Lifecycle Methods
// ============================================================================

void StageSceneStateModConfig::init() {
    initNerve(&NrvStageSceneStateModConfig.MainMenu, 0);
}

void StageSceneStateModConfig::appear() {
    mCurrentMenu->startAppear("Appear");
    al::NerveStateBase::appear();
}

void StageSceneStateModConfig::kill() {
    if (Client::hasServerChanged()) {
        Client::restartConnection();
        for (int i = 0; i < 240; i++)
            nn::os::YieldThread();
    }
    mCurrentMenu->startEnd("End");
    al::NerveStateBase::kill();
}

// ============================================================================
// Helper Methods
// ============================================================================

void StageSceneStateModConfig::handleMenuInput() {
    mInput->update();
    mCurrentList->update();

    if (mInput->isHoldUiUp() && mInput->isRepeatUiUp()) {
        if (mInput->isTriggerUiUp() && mCurrentList->mCurSelected == mCurrentList->mTopSelectableIdx)
            mCurrentList->jumpBottom();
        mCurrentList->up();
    }

    if (mInput->isHoldUiDown() && mInput->isRepeatUiDown()) {
        if (mInput->isTriggerUiDown() && mCurrentList->mCurSelected == (mCurrentList->mDataCount - 1))
            mCurrentList->jumpTop();
        mCurrentList->down();
    }

    // Only forward left/right to menus (and rows) if roll parts are selected.
    // Calling rollLeft/rollRight on a non-roll item casts to al::RollParts* through
    // a garbage vtable and asserts.
    if (isRollPartsSelected()) {
        if (mInput->isTriggerUiLeft())
            mCurrentList->rollLeft();
        if (mInput->isTriggerUiRight())
            mCurrentList->rollRight();

        // Early return so that you can't "decide" on roll parts.
        return;
    }

    if (rs::isTriggerUiDecide(mHost))
        deactivateInput();
}

void StageSceneStateModConfig::subMenuStart() {
    mCurrentList->deactivate();
    mCurrentMenu->startEnd("End");
    activateInput();
    mCurrentMenu->startAppear("Appear");
}

void StageSceneStateModConfig::subMenuUpdate() {
    handleMenuInput();

    if (rs::isTriggerUiCancel(mHost) && !mIsDecideConfig) {
        // Commit roll parts state only when leaving the menu that owns them,
        // never on arbitrary cancel presses from other menus.
        updateDataFromRollParts();

        if (mCurrentMenu == menuList[MENU_SERVERBROWSER]) {
            endSubMenuToParent(menuList[MENU_NETWORK], optionsList[MENU_NETWORK]);

        } else {
            endSubMenu();
        }
    }
}

void StageSceneStateModConfig::endSubMenu() {
    mCurrentList->deactivate();
    mCurrentMenu->startEnd("End");
    mCurrentList = optionsList[MENU_MAIN];
    mCurrentMenu = menuList[MENU_MAIN];
    mCurrentMenu->startAppear("Appear");
    al::startHitReaction(mCurrentMenu, "リセット", 0);
    al::setNerve(this, &NrvStageSceneStateModConfig.MainMenu);
}

void StageSceneStateModConfig::endSubMenuToParent(SimpleLayoutMenu* parentMenu,
                                                  CommonVerticalList* parentList) {
    mCurrentList->deactivate();
    mCurrentMenu->startEnd("End");
    mCurrentList = parentList;
    mCurrentMenu = parentMenu;
    activateInput();
    mIsDecideConfig = false;

    if (parentMenu == menuList[MENU_GAMEPLAY]) {
        al::setNerve(this, &NrvStageSceneStateModConfig.GameplaySettings);
    } else if (parentMenu == menuList[MENU_NETWORK]) {
        al::setNerve(this, &NrvStageSceneStateModConfig.NetworkSettings);
    } else if (parentMenu == menuList[MENU_SPEEDRUN_CONFIG]) {
        al::setNerve(this, &NrvStageSceneStateModConfig.SpeedrunConfig);
    }
}

void StageSceneStateModConfig::activateInput() {
    mInput->reset();
    mCurrentList->activate();
    mCurrentList->appearCursor();
    mIsDecideConfig = false;
}

void StageSceneStateModConfig::deactivateInput() {
    al::startHitReaction(mCurrentMenu, "決定", 0);
    mCurrentList->endCursor();
    mCurrentList->decide();
    mIsDecideConfig = true;
}

void StageSceneStateModConfig::updateDataFromRollParts() {
    if (mCurrentMenu == menuList[MENU_GAMEPLAY]) {
        s32 playerColType =
            ((al::RollParts*)optionsList[MENU_GAMEPLAY]->mListPartsArr[GP_PLAYERCOL + 1])->mSelectedIdx;
        sPuppetBounceEnabled = (playerColType >> 1) & 1;
        sPuppetCollisionEnabled = playerColType & 1;

        s32 capColType =
            ((al::RollParts*)optionsList[MENU_GAMEPLAY]->mListPartsArr[GP_CAPCOL + 1])->mSelectedIdx;
        sCapBounceEnabled = (capColType >> 1) & 1;
        sCapCollisionEnabled = capColType & 1;
    }

    if (mCurrentMenu == menuList[MENU_GAMEMODE]) {
        auto getSelected = [this](int option) {
            return ((al::RollParts*)optionsList[MENU_GAMEMODE]->mListPartsArr[option + 1])->mSelectedIdx;
        };
        FreezeTagMode::sRoundLength = cRoundLengths[getSelected(GM_ROUNDLENGTH)];

        const auto mode = static_cast<GameMode>(getSelected(GM_MODE));
        if (mode != GameModeManager::instance()->getNextMode()) {
            GameModeManager::instance()->setMode(mode);

            // The mode starts with the stage
            GameDataHolderAccessor holder = Client::get()->getHolder();
            ChangeStageInfo info(holder, holder->getGameDataFile()->getPlayerStartId().cstr(),
                                 GameDataFunction::getCurrentStageName(holder), false, -1,
                                 ChangeStageInfo::SubScenarioType::NO_SUB_SCENARIO);
            GameDataFunction::tryChangeNextStage(GameDataHolderWriter(holder), &info);
        }
    }

    if (mCurrentMenu == menuList[MENU_SPEEDRUN_CONFIG]) {
        sLogLife = (SpeedrunLogLife)((al::RollParts*)optionsList[MENU_SPEEDRUN_CONFIG]
                                         ->mListPartsArr[SPEEDRUN_LOGLIFE + 1])
                       ->mSelectedIdx;
        // recreate log in case its settings were adjusted
        if (PlayerEventLog::sInstance) {
            PlayerEventLog::deleteInstance();
            PlayerEventLog::createInstance(gHeap);
        }
    }
}