// ======================================================================
// \title  FramingDebug.cpp
// \brief  Optional debug messages for framing and deframing
// ======================================================================

#include "Svc/FramingProtocol/FramingDebug.hpp"
#include <Fw/Logger/Logger.hpp>
#include <Fw/Types/String.hpp>
#include <Fw/Com/ComPacket.hpp>
#include <cstdarg>

namespace Svc {

const U32 FramingDebug::BYTES_PER_ROW;
const U32 FramingDebug::MAX_HEX_STRING_BYTES;

FramingDebug::FramingDebug(bool enabled, const char* name) : m_enabled(enabled), m_name(name) {}

void FramingDebug::setEnabled(bool enabled) {
    m_enabled = enabled;
}

bool FramingDebug::isEnabled() const {
    return m_enabled;
}

void FramingDebug::setName(const char* name) {
    if (name != nullptr) {
        m_name = name;
    }
}

const char* FramingDebug::getName() const {
    return m_name;
}

void FramingDebug::log(const char* format, ...) const {
    if (!m_enabled) {
        return;
    }
    Fw::String message;
    va_list args;
    va_start(args, format);
    message.vformat(format, args);
    va_end(args);
    Fw::Logger::log("[%s] %s\n", m_name, message.toChar());
}

void FramingDebug::hexRow(U32 offset, const U8* bytes, U32 count) const {
    if (!m_enabled) {
        return;
    }
    if (count > BYTES_PER_ROW) {
        count = BYTES_PER_ROW;
    }
    // "  0000:" plus " xx" per byte
    char line[8 + 3 * BYTES_PER_ROW + 1];
    static const char digits[] = "0123456789abcdef";
    U32 pos = 0;
    line[pos++] = ' ';
    line[pos++] = ' ';
    for (I32 shift = 12; shift >= 0; shift -= 4) {
        line[pos++] = digits[(offset >> shift) & 0xF];
    }
    line[pos++] = ':';
    for (U32 i = 0; i < count; i++) {
        line[pos++] = ' ';
        line[pos++] = digits[bytes[i] >> 4];
        line[pos++] = digits[bytes[i] & 0xF];
    }
    line[pos] = '\0';
    Fw::Logger::log("[%s] %s\n", m_name, line);
}

void FramingDebug::hex(const char* label, const U8* data, U32 size) const {
    if (!m_enabled) {
        return;
    }
    const U32 shown = (size > FRAMING_DEBUG_MAX_DUMP) ? FRAMING_DEBUG_MAX_DUMP : size;
    this->log("%s (%lu bytes):", label, static_cast<unsigned long>(size));
    for (U32 i = 0; i < shown; i += BYTES_PER_ROW) {
        const U32 count = (shown - i < BYTES_PER_ROW) ? (shown - i) : BYTES_PER_ROW;
        this->hexRow(i, &data[i], count);
    }
    if (shown < size) {
        this->log("  ... %lu more bytes not shown", static_cast<unsigned long>(size - shown));
    }
}

void FramingDebug::hex(const char* label, const Types::CircularBuffer& ring, U32 offset, U32 size) const {
    if (!m_enabled) {
        return;
    }
    const U32 allocated = ring.get_allocated_size();
    if (offset > allocated) {
        offset = allocated;
    }
    if (size > allocated - offset) {
        size = allocated - offset;
    }
    const U32 shown = (size > FRAMING_DEBUG_MAX_DUMP) ? FRAMING_DEBUG_MAX_DUMP : size;
    this->log("%s (%lu bytes):", label, static_cast<unsigned long>(size));
    U8 bytes[BYTES_PER_ROW];
    for (U32 i = 0; i < shown; i += BYTES_PER_ROW) {
        const U32 count = (shown - i < BYTES_PER_ROW) ? (shown - i) : BYTES_PER_ROW;
        for (U32 j = 0; j < count; j++) {
            (void)ring.peek(bytes[j], offset + i + j);
        }
        this->hexRow(i, bytes, count);
    }
    if (shown < size) {
        this->log("  ... %lu more bytes not shown", static_cast<unsigned long>(size - shown));
    }
}

void FramingDebug::hexString(Fw::StringBase& out, const U8* data, U32 size) {
    static const char digits[] = "0123456789abcdef";
    char text[3 * MAX_HEX_STRING_BYTES];
    if (size > MAX_HEX_STRING_BYTES) {
        size = MAX_HEX_STRING_BYTES;
    }
    U32 pos = 0;
    for (U32 i = 0; i < size; i++) {
        if (i > 0) {
            text[pos++] = ' ';
        }
        text[pos++] = digits[data[i] >> 4];
        text[pos++] = digits[data[i] & 0xF];
    }
    text[pos] = '\0';
    out = text;
}

void FramingDebug::hexString(Fw::StringBase& out, const Types::CircularBuffer& ring, U32 offset, U32 size) {
    U8 bytes[MAX_HEX_STRING_BYTES];
    const U32 allocated = ring.get_allocated_size();
    if (offset > allocated) {
        offset = allocated;
    }
    if (size > allocated - offset) {
        size = allocated - offset;
    }
    if (size > MAX_HEX_STRING_BYTES) {
        size = MAX_HEX_STRING_BYTES;
    }
    for (U32 i = 0; i < size; i++) {
        (void)ring.peek(bytes[i], offset + i);
    }
    hexString(out, bytes, size);
}

void FramingDebug::packetTypeName(Fw::StringBase& out, I32 packetType) {
    switch (packetType) {
        case Fw::ComPacket::FW_PACKET_COMMAND:
            out = "FW_PACKET_COMMAND";
            break;
        case Fw::ComPacket::FW_PACKET_TELEM:
            out = "FW_PACKET_TELEM";
            break;
        case Fw::ComPacket::FW_PACKET_LOG:
            out = "FW_PACKET_LOG";
            break;
        case Fw::ComPacket::FW_PACKET_FILE:
            out = "FW_PACKET_FILE";
            break;
        case Fw::ComPacket::FW_PACKET_PACKETIZED_TLM:
            out = "FW_PACKET_PACKETIZED_TLM";
            break;
        case Fw::ComPacket::FW_PACKET_DP:
            out = "FW_PACKET_DP";
            break;
        case Fw::ComPacket::FW_PACKET_IDLE:
            out = "FW_PACKET_IDLE";
            break;
        case Fw::ComPacket::FW_PACKET_UNKNOWN:
            out = "FW_PACKET_UNKNOWN";
            break;
        default:
            if (packetType < 0) {
                out = "none";
            } else {
                out.format("type %ld", static_cast<long>(packetType));
            }
            break;
    }
}

}  // namespace Svc
