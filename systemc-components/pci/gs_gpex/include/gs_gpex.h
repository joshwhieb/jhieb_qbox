/*
 * Copyright (c) 2025 Qualcomm Innovation Center, Inc. All Rights Reserved.
 * Author: jhieb@micron.com 2025
 *
 * SPDX-License-Identifier: BSD-3-Clause
 */

#ifndef _GREENSOCS_BASE_COMPONENTS_GPEX_H
#define _GREENSOCS_BASE_COMPONENTS_GPEX_H


#include <fstream>
#include <memory>

#include <cci_configuration>
#include <systemc>
#include <tlm>
#include <tlm_utils/multi_passthrough_target_socket.h>
#include <tlm_utils/multi_passthrough_initiator_socket.h>

#include <scp/report.h>
#include <scp/helpers.h>

#include <loader.h>
#include <memory_services.h>

#include <tlm-extensions/shmem_extension.h>
#include <module_factory_registery.h>
#include <tlm_sockets_buswidth.h>
#include <unordered_map>

// TODO(jhieb) kind of a hack for now till i figure out the pci device base class.
#include "tlm-modules/pcie-controller.h"

#ifndef _WIN32
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#endif

// TODO(jhieb) this is just a copy of the qemu registers for now.  Need to figure out long term arch/cleanliness.
#include "pci_regs.h"
#include "pci_ids.h"
#include "pci_tlps.h"
/* Size of the standard PCI config space */
#define PCI_CONFIG_SPACE_SIZE 0x1000

namespace gs {

/**
 * @class gs_gpex
 *
 * @brief A gs_gpex pci root component used for connecting SystemC PCI devices to.
 *
 * @details TODO(jhieb) document
 */
template <unsigned int BUSWIDTH = DEFAULT_TLM_BUSWIDTH>
class gs_gpex : public sc_core::sc_module
{

    SCP_LOGGER(());

private:
    uint8_t config[PCI_CONFIG_SPACE_SIZE] = {}; // init to 0.
    sc_event e_wait_for_device_resp;
    tlm::tlm_generic_payload* dev_resp;

protected:

    void get_bdf_from_address(uint64_t addr, uint8_t &bus, uint8_t &device, uint8_t &function){
        // BDF in ECAM address: ECAM_BASE + (Bus << 20) + (Device << 15) + (Function << 12)
        bus = (addr >> 20) & 0xff;
        device = (addr >> 15) & 0x1f;
        function = (addr >> 12) & 0x7;
    }

