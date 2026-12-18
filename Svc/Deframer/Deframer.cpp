// ======================================================================
// \title  Deframer.cpp
// \author mstarch, bocchino
// \brief  cpp file for Deframer component implementation class
//
// \copyright
// Copyright 2009-2022, by the California Institute of Technology.
// ALL RIGHTS RESERVED.  United States Government Sponsorship
// acknowledged.
//
// ======================================================================

#include <cstring>

#include "Fw/Com/ComPacket.hpp"
#include "Fw/Logger/Logger.hpp"
#include "Fw/Types/String.hpp"
#include <FpConfig.hpp>
#include "Svc/Deframer/Deframer.hpp"

namespace Svc {

// ----------------------------------------------------------------------
// Static assertions
// ----------------------------------------------------------------------

static_assert(
    DeframerCfg::POLL_BUFFER_SIZE > 0,
    "poll buffer size must be greater than zero"
);
static_assert(
    DeframerCfg::RING_BUFFER_SIZE > 0,
    "ring buffer size must be greater than zero"
);

namespace {
//! Most rejected frames sent in RejectedFrameData between valid frames
const U32 MAX_REJECTED_FRAME_DUMPS = 4;
}

namespace {

//! Name of a deframing status for debug messages
const char* statusName(DeframingProtocol::DeframingStatus status) {
    switch (status) {
        case DeframingProtocol::DEFRAMING_STATUS_SUCCESS:
            return "DEFRAMING_STATUS_SUCCESS";
        case DeframingProtocol::DEFRAMING_INVALID_SIZE:
            return "DEFRAMING_INVALID_SIZE";
        case DeframingProtocol::DEFRAMING_INVALID_CHECKSUM:
            return "DEFRAMING_INVALID_CHECKSUM";
        case DeframingProtocol::DEFRAMING_MORE_NEEDED:
            return "DEFRAMING_MORE_NEEDED";
        case DeframingProtocol::DEFRAMING_INVALID_FORMAT:
            return "DEFRAMING_INVALID_FORMAT";
        default:
            return "unknown DeframingStatus";
    }
}

}  // namespace

// ----------------------------------------------------------------------
// Construction, initialization, and destruction
// ----------------------------------------------------------------------

Deframer ::Deframer(const char* const compName) :
    DeframerComponentBase(compName),
    DeframingProtocolInterface(),
    m_protocol(nullptr),
    m_inRing(m_ringBuffer, sizeof m_ringBuffer),
    m_verboseEvents(false),
    m_dumpsLeft(MAX_REJECTED_FRAME_DUMPS),
    m_dumpedSkip(0),
    m_droppedCount(0),
    m_droppedStatus(DeframingProtocol::DEFRAMING_STATUS_SUCCESS),
    m_bytesReceived(0),
    m_framesRouted(0),
    m_bytesDropped(0),
    m_checksumFailures(0),
    m_sizeFailures(0),
    m_packetsDropped(0),
    m_receiveErrors(0)
{
    (void) memset(m_pollBuffer, 0, sizeof m_pollBuffer);
    (void) memset(m_dropped, 0, sizeof m_dropped);
}

Deframer ::~Deframer() {}

void Deframer ::setup(DeframingProtocol& protocol) {
    // Check that this is the first time we are calling setup
    FW_ASSERT(m_protocol == nullptr);
    // Assign the protocol passed in to m_protocol
    m_protocol = &protocol;
#if FW_OBJECT_NAMES == 1
    // Prefix debug messages with this instance's name
    protocol.setDebugName(this->getObjName());
#endif
    // Pass *this as the DeframingProtocolInstance to protocol setup
    // Deframer is derived from and implements DeframingProtocolInterface
    protocol.setup(*this);
    // Show the counters on the ground from the start
    writeStats();
}

void Deframer ::setVerboseEvents(bool enabled) {
    m_verboseEvents = enabled;
}

// ----------------------------------------------------------------------
// Command handler implementations
// ----------------------------------------------------------------------

void Deframer ::SET_VERBOSE_EVENTS_cmdHandler(FwOpcodeType opCode, U32 cmdSeq, Fw::Enabled enabled) {
    m_verboseEvents = (enabled == Fw::Enabled::ENABLED);
    this->cmdResponse_out(opCode, cmdSeq, Fw::CmdResponse::OK);
}

// ----------------------------------------------------------------------
// Handler implementations for user-defined typed input ports
// ----------------------------------------------------------------------

void Deframer ::cmdResponseIn_handler(
    NATIVE_INT_TYPE portNum,
    FwOpcodeType opcode,
    U32 cmdSeq,
    const Fw::CmdResponse& response
) {
    // Nothing to do
}

void Deframer ::framedIn_handler(
    const NATIVE_INT_TYPE portNum,
    Fw::Buffer& recvBuffer,
    const Drv::RecvStatus& recvStatus
) {
    // Check whether there is data to process
    if (recvStatus.e == Drv::RecvStatus::RECV_OK) {
        // There is: process the data
        processBuffer(recvBuffer);
    }
    else if (recvStatus.e == Drv::RecvStatus::RECV_ERROR) {
        m_receiveErrors++;
        writeStats();
        this->log_WARNING_LO_ReceiveError(static_cast<I32>(recvStatus.e), recvBuffer.getSize());
    }
    if ((recvStatus.e == Drv::RecvStatus::RECV_ERROR) && (m_protocol != nullptr)) {
        const FramingDebug& debug = m_protocol->debug();
        debug.log("driver receive error: dropping %lu bytes",
                  static_cast<unsigned long>(recvBuffer.getSize()));
        if ((recvBuffer.getData() != nullptr) && (recvBuffer.getSize() > 0)) {
            debug.hex("dropped by receive error", recvBuffer.getData(), recvBuffer.getSize());
        }
    }
    // Deallocate the buffer
    framedDeallocate_out(0, recvBuffer);
}

void Deframer ::schedIn_handler(
    const NATIVE_INT_TYPE portNum,
    U32 context
) {
    // Check for data
    Fw::Buffer buffer(m_pollBuffer, sizeof(m_pollBuffer));
    const Drv::PollStatus status = framedPoll_out(0, buffer);
    if (status.e == Drv::PollStatus::POLL_OK) {
        // Data exists: process it
        processBuffer(buffer);
    }
    else if (status.e == Drv::PollStatus::POLL_ERROR) {
        m_receiveErrors++;
        writeStats();
        this->log_WARNING_LO_ReceiveError(static_cast<I32>(status.e), 0);
        if (m_protocol != nullptr) {
            m_protocol->debug().log("driver poll error");
        }
    }
}

// ----------------------------------------------------------------------
// Implementation of DeframingProtocolInterface
// ----------------------------------------------------------------------

Fw::Buffer Deframer ::allocate(const U32 size)  {
    return bufferAllocate_out(0, size);
}

void Deframer ::route(Fw::Buffer& packetBuffer) {

    // Report bytes dropped before this frame, so the events arrive in order
    reportDropped();
    m_dumpedSkip = 0;
    m_dumpsLeft = MAX_REJECTED_FRAME_DUMPS;
    m_framesRouted++;
    // A valid frame arrived: let the warnings report the next problem
    this->log_WARNING_LO_BytesDropped_ThrottleClear();
    this->log_WARNING_LO_FrameRejected_ThrottleClear();
    this->log_WARNING_LO_PacketDropped_ThrottleClear();
    this->log_WARNING_LO_ReceiveError_ThrottleClear();

    // Read the packet type from the packet buffer
    FwPacketDescriptorType packetType = Fw::ComPacket::FW_PACKET_UNKNOWN;
    Fw::SerializeStatus status = Fw::FW_SERIALIZE_OK;
    {
        Fw::SerializeBufferBase& serial = packetBuffer.getSerializeRepr();
        status = serial.setBuffLen(packetBuffer.getSize());
        FW_ASSERT(status == Fw::FW_SERIALIZE_OK);
        status = serial.deserialize(packetType);
    }

    // Whether to deallocate the packet buffer
    bool deallocate = true;

    // Process the packet
    if (status == Fw::FW_SERIALIZE_OK) {
        U8 *const packetData = packetBuffer.getData();
        const U32 packetSize = packetBuffer.getSize();
        Fw::String typeName;
        FramingDebug::packetTypeName(typeName, static_cast<I32>(packetType));
        m_protocol->debug().log("routing %s packet, %lu bytes", typeName.toChar(),
                                static_cast<unsigned long>(packetSize));
        if (m_verboseEvents) {
            Fw::String hex;
            FramingDebug::hexString(hex, packetData, (packetSize < 16) ? packetSize : 16);
            this->log_ACTIVITY_LO_FrameRouted(typeName, packetSize, hex);
        }
        switch (packetType) {
            // Handle a command packet
            case Fw::ComPacket::FW_PACKET_COMMAND: {
                // Allocate a com buffer on the stack
                Fw::ComBuffer com;
                // Copy the contents of the packet buffer into the com buffer
                status = com.setBuff(packetData, packetSize);
                if (status == Fw::FW_SERIALIZE_OK) {
                    // Send the com buffer
                    comOut_out(0, com, 0);
                }
                else {
                    Fw::Logger::log(
                        "[ERROR] Serializing com buffer failed with status %d\n",
                        status
                    );
                    m_protocol->debug().hex("dropped command packet", packetData, packetSize);
                    reportPacketDropped("command too large for a com buffer", packetType, packetData, packetSize);
                }
                break;
            }
            // Handle a file packet
            case Fw::ComPacket::FW_PACKET_FILE: {
                // If the file uplink output port is connected,
                // send the file packet. Otherwise take no action.
                if (isConnected_bufferOut_OutputPort(0)) {
                    // Shift the packet buffer to skip the packet type
                    // The FileUplink component does not expect the packet
                    // type to be there.
                    packetBuffer.setData(packetData + sizeof(packetType));
                    packetBuffer.setSize(static_cast<U32>(packetSize - sizeof(packetType)));
                    // Send the packet buffer
                    bufferOut_out(0, packetBuffer);
                    // Transfer ownership of the buffer to the receiver
                    deallocate = false;
                }
                else {
                    m_protocol->debug().log("dropping file packet: bufferOut is not connected");
                    reportPacketDropped("file packet with bufferOut not connected", packetType, packetData,
                                        packetSize);
                }
                break;
            }
            // Take no action for other packet types
            default:
                m_protocol->debug().log("dropping packet with unknown type %ld", static_cast<long>(packetType));
                m_protocol->debug().hex("dropped packet", packetData, packetSize);
                reportPacketDropped("unknown packet type", packetType, packetData, packetSize);
                break;
        }
    }
    else {
        Fw::Logger::log(
            "[ERROR] Deserializing packet type failed with status %d\n",
            status
        );
        m_protocol->debug().hex("dropped packet", packetBuffer.getData(), packetBuffer.getSize());
        reportPacketDropped("packet type unreadable", static_cast<FwPacketDescriptorType>(-1), packetBuffer.getData(), packetBuffer.getSize());
    }

    if (deallocate) {
        // Deallocate the packet buffer
        bufferDeallocate_out(0, packetBuffer);
    }

}

// ----------------------------------------------------------------------
// Helper methods
// ----------------------------------------------------------------------

void Deframer ::processBuffer(Fw::Buffer& buffer) {

    const U32 bufferSize = buffer.getSize();
    U8 *const bufferData = buffer.getData();
    // Current offset into buffer
    U32 offset = 0;
    // Remaining data in buffer
    U32 remaining = bufferSize;

    if (m_protocol != nullptr) {
        const FramingDebug& debug = m_protocol->debug();
        debug.log("received %lu bytes, ring has %lu bytes and %lu free",
                  static_cast<unsigned long>(bufferSize),
                  static_cast<unsigned long>(m_inRing.get_allocated_size()),
                  static_cast<unsigned long>(m_inRing.get_free_size()));
        debug.hex("received", bufferData, bufferSize);
    }
    m_bytesReceived += bufferSize;
    if (m_verboseEvents) {
        Fw::String hex;
        FramingDebug::hexString(hex, bufferData, (bufferSize < 32) ? bufferSize : 32);
        this->log_ACTIVITY_LO_DataReceived(bufferSize, m_inRing.get_allocated_size(), hex);
    }

    for (U32 i = 0; i < bufferSize; ++i) {
        // If there is no data left, exit the loop
        if (remaining == 0) {
            break;
        }
        // Compute the size of data to serialize
        const NATIVE_UINT_TYPE ringFreeSize = m_inRing.get_free_size();
        const NATIVE_UINT_TYPE serSize = (ringFreeSize <= remaining) ?
            ringFreeSize : static_cast<NATIVE_UINT_TYPE>(remaining);
        // Serialize data into the ring buffer
        const Fw::SerializeStatus status =
            m_inRing.serialize(&bufferData[offset], serSize);
        // If data does not fit, there is a coding error
        FW_ASSERT(
            status == Fw::FW_SERIALIZE_OK,
            static_cast<FwAssertArgType>(status),
            static_cast<FwAssertArgType>(offset),
            static_cast<FwAssertArgType>(serSize));
        // Process the data
        processRing();
        // Update buffer offset and remaining
        offset += serSize;
        remaining -= serSize;
    }

    // In every iteration, either remaining == 0 and we break out
    // of the loop, or we consume at least one byte from the buffer.
    // So there should be no data left in the buffer.
    FW_ASSERT(remaining == 0, static_cast<FwAssertArgType>(remaining));

    // Write the counters once per buffer, instead of for every byte
    writeStats();
}

void Deframer ::processRing() {

    FW_ASSERT(m_protocol != nullptr);

    // The number of remaining bytes in the ring buffer
    U32 remaining = 0;
    // The protocol status
    DeframingProtocol::DeframingStatus status =
        DeframingProtocol::DEFRAMING_STATUS_SUCCESS;
    // The ring buffer capacity
    const NATIVE_UINT_TYPE ringCapacity = m_inRing.get_capacity();

    // Debug messages
    const FramingDebug& debug = m_protocol->debug();

    // Process the ring buffer looking for at least the header
    for (U32 i = 0; i < ringCapacity; i++) {
        // Get the number of bytes remaining in the ring buffer
        remaining = m_inRing.get_allocated_size();
        // If there are none, we are done
        if (remaining == 0) {
            break;
        }
        // Needed is an out-only variable
        // Initialize it to zero
        U32 needed = 0;
        // Call the deframe method of the protocol, getting
        // needed and status
        status = m_protocol->deframe(m_inRing, needed);
        // Deframing protocol must not consume data in the ring buffer
        FW_ASSERT(
            m_inRing.get_allocated_size() == remaining,
            static_cast<FwAssertArgType>(m_inRing.get_allocated_size()),
            static_cast<FwAssertArgType>(remaining)
        );
        // On successful deframing, consume data from the ring buffer now
        if (status == DeframingProtocol::DEFRAMING_STATUS_SUCCESS) {
            // If deframing succeeded, protocol should set needed
            // to a non-zero value
            FW_ASSERT(needed != 0);
            FW_ASSERT(
                needed <= remaining,
                static_cast<FwAssertArgType>(needed),
                static_cast<FwAssertArgType>(remaining));
            m_inRing.rotate(needed);
            FW_ASSERT(
                m_inRing.get_allocated_size() == remaining - needed,
                static_cast<FwAssertArgType>(m_inRing.get_allocated_size()),
                static_cast<FwAssertArgType>(remaining),
                static_cast<FwAssertArgType>(needed)
            );
        }
        // More data needed
        else if (status == DeframingProtocol::DEFRAMING_MORE_NEEDED) {
            // Deframing protocol should not report "more is needed"
            // unless more is needed
            FW_ASSERT(
                needed > remaining,
                static_cast<FwAssertArgType>(needed),
                static_cast<FwAssertArgType>(remaining));
            debug.log("%s: ring has %lu bytes, needed %lu", statusName(status),
                      static_cast<unsigned long>(remaining), static_cast<unsigned long>(needed));
            if (m_verboseEvents) {
                this->log_ACTIVITY_LO_MoreNeeded(remaining, needed);
            }
            // Break out of loop: suspend deframing until we receive
            // another buffer
            break;
        }
        // Error occurred
        else {
            if ((status == DeframingProtocol::DEFRAMING_INVALID_CHECKSUM) ||
                (status == DeframingProtocol::DEFRAMING_INVALID_SIZE)) {
                // Report bytes dropped before this frame, then the frame
                reportDropped();
                if (status == DeframingProtocol::DEFRAMING_INVALID_CHECKSUM) {
                    m_checksumFailures++;
                } else {
                    m_sizeFailures++;
                }
                const U32 tailSize = 8;
                Fw::String statusText(statusName(status));
                Fw::String head;
                Fw::String tail;
                FramingDebug::hexString(head, m_inRing, 0, 24);
                if ((needed >= tailSize) && (needed <= remaining)) {
                    FramingDebug::hexString(tail, m_inRing, needed - tailSize, tailSize);
                }
                this->log_WARNING_LO_FrameRejected(statusText, remaining, needed, head, tail);
                // Send the whole frame when the ring holds it
                if ((status == DeframingProtocol::DEFRAMING_INVALID_CHECKSUM) && (needed > 0) &&
                    (needed <= remaining) && (m_dumpsLeft > 0)) {
                    m_dumpsLeft--;
                    dumpRejectedFrame(needed);
                    m_dumpedSkip = needed;
                }
            }
            recordDropped(status);
            if (debug.isEnabled()) {
                U8 byte = 0;
                (void) m_inRing.peek(byte, 0);
                debug.log("dropped 0x%02x (%s)", static_cast<unsigned int>(byte), statusName(status));
            }
            // Skip one byte of bad data
            m_inRing.rotate(1);
            FW_ASSERT(
                m_inRing.get_allocated_size() == remaining - 1,
                static_cast<FwAssertArgType>(m_inRing.get_allocated_size()),
                static_cast<FwAssertArgType>(remaining)
            );
            // Log checksum errors
            // This is likely a real error, not an artifact of other data corruption
            if (status == DeframingProtocol::DEFRAMING_INVALID_CHECKSUM) {
                Fw::Logger::log("[ERROR] Deframing checksum validation failed\n");
            }
        }
    }

    // If more not needed, circular buffer should be empty
    if (status != DeframingProtocol::DEFRAMING_MORE_NEEDED) {
        FW_ASSERT(remaining == 0, static_cast<FwAssertArgType>(remaining));
    }

}

void Deframer ::recordDropped(DeframingProtocol::DeframingStatus status) {
    m_bytesDropped++;
    // Leave out bytes already sent in RejectedFrameData
    if (m_dumpedSkip > 0) {
        m_dumpedSkip--;
        return;
    }
    // Each BytesDropped event reports one status
    if ((m_droppedCount > 0) && (status != m_droppedStatus)) {
        reportDropped();
    }
    if (m_droppedCount == 0) {
        m_droppedStatus = status;
    }
    (void) m_inRing.peek(m_dropped[m_droppedCount], 0);
    m_droppedCount++;
    if (m_droppedCount == FramingDebug::MAX_HEX_STRING_BYTES) {
        reportDropped();
    }
}

void Deframer ::reportDropped() {
    if (m_droppedCount == 0) {
        return;
    }
    Fw::String statusText(statusName(m_droppedStatus));
    Fw::String hex;
    FramingDebug::hexString(hex, m_dropped, m_droppedCount);
    this->log_WARNING_LO_BytesDropped(m_droppedCount, statusText, hex);
    m_droppedCount = 0;
}

void Deframer ::reportPacketDropped(const char* reason, FwPacketDescriptorType packetType, const U8* data,
                                    U32 size) {
    m_packetsDropped++;
    Fw::String typeName;
    FramingDebug::packetTypeName(typeName, static_cast<I32>(packetType));
    Fw::String reasonText(reason);
    Fw::String hex;
    if (data != nullptr) {
        FramingDebug::hexString(hex, data, (size < 32) ? size : 32);
    }
    this->log_WARNING_LO_PacketDropped(typeName, reasonText, size, hex);
}

void Deframer ::dumpRejectedFrame(U32 size) {
    for (U32 offset = 0; offset < size; offset += FramingDebug::MAX_HEX_STRING_BYTES) {
        Fw::String hex;
        FramingDebug::hexString(hex, m_inRing, offset, size - offset);  // Writes at most 64 bytes
        this->log_WARNING_LO_RejectedFrameData(offset, size, hex);
    }
}

void Deframer ::writeStats() {
    const DeframerStats stats(m_bytesReceived, m_framesRouted, m_bytesDropped, m_checksumFailures,
                              m_sizeFailures, m_packetsDropped, m_receiveErrors);
    this->tlmWrite_Stats(stats);
}

}  // end namespace Svc
