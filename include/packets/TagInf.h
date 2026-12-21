#pragma once

#include "packets/Packet.h"

enum TagUpdateType : u8 {
    TIME = 1 << 0,
    STATE = 1 << 1,
};

// Shared by all gamemodes: what `state`, `detail` and `value` hold is up to the mode.
struct TagInf : public Packet {
    PacketType getType() override { return PacketType::TAGINF; }

    PacketVector serialize() override {
        PacketWriter writer(this);
        writer.write(type);
        writer.write(state);
        writer.write(detail);
        writer.write(value);
        return writer.finalize();
    }

    void deserialize(const PacketVector& data) override {
        PacketReader reader(this, data.data(), data.size());
        reader.read(type);
        reader.read(state);
        reader.read(detail);
        reader.read(value);
        reader.finalize();
    }

    u8 getUpdateType() const { return type & 0xF; }

    // Some clients put mode + 1 in the high half of the type byte, others leave it 0
    bool isForMode(s32 mode) const { return (type >> 4) == 0 || (type >> 4) == mode + 1; }

    u8 type = 0;
    u8 state = 0;   // Hide & Seek, Sardines: is it. Freeze Tag: is runner, or the round's minutes
    u8 detail = 0;  // Hide & Seek, Sardines: seconds. Freeze Tag: is frozen
    u16 value = 0;  // Hide & Seek, Sardines: minutes. Freeze Tag: score
};