    void b_transport_ecam(int id, tlm::tlm_generic_payload& txn, sc_core::sc_time& delay){
        unsigned int len = txn.get_data_length();
        unsigned char* ptr = txn.get_data_ptr();
        sc_dt::uint64 addr = txn.get_address();
        unsigned char* byt = txn.get_byte_enable_ptr();
        unsigned int bel = txn.get_byte_enable_length();
        uint8_t bus,device,function;
        
        //SCP_INFO() << "ECAM Root " << get_txn_command_str(txn) << " to address: 0x" << std::hex << addr << " len: 0x" << std::hex << len;
        switch (txn.get_command()) {
            case tlm::TLM_READ_COMMAND:
                // TODO(jhieb) any other cases that could happen in the root configuration space vs BDF exploration?    
                if(addr < PCI_CONFIG_SPACE_SIZE){
                    memcpy(ptr, config+addr, len);
                } else {
                    get_bdf_from_address(addr, bus, device, function);
                    //SCP_INFO() << "Root config " << get_txn_command_str(txn) << " bus: 0x" << std::hex << static_cast<int>(bus) << " dev: 0x" << std::hex << static_cast<int>(device) << " fn: 0x" << std::hex << static_cast<int>(function);
                    
                    if((addr & 0xFFF) == 0x34 || (addr & 0xFFF) == 0xF8 || (addr & 0xFFF) == 0xbe || (addr & 0xFFF) == 0xbc){
                        SCP_INFO() << "CAP PTR READ";
                        get_bdf_from_address(addr, bus, device, function);
                    }

                                        
                    if((addr & 0xFFF) == 0xF8){
                        SCP_INFO() << "CAP PTR READ";
                        get_bdf_from_address(addr, bus, device, function);
                    }

                    if((addr & 0xFFF) == 0xbe){
                        SCP_INFO() << "CAP PTR READ";
                        get_bdf_from_address(addr, bus, device, function);
                    }
                    
                    if((addr & 0xFFF) == 0xfa){
                        SCP_INFO() << "CAP PTR READ";
                        get_bdf_from_address(addr, bus, device, function);
                    }

                    if((addr & 0xFFF) == 0x6){
                        SCP_INFO() << "PCI STS READ";
                        get_bdf_from_address(addr, bus, device, function);
                    }


                    if(device <= devices.size()){
                        // TODO(Jhieb) why isn't the TLP transferred from the CPU to the router then gpex??
                        // Need to build out the TLP in the txn data for the pcie controller to process.
                        TLPHeader3DW tlp_header;
                        // DW0: Format and Type
                        tlp_header.dword0.fmt = 0x00;      // 3DW header, no data
                        tlp_header.dword0.type = 0x04;     // Configuration Read Type 0
                        tlp_header.dword0.tc = 0x0;        // Traffic Class 0
                        tlp_header.dword0.length = 1;      // Requesting 1 DWORD (4 bytes)
                        tlp_header.dword0.at = 0x0;        // Address Type: untranslated
                        tlp_header.dword0.attr = 0x0;      // No Relaxed Ordering, No Snoop
                        tlp_header.dword0.ep = 0;          // Not poisoned
                        tlp_header.dword0.td = 0;          // No TLP digest
                        tlp_header.dword0.th = 0;          // No processing hints
                        tlp_header.dword0.ln = 0;          // Not a lightweight notification
                        
                        // DW1: Requester ID and Byte Enables
                        tlp_header.dword1.first_be = calculate_first_be(addr & 0x3FF, len);  // Enable all 4 bytes (DWORD-aligned read)
                        tlp_header.dword1.last_be = calculate_last_be(addr & 0x3FF, len);   // Single DWORD, so last_be = 0
                        tlp_header.dword1.tag = 0x00;      // Transaction tag (could increment for tracking)
                        tlp_header.dword1.requester_id = 0x0000;  // Root complex ID (Bus 0, Dev 0, Func 0)
                        
                        // DW2: Target BDF and Register Address
                        tlp_header.dword2.bus = bus;
                        tlp_header.dword2.device = device;
                        tlp_header.dword2.function = function;
                        tlp_header.dword2.reg_num = 0;     // Must be 0 for DWORD-aligned access
                        tlp_header.dword2.reg_offset = (addr >> 2) & 0x3FF;  // DWORD offset (bits 11:2)
                        tlp_header.dword2.reserved = 0;
                        
                        // Convert to big-endian (network byte order) for PCIe wire format
                        tlp_header.to_big_endian();

                        txn.set_data_length(12); // TLPHdr_3DW_Sz
                        txn.set_address(addr & 0xFFF); // Need to remove the BDF off the address.

                        // Copy the TLP into the txn data
                        memcpy(ptr, tlp_header.data, 12);

                        pci_device_initiator_socket[device-1]->b_transport(txn, delay);
                        // TODO(jhieb) need to address wait latency?
                        wait(e_wait_for_device_resp);
                        TLPCompletion3DW resp;
                        memcpy(resp.data, dev_resp->get_data_ptr(), dev_resp->get_data_length());
                        resp.from_big_endian(); // Do a byte swap.
                        if(resp.dword1.status == TLPCompletion3DW::SC){
                            uint8_t* payload_ptr = reinterpret_cast<uint8_t*>(&resp.data_payload);
                            uint8_t byte_offset = addr & 0x3;
                            memcpy(ptr, payload_ptr + byte_offset, len);
                            txn.set_data_length(len);
                            txn.set_address(addr);

                            if((addr & 0xFFF) >= 0xb0 && (addr & 0xFFF) < 0xbc){
                                SCP_INFO() << "MSIX capability READ";
                                get_bdf_from_address(addr, bus, device, function);
                            }

                            uint64_t test_log = 0;
                            memcpy(&test_log, payload_ptr + byte_offset, std::min(static_cast<size_t>(len), sizeof(uint64_t)));
                            SCP_INFO() << "ECAM Root " << get_txn_command_str(txn) << " to address: 0x" << std::hex << addr << " len: 0x" << std::hex << len << " data: 0x" << std::setw(len*2) << std::setfill('0') << test_log;
                        } else {
                            txn.set_response_status(tlm::TLM_GENERIC_ERROR_RESPONSE);
                            return;
                        }

                    }
                }
                break;
            case tlm::TLM_WRITE_COMMAND:
                if(addr < PCI_CONFIG_SPACE_SIZE){
                    memcpy(config+addr, ptr, len);
                } else {
                    get_bdf_from_address(addr, bus, device, function);
                    
                    if((addr & 0xFFF) == 0x34){
                        SCP_INFO() << "CAP PTR WRITE";
                        get_bdf_from_address(addr, bus, device, function);
                    }
                    
                    // TODO(jhieb) ignore the 0xFFFF status write for now??  How is the root supposed to handle this?
                    if((addr & 0xFFF) == 0x6){
                        SCP_INFO() << "PCI STS WRITE";
                        get_bdf_from_address(addr, bus, device, function);

                        txn.set_response_status(tlm::TLM_OK_RESPONSE);
                        return;
                    }

                        if((addr & 0xFFF) >= 0xb0 && (addr & 0xFFF) < 0xbc){
                        SCP_INFO() << "MSIX capability WRITE";
                        get_bdf_from_address(addr, bus, device, function);
                    }

                    //SCP_INFO() << "Root config " << get_txn_command_str(txn) << " bus: 0x" << std::hex << static_cast<int>(bus) << " dev: 0x" << std::hex << static_cast<int>(device) << " fn: 0x" << std::hex << static_cast<int>(function);
                    if(device <= devices.size()){
                        // TODO(Jhieb) why isn't the TLP transferred from the CPU to the router then gpex??
                        // Need to build out the TLP in the txn data for the pcie controller to process.
                        TLPHeader4DW tlp_header;
                        // DW0: Format and Type
                        tlp_header.dword0.fmt = 0x02;      // 3DW header WITH data (10b)
                        tlp_header.dword0.type = 0x04;     // Configuration Write Type 0 (00100b)
                        tlp_header.dword0.tc = 0x0;        // Traffic Class 0
                        tlp_header.dword0.length = 1;      // Writing 1 DWORD (4 bytes)
                        tlp_header.dword0.at = 0x0;        // Address Type: untranslated
                        tlp_header.dword0.attr = 0x0;      // No Relaxed Ordering, No Snoop
                        tlp_header.dword0.ep = 0;          // Not poisoned
                        tlp_header.dword0.td = 0;          // No TLP digest
                        tlp_header.dword0.th = 0;          // No processing hints
                        tlp_header.dword0.ln = 0;          // Not a lightweight notification
                        
                        // DW1: Requester ID and Byte Enables
                        tlp_header.dword1.first_be = calculate_first_be(addr & 0x3FF, len);
                        tlp_header.dword1.last_be = calculate_last_be(addr & 0x3FF, len);   // Single DWORD, so last_be = 0
                        tlp_header.dword1.tag = 0x00;      // Transaction tag
                        tlp_header.dword1.requester_id = 0x0000;  // Root complex ID (Bus 0, Dev 0, Func 0)
            
                        // DW2: Target BDF and Register Address
                        tlp_header.dword2.bus = bus;
                        tlp_header.dword2.device = device;
                        tlp_header.dword2.function = function;
                        tlp_header.dword2.reg_num = 0;     // Must be 0 for DWORD-aligned access
                        tlp_header.dword2.reg_offset = (addr >> 2) & 0x3FF;  // DWORD offset (bits 11:2)
                        tlp_header.dword2.reserved = 0;
                        

                        uint64_t test_log = 0;
                        memcpy(&test_log, ptr, std::min(static_cast<size_t>(len), sizeof(uint64_t)));
                        SCP_INFO() << "ECAM Root " << get_txn_command_str(txn) << " to address: 0x" << std::hex << addr << " len: 0x" << std::hex << len << " data: 0x" << std::setw(len*2) << std::setfill('0') << test_log;

                        // ✅ DW3: Align data payload based on byte offset
                        uint8_t byte_offset = addr & 0x3;  // Offset within DWORD
                        // Zero out the payload first
                        memset(&tlp_header.data_payload, 0, sizeof(tlp_header.data_payload));
                        
                        // Copy data to the correct offset within the DWORD
                        uint8_t* payload_ptr = reinterpret_cast<uint8_t*>(&tlp_header.data_payload);
                        memcpy(payload_ptr + byte_offset, ptr, len);

                        // Convert to big-endian (network byte order) for PCIe wire format
                        tlp_header.to_big_endian();

                        txn.set_data_length(16); // 4DW TLP
                        txn.set_address(addr & 0xFFF); // Need to remove the BDF off the address.
                        // Copy the TLP into the txn data
                        memcpy(ptr, tlp_header.data, 16);

                        pci_device_initiator_socket[device-1]->b_transport(txn, delay);
                        // TODO(jhieb) need to address wait latency?
                        wait(e_wait_for_device_resp);
                        TLPCompletion3DW resp;
                        memcpy(resp.data, dev_resp->get_data_ptr(), 3); // TODO(Jhieb) data length is wrong sometimes?
                        resp.from_big_endian(); // Do a byte swap.
                        if(resp.dword1.status != TLPCompletion3DW::SC){
                            txn.set_response_status(tlm::TLM_GENERIC_ERROR_RESPONSE);
                            return;
                        }
                    }
                }
                break;
            default:
                SCP_FATAL(()) << "TLM command not supported";
                break;
        }
        txn.set_response_status(tlm::TLM_OK_RESPONSE);
        return;
    }

