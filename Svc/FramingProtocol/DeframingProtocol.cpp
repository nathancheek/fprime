// ======================================================================
// \title  DeframingProtocol.cpp
// \author mstarch
// \brief  cpp file for DeframingProtocol class
//
// \copyright
// Copyright 2009-2021, by the California Institute of Technology.
// ALL RIGHTS RESERVED.  United States Government Sponsorship
// acknowledged.
//
// ======================================================================


#include "DeframingProtocol.hpp"
#include "DeframingProtocolInterface.hpp"

namespace Svc {

DeframingProtocol::DeframingProtocol(bool debug) : m_interface(nullptr), m_debug(debug, "Deframer") {}

void DeframingProtocol::setup(DeframingProtocolInterface& interface) {
    FW_ASSERT(m_interface == nullptr);
    m_interface = &interface;
}

void DeframingProtocol::setDebug(bool debug) {
    m_debug.setEnabled(debug);
}

bool DeframingProtocol::isDebug() const {
    return m_debug.isEnabled();
}

void DeframingProtocol::setDebugName(const char* name) {
    m_debug.setName(name);
}

const FramingDebug& DeframingProtocol::debug() const {
    return m_debug;
}
}
