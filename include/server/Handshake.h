#pragma once

#include "sead/basis/seadTypes.h"

// The client says what it is in PlayerConnect::maxPlayerCount, which no other client or server reads.
// A server that knows the marker answers with its own and its features at the end of InitPacket.
// 0x5EPG: P = protocol version, G = game version
namespace Handshake {
constexpr u16 cMarker = 0x5E00;
constexpr u16 cProtocol = 1;

enum GameVersion : u16 { GAME_100 = 0, GAME_141 = 1 };

#ifdef SMO_141
constexpr GameVersion cGameVersion = GAME_141;
#else
constexpr GameVersion cGameVersion = GAME_100;
#endif

constexpr u16 cClientHello = cMarker | cProtocol << 4 | cGameVersion;

enum Feature : u32 {
    FEATURE_GAME_141 = 1 << 0,  // relays content that only exists in game 1.4.1
};

constexpr bool isMarked(u16 value) {
    return (value & 0xFF00) == cMarker;
}
}  // namespace Handshake