    void b_transport_mmio(int id, tlm::tlm_generic_payload& txn, sc_core::sc_time& delay){
        unsigned int len = txn.get_data_length();
        unsigned char* ptr = txn.get_data_ptr();
        sc_dt::uint64 addr = txn.get_address();
        unsigned char* byt = txn.get_byte_enable_ptr();
        unsigned int bel = txn.get_byte_enable_length();
        bool is_64bit_addr;
        TLPCompletionWithData resp;

        if(addr >= 0x0 && addr < 0x4000){
            SCP_INFO() << "BAR 4 MMIO";
            bool test = true;
            //get_bdf_from_address(addr, bus, device, function);
        }

        // TODO(jhieb) this is a hack but problematic.  The router removes it's base address from the address....
        //              Guess i'll have to track the BAR settings in the GPEX and then do this patch from that data.
        addr = addr + 0x60300000;

        SCP_INFO() << "Root MMIO " << get_txn_command_str(txn) << " to address: 0x" << std::hex << addr << " len: 0x" << std::hex << len;
        // TODO(jhieb) need to store the BAR address ranges for each device then route MMIO to the appropriate devices
        // TODO(jhieb) for now hacking and just supporting one child device.
        switch (txn.get_command()) {
            case tlm::TLM_READ_COMMAND:
                // Build Memory Read TLP (3DW or 4DW depending on address)
                is_64bit_addr = (addr > 0xFFFFFFFF);
                
                if (is_64bit_addr) {
                    // 4DW Memory Read for 64-bit addresses
                    TLPMemoryRead4DW tlp_header;
                    
                    // DW0: Format and Type
                    tlp_header.dword0.fmt = 0x01;      // 4DW header, no data (01b)
                    tlp_header.dword0.type = 0x00;     // Memory Read (00000b)
                    tlp_header.dword0.tc = 0x0;        // Traffic Class 0
                    tlp_header.dword0.length = (len + 3) / 4;  // Length in DWORDs (round up)
                    tlp_header.dword0.at = 0x0;        // Address Type: untranslated
                    tlp_header.dword0.attr = 0x0;      // No Relaxed Ordering, No Snoop
                    tlp_header.dword0.ep = 0;          // Not poisoned
                    tlp_header.dword0.td = 0;          // No TLP digest
                    tlp_header.dword0.th = 0;          // No processing hints
                    
                    // DW1: Requester ID and Byte Enables
                    uint8_t first_be = calculate_first_be(addr, len);
                    uint8_t last_be = calculate_last_be(addr, len);
                    
                    tlp_header.dword1.first_be = first_be;
                    tlp_header.dword1.last_be = last_be;
                    tlp_header.dword1.tag = 0x00;      // Transaction tag
                    tlp_header.dword1.requester_id = 0x0000;  // Root complex ID
                    
                    // DW2-3: 64-bit Address
                    tlp_header.dword2.addr_high = (addr >> 32) & 0xFFFFFFFF;
                    tlp_header.dword3.addr_low = addr & 0xFFFFFFFC;  // DWORD-aligned (bits [1:0] = 00)
                    
                    // Convert to big-endian
                    tlp_header.to_big_endian();
                    
                    txn.set_data_length(16);  // 4DW header
                    txn.set_address(addr);
                    memcpy(ptr, tlp_header.data, 16);
                    
                } else {
                    // 3DW Memory Read for 32-bit addresses
                    TLPMemoryRead3DW tlp_header;
                    
                    // DW0: Format and Type
                    tlp_header.dword0.fmt = 0x00;      // 3DW header, no data (00b)
                    tlp_header.dword0.type = 0x00;     // Memory Read (00000b)
                    tlp_header.dword0.tc = 0x0;        // Traffic Class 0
                    tlp_header.dword0.length = (len + 3) / 4;  // Length in DWORDs (round up)
                    tlp_header.dword0.at = 0x0;        // Address Type: untranslated
                    tlp_header.dword0.attr = 0x0;      // No Relaxed Ordering, No Snoop
                    tlp_header.dword0.ep = 0;          // Not poisoned
                    tlp_header.dword0.td = 0;          // No TLP digest
                    tlp_header.dword0.th = 0;          // No processing hints
                    
                    // DW1: Requester ID and Byte Enables
                    uint8_t first_be = calculate_first_be(addr, len);
                    uint8_t last_be = calculate_last_be(addr, len);
                    
                    tlp_header.dword1.first_be = first_be;
                    tlp_header.dword1.last_be = last_be;
                    tlp_header.dword1.tag = 0x00;      // Transaction tag
                    tlp_header.dword1.requester_id = 0x0000;  // Root complex ID
                    
                    // DW2: 32-bit Address
                    tlp_header.dword2.addr = addr & 0xFFFFFFFC;  // DWORD-aligned (bits [1:0] = 00)
                    
                    // Convert to big-endian
                    tlp_header.to_big_endian();
                    
                    txn.set_data_length(12);  // 3DW header
                    txn.set_address(addr);
                    memcpy(ptr, tlp_header.data, 12);
                }
                
                // TODO(Jhieb) hard coded device index for now till I support bar addresses.
                // Send to device
                pci_device_initiator_socket[0]->b_transport(txn, delay);
                
                // Wait for completion
                wait(e_wait_for_device_resp);
                
                // Parse completion TLP
                memcpy(resp.data, dev_resp->get_data_ptr(), dev_resp->get_data_length());
                resp.from_big_endian();
                
                if (resp.dword1.status == TLPCompletionWithData::SC) {
                    // Extract data from completion
                    uint32_t byte_count = resp.dword1.byte_count;
                    uint32_t lower_addr = resp.dword2.lower_addr;
                    uint8_t* payload_ptr = reinterpret_cast<uint8_t*>(&resp.data_payload);
                    uint8_t byte_offset = addr & 0x3;
                    // TODO(jhieb) need to use the byte offset to read out?
                    // Copy payload data back to original transaction
                    memcpy(ptr, payload_ptr + byte_offset, std::min(len, byte_count));
                    txn.set_data_length(len);
                    txn.set_address(addr);
                } else {
                    SCP_WARN() << "Memory read completion error, status: " << resp.dword1.status;
                    txn.set_response_status(tlm::TLM_GENERIC_ERROR_RESPONSE);
                    return;
                }
                break;
            case tlm::TLM_WRITE_COMMAND:
                // Build Memory Write TLP (similar structure)
                is_64bit_addr = (addr > 0xFFFFFFFF);
                
                if (is_64bit_addr) {
                    // 4DW Memory Write with data
                    TLPMemoryWrite4DW tlp_header;
                    
                    tlp_header.dword0.fmt = 0x03;      // 4DW header WITH data (11b)
                    tlp_header.dword0.type = 0x00;     // Memory Write (00000b)
                    tlp_header.dword0.tc = 0x0;
                    tlp_header.dword0.length = (len + 3) / 4;
                    tlp_header.dword0.at = 0x0;
                    tlp_header.dword0.attr = 0x0;
                    tlp_header.dword0.ep = 0;
                    tlp_header.dword0.td = 0;
                    tlp_header.dword0.th = 0;
                    
                    uint8_t first_be = calculate_first_be(addr, len);
                    uint8_t last_be = calculate_last_be(addr, len);
                    
                    tlp_header.dword1.first_be = first_be;
                    tlp_header.dword1.last_be = last_be;
                    tlp_header.dword1.tag = 0x00;
                    tlp_header.dword1.requester_id = 0x0000;
                    
                    tlp_header.dword2.addr_high = (addr >> 32) & 0xFFFFFFFF;
                    tlp_header.dword3.addr_low = addr & 0xFFFFFFFC;
                    
                    // ✅ Align data payload based on byte offset
                    uint8_t byte_offset = addr & 0x3;
                    memset(tlp_header.data_payload, 0, sizeof(tlp_header.data_payload));
                    uint8_t* payload_ptr = reinterpret_cast<uint8_t*>(tlp_header.data_payload);
                    memcpy(payload_ptr + byte_offset, ptr, len);

                    tlp_header.to_big_endian();
                    
                    size_t total_size = 16 + ((len + 3) & ~3);  // Header + padded payload
                    txn.set_data_length(total_size);
                    txn.set_address(addr);
                    memcpy(ptr, tlp_header.data, total_size);
                    
                } else {
                    // 3DW Memory Write with data
                    TLPMemoryWrite3DW tlp_header;
                    
                    tlp_header.dword0.fmt = 0x02;      // 3DW header WITH data (10b)
                    tlp_header.dword0.type = 0x00;     // Memory Write (00000b)
                    tlp_header.dword0.tc = 0x0;
                    tlp_header.dword0.length = (len + 3) / 4;
                    tlp_header.dword0.at = 0x0;
                    tlp_header.dword0.attr = 0x0;
                    tlp_header.dword0.ep = 0;
                    tlp_header.dword0.td = 0;
                    tlp_header.dword0.th = 0;
                    
                    uint8_t first_be = calculate_first_be(addr, len);
                    uint8_t last_be = calculate_last_be(addr, len);
                    
                    tlp_header.dword1.first_be = first_be;
                    tlp_header.dword1.last_be = last_be;
                    tlp_header.dword1.tag = 0x00;
                    tlp_header.dword1.requester_id = 0x0000;
                    
                    tlp_header.dword2.addr = addr & 0xFFFFFFFC;
                    
                    // ✅ Align data payload based on byte offset
                    uint8_t byte_offset = addr & 0x3;
                    memset(tlp_header.data_payload, 0, sizeof(tlp_header.data_payload));
                    uint8_t* payload_ptr = reinterpret_cast<uint8_t*>(tlp_header.data_payload);
                    memcpy(payload_ptr + byte_offset, ptr, len);
                    
                    tlp_header.to_big_endian();
                    
                    size_t total_size = 12 + ((len + 3) & ~3);  // Header + padded payload
                    txn.set_data_length(total_size);
                    txn.set_address(addr);
                    memcpy(ptr, tlp_header.data, total_size);
                }
                
                // Send to device (Memory Writes typically don't get completions unless posted)
                // TODO(Jhieb) hard coded device index for now till I support bar addresses.
                pci_device_initiator_socket[0]->b_transport(txn, delay);
                break;
            default:
                SCP_FATAL(()) << "TLM command not supported";
                break;
        }
        
        txn.set_response_status(tlm::TLM_OK_RESPONSE);
        return;
    }

