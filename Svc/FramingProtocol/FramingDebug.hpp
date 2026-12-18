// ======================================================================
// \title  FramingDebug.hpp
// \brief  Optional debug messages for framing and deframing
// ======================================================================

#ifndef SVC_FRAMING_DEBUG_HPP
#define SVC_FRAMING_DEBUG_HPP

#include <FpConfig.hpp>
#include "Utils/Types/CircularBuffer.hpp"
#include <Fw/Types/StringBase.hpp>

#ifndef FRAMING_DEBUG_MAX_DUMP
#define FRAMING_DEBUG_MAX_DUMP 256  //!< Most bytes shown by one hex dump
#endif

namespace Svc {

//! \brief Prints debug messages through Fw::Logger when enabled
//!
//! Each message is prefixed with the name of the component using the protocol, e.g. "[uplink] ".
//! Every call does nothing while disabled, so protocols can call it unconditionally.
class FramingDebug {
  public:
    //! \param enabled: true to print messages
    //! \param name: prefix for messages, normally the component's instance name
    FramingDebug(bool enabled, const char* name);

    void setEnabled(bool enabled);
    bool isEnabled() const;

    //! \param name: prefix for messages. Must outlive this object (string literal or object name)
    void setName(const char* name);
    const char* getName() const;

    //! \brief print a printf-style message, adding the name prefix and a newline
    void log(const char* format, ...) const;

    //! \brief print bytes as hex, 16 per line, after a line with the label and byte count
    void hex(const char* label, const U8* data, U32 size) const;

    //! \brief print bytes of a ring buffer as hex without consuming them
    //! \param offset: first byte to print, counted from the start of the ring's data
    void hex(const char* label, const Types::CircularBuffer& ring, U32 offset, U32 size) const;

    //! \brief print one hex dump row of up to 16 bytes, for printing data as it arrives
    //! \param offset: offset shown at the start of the row
    void hexRow(U32 offset, const U8* bytes, U32 count) const;

    static const U32 BYTES_PER_ROW = 16;  //!< Most bytes printed by one hexRow call

    static const U32 MAX_HEX_STRING_BYTES = 64;  //!< Most bytes written by hexString

    //! \brief write bytes as space-separated hex ("de ad be ef"), for event arguments
    //! Writes at most MAX_HEX_STRING_BYTES bytes, which take 191 characters.
    static void hexString(Fw::StringBase& out, const U8* data, U32 size);

    //! \brief write bytes of a ring buffer as space-separated hex without consuming them
    //! \param offset: first byte to write, counted from the start of the ring's data
    static void hexString(Fw::StringBase& out, const Types::CircularBuffer& ring, U32 offset, U32 size);

    //! \brief write the name of a packet type (Fw::ComPacket::ComPacketType), e.g. "FW_PACKET_COMMAND"
    //! Writes "type N" for values outside the enum and "none" for negative values.
    static void packetTypeName(Fw::StringBase& out, I32 packetType);

  private:
    bool m_enabled;
    const char* m_name;
};

}  // namespace Svc
#endif  // SVC_FRAMING_DEBUG_HPP
