// ======================================================================
// \title  FramingProtocol.cpp
// \author mstarch
// \brief  cpp file for FramingProtocol class
//
// \copyright
// Copyright 2009-2021, by the California Institute of Technology.
// ALL RIGHTS RESERVED.  United States Government Sponsorship
// acknowledged.
//
// ======================================================================


#include "FramingProtocol.hpp"
#include "FramingProtocolInterface.hpp"

namespace Svc {

FramingProtocol::FramingProtocol(bool debug) : m_interface(nullptr), m_debug(debug, "Framer") {}

void FramingProtocol::setup(FramingProtocolInterface& interface) {
    FW_ASSERT(m_interface == nullptr);
    m_interface = &interface;
}

void FramingProtocol::setDebug(bool debug) {
    m_debug.setEnabled(debug);
}

bool FramingProtocol::isDebug() const {
    return m_debug.isEnabled();
}

void FramingProtocol::setDebugName(const char* name) {
    m_debug.setName(name);
}

const FramingDebug& FramingProtocol::debug() const {
    return m_debug;
}
}