    void b_transport_mmio_high(int id, tlm::tlm_generic_payload& txn, sc_core::sc_time& delay){
        unsigned int len = txn.get_data_length();
        unsigned char* ptr = txn.get_data_ptr();
        sc_dt::uint64 addr = txn.get_address();
        unsigned char* byt = txn.get_byte_enable_ptr();
        unsigned int bel = txn.get_byte_enable_length();
        
        if(addr >= 0x0 && addr < 0x4000){
            SCP_INFO() << "BAR 4 MMIO HIGH";
            bool test = true;
            //get_bdf_from_address(addr, bus, device, function);
        }

        SCP_INFO() << "Root MMIO HIGH " << get_txn_command_str(txn) << " to address: 0x" << std::hex << addr << " len: 0x" << std::hex << len;
        // TODO(jhieb) need to store the BAR address ranges for each device then route MMIO to the appropriate devices
        txn.set_response_status(tlm::TLM_OK_RESPONSE);
        return;
    }

    void b_transport_pio(int id, tlm::tlm_generic_payload& txn, sc_core::sc_time& delay){
        unsigned int len = txn.get_data_length();
        unsigned char* ptr = txn.get_data_ptr();
        sc_dt::uint64 addr = txn.get_address();
        unsigned char* byt = txn.get_byte_enable_ptr();
        unsigned int bel = txn.get_byte_enable_length();
        
        SCP_INFO() << "Root PIO " << get_txn_command_str(txn) << " to address: 0x" << std::hex << addr << " len: 0x" << std::hex << len;
        txn.set_response_status(tlm::TLM_OK_RESPONSE);
        return;
    }

