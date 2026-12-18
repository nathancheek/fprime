// ======================================================================
// \title  Framer.cpp
// \author mstarch
// \brief  cpp file for Framer component implementation class
//
// \copyright
// Copyright 2009-2022, by the California Institute of Technology.
// ALL RIGHTS RESERVED.  United States Government Sponsorship
// acknowledged.
//
// ======================================================================

#include <FpConfig.hpp>
#include <Svc/Framer/Framer.hpp>
#include "Fw/Logger/Logger.hpp"
#include "Fw/Types/String.hpp"
#include "Utils/Hash/Hash.hpp"

namespace Svc {

namespace {

//! Name of a driver send status for debug messages
const char* sendStatusName(const Drv::SendStatus& status) {
    switch (status.e) {
        case Drv::SendStatus::SEND_OK:
            return "SEND_OK";
        case Drv::SendStatus::SEND_RETRY:
            return "SEND_RETRY";
        case Drv::SendStatus::SEND_ERROR:
            return "SEND_ERROR";
        default:
            return "unknown SendStatus";
    }
}

}  // namespace

// ----------------------------------------------------------------------
// Construction, initialization, and destruction
// ----------------------------------------------------------------------

Framer ::Framer(const char* const compName)
    : FramerComponentBase(compName),
      FramingProtocolInterface(),
      m_protocol(nullptr),
      m_frame_sent(false),
      m_verbose_events(false),
      m_packet_descriptor(-1),
      m_packet_size(0),
      m_frames_sent(0),
      m_bytes_sent(0),
      m_send_failures(0) {}

Framer ::~Framer() {}

void Framer ::setup(FramingProtocol& protocol) {
    FW_ASSERT(this->m_protocol == nullptr);
    this->m_protocol = &protocol;
#if FW_OBJECT_NAMES == 1
    protocol.setDebugName(this->getObjName());  // Prefix debug messages with this instance's name
#endif
    protocol.setup(*this);
    // Show the counters on the ground from the start
    this->tlmWrite_Stats(FramerStats(this->m_frames_sent, this->m_bytes_sent, this->m_send_failures));
}

void Framer ::setVerboseEvents(bool enabled) {
    this->m_verbose_events = enabled;
}

void Framer ::SET_VERBOSE_EVENTS_cmdHandler(FwOpcodeType opCode, U32 cmdSeq, Fw::Enabled enabled) {
    this->m_verbose_events = (enabled == Fw::Enabled::ENABLED);
    this->cmdResponse_out(opCode, cmdSeq, Fw::CmdResponse::OK);
}

I32 Framer ::read_descriptor(const U8* const data, const U32 size) {
    if ((data == nullptr) || (size < sizeof(FwPacketDescriptorType))) {
        return -1;
    }
    // Descriptors are serialized big endian
    U32 descriptor = 0;
    for (U32 i = 0; i < sizeof(FwPacketDescriptorType); i++) {
        descriptor = (descriptor << 8) | data[i];
    }
    return static_cast<I32>(descriptor);
}

void Framer ::handle_framing(const U8* const data, const U32 size, Fw::ComPacket::ComPacketType packet_type) {
    FW_ASSERT(this->m_protocol != nullptr);
    this->m_frame_sent = false;  // Clear the flag to detect if frame was sent
    const FramingDebug& debug = this->m_protocol->debug();
    if (debug.isEnabled()) {
        Fw::String typeName;
        FramingDebug::packetTypeName(typeName, this->m_packet_descriptor);
        debug.log("framing %s packet, %lu bytes", typeName.toChar(), static_cast<unsigned long>(size));
    }
    this->m_protocol->frame(data, size, packet_type);
    if (!this->m_frame_sent) {
        debug.log("protocol sent no frame");
    }
    // If no frame was sent, Framer has the obligation to report success
    if (this->isConnected_comStatusOut_OutputPort(0) && (!this->m_frame_sent)) {
        Fw::Success status = Fw::Success::SUCCESS;
        this->comStatusOut_out(0, status);
    }
}

// ----------------------------------------------------------------------
// Handler implementations for user-defined typed input ports
// ----------------------------------------------------------------------

void Framer ::comIn_handler(const NATIVE_INT_TYPE portNum, Fw::ComBuffer& data, U32 context) {
    this->m_packet_descriptor = read_descriptor(data.getBuffAddr(), data.getBuffLength());
    this->m_packet_size = data.getBuffLength();
    this->handle_framing(data.getBuffAddr(), data.getBuffLength(), Fw::ComPacket::FW_PACKET_UNKNOWN);
}

void Framer ::bufferIn_handler(const NATIVE_INT_TYPE portNum, Fw::Buffer& fwBuffer) {
    this->m_packet_descriptor = static_cast<I32>(Fw::ComPacket::FW_PACKET_FILE);
    this->m_packet_size = fwBuffer.getSize();
    this->handle_framing(fwBuffer.getData(), fwBuffer.getSize(), Fw::ComPacket::FW_PACKET_FILE);
    // Deallocate the buffer after it was processed by the framing protocol
    this->bufferDeallocate_out(0, fwBuffer);
}

void Framer ::comStatusIn_handler(const NATIVE_INT_TYPE portNum, Fw::Success& condition) {
    if (this->isConnected_comStatusOut_OutputPort(portNum)) {
        this->comStatusOut_out(portNum, condition);
    }
}

// ----------------------------------------------------------------------
// Framing protocol implementations
// ----------------------------------------------------------------------

void Framer ::send(Fw::Buffer& outgoing) {
    FW_ASSERT(!this->m_frame_sent); // Prevent multiple sends per-packet
    const FramingDebug& debug = this->m_protocol->debug();
    const U32 outgoingSize = outgoing.getSize();  // Read before the driver takes the buffer
    // Print the frame before the driver takes the buffer
    debug.hex("sending frame", outgoing.getData(), outgoingSize);
    const Drv::SendStatus sendStatus = this->framedOut_out(0, outgoing);
    debug.log("sent %lu byte frame: %s", static_cast<unsigned long>(outgoingSize), sendStatusName(sendStatus));
    if (sendStatus.e == Drv::SendStatus::SEND_OK) {
        this->m_frames_sent++;
        this->m_bytes_sent += outgoingSize;
        this->tlmWrite_Stats(FramerStats(this->m_frames_sent, this->m_bytes_sent, this->m_send_failures));
        this->log_WARNING_LO_SendFailed_ThrottleClear();
        // Never report frames carrying events, so this framer can downlink its own events
        if (this->m_verbose_events &&
            (this->m_packet_descriptor != static_cast<I32>(Fw::ComPacket::FW_PACKET_LOG))) {
            Fw::String typeName;
            FramingDebug::packetTypeName(typeName, this->m_packet_descriptor);
            this->log_ACTIVITY_LO_FrameSent(typeName, this->m_packet_size, outgoingSize);
        }
    } else {
        this->m_send_failures++;
        this->tlmWrite_Stats(FramerStats(this->m_frames_sent, this->m_bytes_sent, this->m_send_failures));
        this->log_WARNING_LO_SendFailed(outgoingSize, static_cast<I32>(sendStatus.e));
    }
    if (sendStatus.e != Drv::SendStatus::SEND_OK) {
        // Note: if there is a data sending problem, an EVR likely wouldn't
        // make it down. Log the issue in hopes that
        // someone will see it.
        Fw::Logger::log("[ERROR] Failed to send framed data: %d\n", sendStatus.e);
    }
    this->m_frame_sent = true;  // A frame was sent
}

Fw::Buffer Framer ::allocate(const U32 size) {
    return this->framedAllocate_out(0, size);
}

}  // end namespace Svc
