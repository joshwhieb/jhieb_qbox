/*
 * This file is part of libqbox
 * Copyright (c) 2022-2023 Qualcomm Innovation Center, Inc. All Rights Reserved.
 * Author: GreenSocs 2020
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifndef _LIBQBOX_COMPONENTS_IRQ_CTRL_ARM_GICV3_ITS_H
#define _LIBQBOX_COMPONENTS_IRQ_CTRL_ARM_GICV3_ITS_H

#include <sstream>

#include <systemc>
#include <cci_configuration>

//#include <global_peripheral_initiator.h>
#include <libqemu-cxx/libqemu-cxx.h>

#include <device.h>
#include <ports/target.h>
#include <ports/qemu-initiator-signal-socket.h>
#include <ports/qemu-target-signal-socket.h>
#include <qemu-instance.h>
#include <module_factory_registery.h>


#include <arm_gicv3.h>

class arm_gicv3_its : public QemuDevice
{

protected:
    arm_gicv3* parent_gicv3;

public:

    // Memory-mapped register interfaces
    QemuTargetSocket<> control_iface;      // GITS_* control registers
    //QemuTargetSocket<> translation_iface;  // GITS_TRANSLATER register

    arm_gicv3_its(const sc_core::sc_module_name& name, sc_core::sc_object* o, sc_core::sc_object* gicv3)
        : arm_gicv3_its(name, *(dynamic_cast<QemuInstance*>(o)), *(dynamic_cast<arm_gicv3*>(gicv3)))
    {
    }

    arm_gicv3_its(const sc_core::sc_module_name& name, QemuInstance& inst, arm_gicv3& gicv3)
        : QemuDevice(name, inst, "arm-gicv3-its")
        , parent_gicv3(&gicv3)
        , control_iface("control_iface", inst)
        //, translation_iface("translation_iface", inst)
    {
    }

    void before_end_of_elaboration()
    {
        QemuDevice::before_end_of_elaboration();
        
        if (parent_gicv3) {
            m_dev.set_prop_link("parent-gicv3", parent_gicv3->get_qemu_dev());
            SCP_INFO(()) << "Linked ITS to parent GICv3: " << parent_gicv3->name();
        } else {
            SCP_FATAL(()) << "No parent GICv3 specified for ITS.";
        }
    }

    void end_of_elaboration() override
    {
        QemuDevice::set_sysbus_as_parent_bus();
        QemuDevice::end_of_elaboration();

        qemu::SysBusDevice sbd(m_dev);

        // Initialize memory regions
        // Region 0: ITS control registers (GITS_CTLR, GITS_TYPER, GITS_BASER, etc.)
        control_iface.init(sbd, 0);

        // Region 1: ITS translation register (GITS_TRANSLATER)
        //translation_iface.init(sbd, 1);

        SCP_INFO(()) << "ARM GICv3 ITS initialized";
        //SCP_INFO(()) << "  Control interface:     " 
        //            << std::hex << "0x" << control_iface.get_address()
        //            << " (size: 0x" << control_iface.get_size() << ")";
        //SCP_INFO(()) << "  Translation interface: " 
        //            << std::hex << "0x" << translation_iface.get_address()
        //            << " (size: 0x" << translation_iface.get_size() << ")";
    }
};

extern "C" void module_register();
#endif