    // Helper to calculate first byte enable
    uint8_t calculate_first_be(uint64_t addr, size_t len) {
        uint8_t offset = addr & 0x3;  // Byte offset within DWORD
        uint8_t bytes_in_first_dword = std::min(size_t(4 - offset), len);
        return ((1 << bytes_in_first_dword) - 1) << offset;
    }
    
    // Helper to calculate last byte enable
    uint8_t calculate_last_be(uint64_t addr, size_t len) {
        if (len <= (4 - (addr & 0x3))) {
            return 0x0;  // Single DWORD access
        }
        uint8_t remaining = (addr + len) & 0x3;
        if (remaining == 0) remaining = 4;
        return (1 << remaining) - 1;
    }

    const char* get_txn_command_str(const tlm::tlm_generic_payload& trans)
    {
        switch (trans.get_command()) {
        case tlm::TLM_READ_COMMAND:
            return "READ";
        case tlm::TLM_WRITE_COMMAND:
            return "WRITE";
        case tlm::TLM_IGNORE_COMMAND:
            return "IGNORE";
        default:
            break;
        }
        return "UNKNOWN";
    }

    void b_transport_device_response(int id, tlm::tlm_generic_payload& txn, sc_core::sc_time& delay){
        unsigned int len = txn.get_data_length();
        unsigned char* ptr = txn.get_data_ptr();
        sc_dt::uint64 addr = txn.get_address();
        unsigned char* byt = txn.get_byte_enable_ptr();
        unsigned int bel = txn.get_byte_enable_length();
        
        if(len < 12){
            SCP_WARN() << "TLP too short: " << len << "bytes";
            txn.set_response_status(tlm::TLM_GENERIC_ERROR_RESPONSE);
            return;
        }

        // Read the first DWORD to determine TLP type
        uint32_t dword0;
        memcpy(&dword0, ptr, 4);
        dword0 = __builtin_bswap32(dword0);  // Convert from big-endian
        
        uint8_t fmt = (dword0 >> 29) & 0x3;   // Bits 30-29
        uint8_t type = (dword0 >> 24) & 0x1F; // Bits 28-24


        // Determine TLP category
        if (type == 0x0A) {
            // **Completion TLP** (with or without data)
            //SCP_DEBUG() << "Received Completion TLP from device " << id;
            dev_resp = &txn;
            e_wait_for_device_resp.notify();
            
        } else if (type == 0x00 && (fmt == 0x02 || fmt == 0x03)) {
            // **Memory Write TLP** (DMA write from device)
            //SCP_DEBUG() << "Received DMA Memory Write from device " << id 
            //            << " fmt=" << (int)fmt << " (3DW=" << (fmt==0x02) 
            //            << ", 4DW=" << (fmt==0x03) << ")";
            handle_dma_write(txn, delay, fmt);
            
        } else if (type == 0x00 && (fmt == 0x00 || fmt == 0x01)) {
            // **Memory Read TLP** (DMA read request from device)
            //SCP_DEBUG() << "Received DMA Memory Read Request from device " << id;
            handle_dma_read(txn, delay, fmt);
            
        } else {
            SCP_WARN() << "Unknown TLP type from device " << id 
                    << ": fmt=0x" << std::hex << (int)fmt 
                    << " type=0x" << (int)type;
            txn.set_response_status(tlm::TLM_GENERIC_ERROR_RESPONSE);
        }
        
        return;
    }
    
