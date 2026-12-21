// Runs the mod's packet parsing on the PC with the address sanitizer: what a server or another player sends must
// never read or write out of bounds. tests/run.sh
#include <cassert>
#include <cstdio>
#include <random>

#include "packets/Packet.h"

// These are in the game
template <>
const char sead::SafeStringBase<char>::cNullChar = '\0';
template <>
void sead::BufferedSafeStringBase<char>::assureTerminationImpl_() const {
    const_cast<char*>(mStringTop)[mBufferSize - 1] = cNullChar;
}
template <>
sead::SafeStringBase<char>& sead::SafeStringBase<char>::operator=(const SafeStringBase<char>& other) {
    mStringTop = other.mStringTop;
    return *this;
}
template <>
sead::BufferedSafeStringBase<char>&
sead::BufferedSafeStringBase<char>::operator=(const SafeStringBase<char>& other) {
    copy(other);
    return *this;
}

static PacketVector raw(short type, const PacketVector& body, short size) {
    PacketVector data(sHeaderSize + body.size());
    memcpy(data.data() + 16, &type, 2);
    memcpy(data.data() + 18, &size, 2);
    if (!body.empty())
        memcpy(data.data() + sHeaderSize, body.data(), body.size());
    return data;
}

// nullptr: not a packet we know. Otherwise parsed, with mIsFail if it is too short.
static Packet* parse(short type, const PacketVector& body) {
    Packet* packet = PacketFactory::create(PacketType(type));
    if (packet)
        packet->deserialize(raw(type, body, short(body.size())));
    return packet;
}

template <typename T>
static void roundTrip(T& packet) {
    PacketVector data = packet.serialize();
    T copy;
    copy.deserialize(data);
    assert(!copy.mIsFail && copy.serialize() == data);
}

int main() {
    // The body sizes that Sanae6's, Istador's and the SMOO-Plus server send
    constexpr struct {
        short type, size;
    } cServerSizes[] = {{CLIENTINIT, 2}, {PLAYERINF, 0x38},   {HACKCAPINF, 0x50},      {GAMEINF, 0x42},
                        {TAGINF, 5},     {TAGINF, 6},         {PLAYERCON, 6 + 0x20},   {PLAYERDC, 0},
                        {COSTUMEINF, 0x40}, {SHINECOLL, 4},   {SHINECOLL, 5},          {CAPTUREINF, 0x20},
                        {CHANGESTAGE, 0x42}, {CHANGESTAGE, 0x44}, {COINCOLLECTCOLL, 0x84}, {CHECKPOINTGET, 0x40},
                        {MOONROCKHIT, 4}, {GAMESTART, 0}};
    for (auto [type, size] : cServerSizes) {
        // 0xFF everywhere: no string has an end
        Packet* packet = parse(type, PacketVector(size, 0xFF));
        assert(packet && !packet->mIsFail);
        packet->serialize();
        delete packet;
    }

    // Too short for its type
    for (auto [type, size] : {std::pair<short, short>{COSTUMEINF, 0x3F}, {PLAYERINF, 0x37}, {TAGINF, 4},
                              {COINCOLLECTCOLL, 0x83}, {SHINECOLL, 3}, {CLIENTINIT, 1}}) {
        Packet* packet = parse(type, PacketVector(size, 0xFF));
        assert(packet->mIsFail);
        delete packet;
    }

    for (short type : {-1, 0, 12, 17, 100, 32767, -32768}) {
        assert(!PacketFactory::create(PacketType(type)));
        assert(getPacketName(type));
    }

    // Any type, any size, any content
    std::mt19937 random(1);
    for (int i = 0; i < 200000; i++) {
        PacketVector body(random() % (0x100 + 1));
        for (u8& byte : body)
            byte = random();
        if (Packet* packet = parse(random() % 20, body)) {
            packet->serialize();
            delete packet;
        }
    }

    // The game mode and the cap's rotation are optional: their defaults stay
    auto* game = static_cast<GameInf*>(parse(GAMEINF, PacketVector(0x42, 0)));
    assert(game->gameMode == -1);
    delete game;
    auto* cap = static_cast<HackCapInf*>(parse(HACKCAPINF, PacketVector(0x50, 0)));
    assert(cap->capRot.w == 1.f);
    delete cap;

    // A name goes into the game's texts, where 0x0E and 0x0F start commands (and a stray one is a crash)
    auto receivedName = [](std::string name) {
        PacketVector body(6 + 0x20, 0);
        memcpy(body.data() + 6, name.data(), name.size());
        auto* connect = static_cast<PlayerConnect*>(parse(PLAYERCON, body));
        std::string result = connect->clientName.cstr();
        delete connect;
        return result;
    };
    assert(receivedName("Zo\u00eb \u30de\u30ea\u30aa ~") == "Zo\u00eb \u30de\u30ea\u30aa ~");
    assert(receivedName("a\x0e\x0f\x1b\x7f" "b") == "a????b");
    assert(receivedName("\xc0\x8e|\xe0\x80\x8e|\xf0\x90\x80\x8e|\xff|\xe3\x83") == "??|???|????|?|??");  // 0x0E in disguise

    // A server is a 1.0.0 one unless it says otherwise
    auto isServer141 = [](PacketVector body) {
        auto* init = static_cast<InitPacket*>(parse(CLIENTINIT, body));
        const bool is141 = !init->mIsFail && Handshake::isMarked(init->hello) &&
                           init->features & Handshake::FEATURE_GAME_141;
        delete init;
        return is141;
    };
    assert(!isServer141({8, 0}));                             // says nothing
    assert(!isServer141({8, 0, 0x10, 0x5E}));                 // cut off
    assert(!isServer141({8, 0, 0x10, 0x00, 1, 0, 0, 0}));     // no marker
    assert(!isServer141({8, 0, 0x10, 0x5E, 0, 0, 0, 0}));     // says no
    assert(isServer141({8, 0, 0x10, 0x5E, 1, 0, 0, 0}));

    PlayerConnect connect;
    assert(Handshake::isMarked(connect.maxPlayerCount) && !Handshake::isMarked(USHRT_MAX));

    // Modes: ours are 0..2, on the wire 1..3 in the high half, or 0 from clients that leave it out
    TagInf tag;
    tag.type = 0x03;
    assert(tag.isForMode(0) && tag.isForMode(2) && tag.getUpdateType() == 3);
    tag.type = 0x31;
    assert(!tag.isForMode(0) && tag.isForMode(2) && tag.getUpdateType() == 1);
    tag.type = 0xF1;  // none
    assert(!tag.isForMode(0) && !tag.isForMode(1) && !tag.isForMode(2));

    tag = TagInf();
    tag.type = 3, tag.state = 1, tag.detail = 59, tag.value = 0x1234;
    const u8 expected[] = {3, 1, 59, 0x34, 0x12};
    PacketVector data = tag.serialize();
    assert(data.size() == sHeaderSize + 5 && !memcmp(data.data() + sHeaderSize, expected, 5));
    roundTrip(tag);

    puts("packet_test: ok");
}
