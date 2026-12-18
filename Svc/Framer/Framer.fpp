module Svc {

  @ Framer counters, sent as one telemetry channel
  struct FramerStats {
    framesSent: U32 @< Frames sent to the driver
    bytesSent: U32 @< Bytes of frames sent to the driver
    sendFailures: U32 @< Frames the driver failed to send
  }

  @ A component for framing input for transmission to the ground
  passive component Framer {

    # ----------------------------------------------------------------------
    # Receiving packets
    # ----------------------------------------------------------------------

    @ Port for receiving data packets of any type stored in statically-sized
    @ Fw::Com buffers
    guarded input port comIn: Fw.Com

    @ Port for receiving file packets stored in dynamically-sized
    @ Fw::Buffer objects
    guarded input port bufferIn: Fw.BufferSend

    # ----------------------------------------------------------------------
    # Allocation and deallocation of buffers
    # ----------------------------------------------------------------------

    @ Port for deallocating buffers received on bufferIn, after
    @ copying packet data to the frame buffer
    output port bufferDeallocate: Fw.BufferSend

    @ Port for allocating buffers to hold framed data
    output port framedAllocate: Fw.BufferGet

    # ----------------------------------------------------------------------
    # Sending frame data
    # ----------------------------------------------------------------------

    @ Port for sending buffers containing framed data. Ownership of the
    @ buffer passes to the receiver.
    output port framedOut: Drv.ByteStreamSend

    # ----------------------------------------------------------------------
    # Handling of of ready signals
    # ----------------------------------------------------------------------

    @ Port receiving the general status from the downstream component
    @ indicating it is ready or not-ready for more input
    sync input port comStatusIn: Fw.SuccessCondition

    @ Port receiving indicating the status of framer for receiving more data
    output port comStatusOut: Fw.SuccessCondition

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

    @ Enable or disable the verbose event FrameSent. It is off at startup, and never sent
    @ for frames that carry events, so enabling it on the framer that downlinks events
    @ can't cause a loop
    sync command SET_VERBOSE_EVENTS(
                                     enabled: Fw.Enabled @< Whether to send verbose events
                                   ) \
      opcode 0

    @ The driver failed to send a frame
    event SendFailed(
                      $size: U32 @< Frame size in bytes
                      status: I32 @< Drv.SendStatus value
                    ) \
      severity warning low \
      format "Failed to send {} byte frame, status {}" \
      throttle 10

    @ Verbose: a frame was sent
    event FrameSent(
                     packetType: string size 32 @< Packet type
                     payloadSize: U32 @< Packet size in bytes
                     frameSize: U32 @< Frame size in bytes
                   ) \
      severity activity low \
      format "Sent {} packet: {} byte payload, {} byte frame"

    @ Framer counters
    telemetry Stats: FramerStats

  }

}