    void handle_dma_write(tlm::tlm_generic_payload& txn, sc_core::sc_time& delay, uint8_t fmt) {
        unsigned char* ptr = txn.get_data_ptr();
        
        if (fmt == 0x02) {
            // 3DW Memory Write
            TLPMemoryWrite3DW tlp;
            memcpy(tlp.data, ptr, txn.get_data_length());
            tlp.from_big_endian();
            
            uint64_t target_addr = tlp.dword2.addr;
            uint32_t length_dw = tlp.dword0.length;
            uint32_t byte_len = length_dw * 4;
            
            //SCP_INFO() << "DMA Write: addr=0x" << std::hex << target_addr 
            //        << " len=" << std::dec << byte_len << " bytes";
            
            // Forward to system memory via bus_master socket
            tlm::tlm_generic_payload dma_txn;
            dma_txn.set_command(tlm::TLM_WRITE_COMMAND);
            dma_txn.set_address(target_addr);
            dma_txn.set_data_ptr(tlp.data_payload);
            dma_txn.set_data_length(byte_len);
            dma_txn.set_streaming_width(byte_len);
            dma_txn.set_byte_enable_ptr(nullptr);
            dma_txn.set_dmi_allowed(false);
            dma_txn.set_response_status(tlm::TLM_INCOMPLETE_RESPONSE);
            
            bus_master->b_transport(dma_txn, delay);
            txn.set_response_status(dma_txn.get_response_status());
            
        } else if (fmt == 0x03) {
            // 4DW Memory Write (64-bit address)
            TLPMemoryWrite4DW tlp;
            memcpy(tlp.data, ptr, txn.get_data_length());
            tlp.from_big_endian();
            
            uint64_t target_addr = (static_cast<uint64_t>(tlp.dword2.addr_high) << 32) 
                                | tlp.dword3.addr_low;
            uint32_t length_dw = tlp.dword0.length;
            uint32_t byte_len = length_dw * 4;
            
            //SCP_INFO() << "DMA Write (64-bit): addr=0x" << std::hex << target_addr 
            //        << " len=" << std::dec << byte_len << " bytes";
            
            tlm::tlm_generic_payload dma_txn;
            dma_txn.set_command(tlm::TLM_WRITE_COMMAND);
            dma_txn.set_address(target_addr);
            dma_txn.set_data_ptr(tlp.data_payload);
            dma_txn.set_data_length(byte_len);
            dma_txn.set_streaming_width(byte_len);
            dma_txn.set_byte_enable_ptr(nullptr);
            dma_txn.set_dmi_allowed(false);
            dma_txn.set_response_status(tlm::TLM_INCOMPLETE_RESPONSE);
            
            bus_master->b_transport(dma_txn, delay);
            txn.set_response_status(dma_txn.get_response_status());
        }
    }


