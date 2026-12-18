module Svc {

  @ Deframer counters, sent as one telemetry channel
  struct DeframerStats {
    bytesReceived: U32 @< Bytes received from the driver
    framesRouted: U32 @< Valid frames routed
    bytesDropped: U32 @< Bytes dropped while looking for a valid frame
    checksumFailures: U32 @< Frames rejected for their checksum
    sizeFailures: U32 @< Frames rejected for their size
    packetsDropped: U32 @< Valid frames dropped after deframing
    receiveErrors: U32 @< Driver receive or poll errors
  }

  @ A component for deframing input received from the ground
  @ via a byte stream driver, which may be active or passive
  passive component Deframer {

    # ----------------------------------------------------------------------
    # Receiving framed data via push
    # ----------------------------------------------------------------------

    @ Port for receiving frame buffers FB pushed from the byte stream driver.
    @ After using a buffer FB received on this port, Deframer deallocates it
    @ by invoking framedDeallocate.
    guarded input port framedIn: Drv.ByteStreamRecv

    @ Port for deallocating buffers received on framedIn.
    output port framedDeallocate: Fw.BufferSend

    # ----------------------------------------------------------------------
    # Receiving framed data via poll
    # ----------------------------------------------------------------------

    @ Schedule in port, driven by a rate group.
    guarded input port schedIn: Svc.Sched

    @ Port that polls for data from the byte stream driver.
    @ Deframer invokes this port on its schedIn cycle, if it is connected.
    @ No allocation or occurs when invoking this port.
    @ The data transfer uses a pre-allocated frame buffer
    @ owned by Deframer.
    output port framedPoll: Drv.ByteStreamPoll

    # ----------------------------------------------------------------------
    # Memory management for deframing and for sending file packets
    # ----------------------------------------------------------------------

    @ Port for allocating Fw::Buffer objects from a buffer manager.
    @ When Deframer invokes this port, it receives a packet buffer PB and
    @ takes ownership of it. It uses PB internally for deframing.
    @ Then one of two things happens:
    @
    @ 1. PB contains a file packet, which Deframer sends on bufferOut.
    @    In this case ownership of PB passes to the receiver.
    @
    @ 2. PB does not contain a file packet, or bufferOut is unconnected.
    @    In this case Deframer deallocates PB on bufferDeallocate.
    output port bufferAllocate: Fw.BufferGet

    @ Port for sending file packets (case 1 above).
    @ The file packets are wrapped in Fw::Buffer objects allocated with
    @ bufferAllocate.
    @ Ownership of the Fw::Buffer passes to the receiver, which is
    @ responsible for the deallocation.
    output port bufferOut: Fw.BufferSend

    @ Port for deallocating temporary buffers allocated with
    @ bufferAllocate (case 2 above). Deallocation occurs here
    @ when there is nothing to send on bufferOut.
    output port bufferDeallocate: Fw.BufferSend

    # ----------------------------------------------------------------------
    # Sending command packets and receiving command responses
    # ----------------------------------------------------------------------

    @ Port for sending command packets as Com buffers.
    output port comOut: Fw.Com

    @ Port for receiving command responses from a command dispatcher.
    @ Invoking this port does nothing. The port exists to allow the matching
    @ connection in the topology.
    sync input port cmdResponseIn: Fw.CmdResponse

    # ----------------------------------------------------------------------
    # Debug events, telemetry and commands
    # ----------------------------------------------------------------------

    @ Port for sending events
    event port logOut

    @ Port for sending text events
    text event port logTextOut

    @ Port for getting the time
    time get port timeCaller

    @ Port for sending telemetry
    telemetry port tlmOut

    @ Port for receiving commands
    command recv port cmdIn

    @ Port for registering commands
    command reg port cmdRegOut

    @ Port for sending command responses
    command resp port cmdResponseOut

    @ Enable or disable the verbose events DataReceived, MoreNeeded and FrameRouted.
    @ They are off at startup.
    sync command SET_VERBOSE_EVENTS(
                                     enabled: Fw.Enabled @< Whether to send verbose events
                                   ) \
      opcode 0

    @ Bytes dropped while looking for a valid frame, all for the same status. Sent for every
    @ 64 bytes dropped, when the status changes, and before routing the next valid frame or
    @ reporting the next rejected frame. Bytes already sent in RejectedFrameData are left out
    event BytesDropped(
                        count: U32 @< Number of bytes dropped
                        status: string size 32 @< Deframing status that dropped them
                        $bytes: string size 192 @< Dropped bytes as hex
                      ) \
      severity warning low \
      format "Dropped {} bytes ({}): {}" \
      throttle 40

    @ The protocol rejected a frame for its checksum or size
    event FrameRejected(
                         status: string size 32 @< Deframing status
                         ringBytes: U32 @< Bytes in the ring buffer
                         needed: U32 @< Bytes the protocol said it needed
                         head: string size 96 @< First 24 bytes of the ring as hex
                         tail: string size 96 @< Last 8 bytes of the frame as hex, when the ring holds it
                       ) \
      severity warning low \
      format "Rejected frame ({}): ring has {} bytes, needed {}, head: {}, tail: {}" \
      throttle 20

    @ The whole frame rejected for its checksum, 64 bytes per event, sent after FrameRejected.
    @ Sent for at most 4 rejected frames between valid frames
    event RejectedFrameData(
                             offset: U32 @< Offset of these bytes in the frame
                             total: U32 @< Frame size in bytes
                             $bytes: string size 192 @< Up to 64 frame bytes as hex
                           ) \
      severity warning low \
      format "Rejected frame data at offset {} of {} bytes: {}"

    @ A valid frame was dropped after deframing
    event PacketDropped(
                         packetType: string size 32 @< Packet type
                         reason: string size 48 @< Why the packet was dropped
                         $size: U32 @< Packet size in bytes
                         $bytes: string size 96 @< First 32 bytes of the packet as hex
                       ) \
      severity warning low \
      format "Dropped {} packet ({}), {} bytes: {}" \
      throttle 20

    @ The driver reported an error receiving or polling
    event ReceiveError(
                        status: I32 @< Drv.RecvStatus or Drv.PollStatus value
                        $size: U32 @< Bytes in the buffer from the driver
                      ) \
      severity warning low \
      format "Driver receive error, status {}, {} bytes dropped" \
      throttle 20

    @ Verbose: data received from the driver
    event DataReceived(
                        $size: U32 @< Bytes received
                        ringBytes: U32 @< Bytes in the ring buffer before adding them
                        $bytes: string size 96 @< First 32 bytes received as hex
                      ) \
      severity activity low \
      format "Received {} bytes, ring had {}: {}"

    @ Verbose: the protocol needs more data to deframe
    event MoreNeeded(
                      ringBytes: U32 @< Bytes in the ring buffer
                      needed: U32 @< Bytes the protocol said it needed
                    ) \
      severity activity low \
      format "DEFRAMING_MORE_NEEDED: ring has {} bytes, needed {}"

    @ Verbose: a valid frame was routed
    event FrameRouted(
                       packetType: string size 32 @< Packet type
                       $size: U32 @< Packet size in bytes
                       $bytes: string size 96 @< First 16 bytes of the packet as hex
                     ) \
      severity activity low \
      format "Routed {} packet, {} bytes: {}"

    @ Deframer counters
    telemetry Stats: DeframerStats

  }

}