    void handle_dma_read(tlm::tlm_generic_payload& txn, sc_core::sc_time& delay, uint8_t fmt) {
        unsigned char* ptr = txn.get_data_ptr();
        
        // Parse Memory Read Request TLP
        uint64_t target_addr;
        uint32_t length_dw;
        uint16_t requester_id;
        uint8_t tag;
        
        if (fmt == 0x00) {
            // 3DW Memory Read
            TLPMemoryRead3DW tlp;
            memcpy(tlp.data, ptr, 12);
            tlp.from_big_endian();
            
            target_addr = tlp.dword2.addr;
            length_dw = tlp.dword0.length;
            requester_id = tlp.dword1.requester_id;
            tag = tlp.dword1.tag;
            
        } else {
            // 4DW Memory Read (64-bit)
            TLPMemoryRead4DW tlp;
            memcpy(tlp.data, ptr, 16);
            tlp.from_big_endian();
            
            target_addr = (static_cast<uint64_t>(tlp.dword2.addr_high) << 32) 
                        | tlp.dword3.addr_low;
            length_dw = tlp.dword0.length;
            requester_id = tlp.dword1.requester_id;
            tag = tlp.dword1.tag;
        }
        
        uint32_t byte_len = length_dw * 4;
        //SCP_INFO() << "DMA Read Request: addr=0x" << std::hex << target_addr 
        //        << " len=" << std::dec << byte_len 
        //        << " tag=0x" << std::hex << (int)tag;
        
        // Read from system memory
        std::vector<uint8_t> read_data(byte_len);
        tlm::tlm_generic_payload dma_txn;
        dma_txn.set_command(tlm::TLM_READ_COMMAND);
        dma_txn.set_address(target_addr);
        dma_txn.set_data_ptr(read_data.data());
        dma_txn.set_data_length(byte_len);
        dma_txn.set_streaming_width(byte_len);
        dma_txn.set_byte_enable_ptr(nullptr);
        dma_txn.set_dmi_allowed(false);
        dma_txn.set_response_status(tlm::TLM_INCOMPLETE_RESPONSE);
        
        bus_master->b_transport(dma_txn, delay);
        
        if (dma_txn.get_response_status() == tlm::TLM_OK_RESPONSE) {
            // Send Completion with Data back to device
            send_completion_with_data(requester_id, tag, read_data.data(), byte_len, delay);
        }
        txn.set_response_status(dma_txn.get_response_status());
    }

    void send_completion_with_data(uint16_t requester_id, uint8_t tag, 
                                    uint8_t* data, uint32_t byte_len,
                                    sc_core::sc_time& delay) {
        TLPCompletionWithData cpl;
        
        // Build completion header
        cpl.dword0.fmt = 0x02;  // 3DW with data
        cpl.dword0.type = 0x0A; // Completion
        cpl.dword0.length = (byte_len + 3) / 4;
        
        cpl.dword1.completer_id = 0x0000;  // Root complex
        cpl.dword1.status = TLPCompletionWithData::SC;  // Successful completion
        cpl.dword1.byte_count = byte_len;
        
        cpl.dword2.requester_id = requester_id;
        cpl.dword2.tag = tag;
        cpl.dword2.lower_addr = 0;  // Assume DWORD-aligned
        
        // Copy payload
        memcpy(cpl.data_payload, data, byte_len);
        
        cpl.to_big_endian();
        
        // Send back to requesting device
        // TODO: Route to correct device based on requester_id
        tlm::tlm_generic_payload resp_txn;
        resp_txn.set_command(tlm::TLM_WRITE_COMMAND);
        resp_txn.set_data_ptr(cpl.data);
        resp_txn.set_data_length(12 + byte_len);
        resp_txn.set_response_status(tlm::TLM_INCOMPLETE_RESPONSE);
        
        // Send to device that made the request
        int device_id = (requester_id >> 3) & 0x1F;  // Extract device number
        // TODO(jhieb) hard coding for now.
        pci_device_initiator_socket[0]->b_transport(resp_txn, delay);
        //if (device_id > 0 && device_id <= devices.size()) {
        //    pci_device_initiator_socket[device_id - 1]->b_transport(resp_txn, delay);
        //}
    }


public:
    std::vector<std::shared_ptr<PCIeController>> devices;

    tlm_utils::multi_passthrough_target_socket<gs_gpex<BUSWIDTH>, BUSWIDTH> ecam_iface_socket;
    tlm_utils::multi_passthrough_target_socket<gs_gpex<BUSWIDTH>, BUSWIDTH> mmio_iface_socket;
    tlm_utils::multi_passthrough_target_socket<gs_gpex<BUSWIDTH>, BUSWIDTH> mmio_iface_high_socket;
    tlm_utils::multi_passthrough_target_socket<gs_gpex<BUSWIDTH>, BUSWIDTH> pio_iface_socket;

    tlm_utils::multi_passthrough_target_socket<gs_gpex<BUSWIDTH>, BUSWIDTH> pci_device_target_socket;
    tlm_utils::multi_passthrough_initiator_socket<gs_gpex<BUSWIDTH>, BUSWIDTH> pci_device_initiator_socket;

    TargetSignalSocket<bool> reset;
    tlm_utils::simple_initiator_socket<gs_gpex, BUSWIDTH> bus_master;
    // TODO(jhieb) Setup IRQs?? Currently use MSIX.
    //sc_core::sc_vector<QemuInitiatorSignalSocket> irq_out;
        /*
     * In qemu the gpex host is aware of which gic spi indexes it
     * plugged into. This is optional and the indexes can be left to -1
     * but it removes some feature.
     */
    //int irq_num[4];

    gs_gpex(sc_core::sc_module_name name)
        //, m_broker(cci::cci_get_broker())
        : ecam_iface_socket("ecam_iface")
        , mmio_iface_socket("mmio_iface")
        , mmio_iface_high_socket("mmio_iface_high")
        , pio_iface_socket("pio_iface")
        , bus_master("bus_master")
        , reset("reset")
        //, irq_out("irq_out", 4)
        //, irq_num{ -1, -1, -1, -1 }Wou
    {
        SCP_DEBUG(()) << "gs_gpex constructor";
        ecam_iface_socket.register_b_transport(this, &gs_gpex::b_transport_ecam);
        mmio_iface_socket.register_b_transport(this, &gs_gpex::b_transport_mmio);
        mmio_iface_high_socket.register_b_transport(this, &gs_gpex::b_transport_mmio_high);
        pio_iface_socket.register_b_transport(this, &gs_gpex::b_transport_pio);
        pci_device_target_socket.register_b_transport(this, &gs_gpex::b_transport_device_response);

        reset.register_value_changed_cb([&](bool value) {
            if (value) {
                SCP_WARN(()) << "Reset";
            }
        });

        // We need to setup the PCI configuration for the root so that it can be read by the host.
        write_to_config(config + PCI_VENDOR_ID, 0x1b36, 2); // PCI_VENDOR_ID_REDHAT
        write_to_config(config + PCI_DEVICE_ID, 0x0008, 2); // PCI_DEVICE_ID_REDHAT_PCIE_HOST
        config[PCI_COMMAND] = 0x0;
        config[PCI_STATUS] = 0x0;
        config[PCI_REVISION_ID] = 0;
        write_to_config(config + PCI_CLASS_DEVICE, PCI_CLASS_BRIDGE_HOST, 2);
        config[PCI_CACHE_LINE_SIZE] = 0x0;
        config[PCI_LATENCY_TIMER] = 0x0;
        config[PCI_HEADER_TYPE] = 0x0;
        config[PCI_BIST] = 0x0;
        
        // TODO(jhieb) does the root need any PCI capabilities defined?
    }

    void add_device(std::shared_ptr<PCIeController>& pcie_ctlr){
        devices.push_back(pcie_ctlr);
        pcie_ctlr->init_socket.bind(pci_device_target_socket);
        pci_device_initiator_socket.bind(pcie_ctlr->tgt_socket);
    }

    void write_to_config(uint8_t* addr, uint64_t val, uint8_t len = 1){
        if(len > 8){
            SCP_FATAL(()) << "Can't copy more than the 64 bit value passed in";
        }
        memcpy(addr, &val, len);
    }

    void before_end_of_elaboration()
    {
    }

    gs_gpex() = delete;
    gs_gpex(const gs_gpex&) = delete;

    ~gs_gpex() {}
};
} // namespace gs

extern "C" void module_register();
#endif
