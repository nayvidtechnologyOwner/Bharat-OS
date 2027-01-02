---
title: USB Subsystem Roadmap
status: Proposed
owner: Documentation Working Group
last_updated: 2026-04-25
tags:
  - docs
  - architecture
see_also:
  - README.md
---
# USB Subsystem Roadmap

## Purpose
This document defines the phased implementation plan for USB support in Bharat-OS. USB is treated as a bus subsystem, separating core logic from controllers and specific functional classes.

## USB Architecture Layers
1. **Layer 1: USB Core**: Descriptors, endpoints, interfaces, configurations, transfers, and enumeration state machines.
2. **Layer 2: Host Controllers**: Implementations for specific hardware (e.g., xHCI, EHCI).
3. **Layer 3: Class/Function Drivers**: Implementations for specific USB device profiles (e.g., HID, mass storage).
4. **Layer 4: Service Integration**: Handling device arrival, allow/deny policy, and routing via `devmgr`.

## Implementation Roadmap

### Phase U0: Documents and Baseline (Current)
- USB subsystem doc, core contracts, event model, build gating, devmgr hotplug contract.

### Phase U1: USB Host Core Baseline
- Core descriptors, device tree topology, enumeration state machine skeleton, hub awareness.

### Phase U2: xHCI Production Slice
- Portable xHCI TRB codec, command/transfer rings, multi-segment event ring
  consumer, transaction lifecycle manager and simulated controller baseline
  (BH-USB-P0-005A; host-tested, no PCI/MMIO/DMA/interrupt integration).
- Real host controller integration, port detection, control transfers, descriptor reading.

### Phase U3: HID Support
- Keyboard, mouse, boot protocol, integration with the input subsystem.

### Phase U4: Mass Storage
- Block-device registration, attach/remove handling.

### Phase U5: Networking / Serial
- CDC ACM serial, limited network adapters.

### Phase U6: Gadget/Device Mode
- Reserved for future implementation once host mode matures.

### Phase U7: USB Hub Protocol and Multi-Device Topology (BH-USB-P1-007A)
- Portable USB 2.0 hub descriptor parsing, hub/port status decoding, interrupt
  change bitmap parsing, port power/reset/suspend request construction.
- Bounded topology manager with root/external hubs, nested hubs, stable paths,
  parent-child links, address ownership and duplicate prevention.
- Deterministic hotplug lifecycle with debounce, reset, activation, removal,
  overcurrent and retry handling. Host-tested only; no hardware qualification.

### Phase U8: Integrated USB Enumeration, Composite Devices and Multi-Interface Driver Binding (BH-USB-P1-007B)
- Unified device lifecycle integrated with enumeration, topology and hotplug.
- Authoritative per-bus address allocation with retiring protection and reuse.
- Hardened asynchronous completion: transaction ID, device-generation and
  ownership validation; duplicate/stale rejection; delayed cancellation.
- Composite-device interface management engine (IAD, alternate settings,
  endpoint ownership, deterministic binding).
- Reusable class-driver registration and matching for HID, CDC-ACM, mass
  storage and hubs.
- Host-only virtual demonstration and stress validation; real hardware routing
  (USB 3.x, TT, split transactions) remains explicitly unsupported.
### Phase U9: USB Ethernet Class Drivers — CDC-ECM and Bounded CDC-NCM (BH-USB-P1-007C)
- Portable CDC-ECM class driver: Ethernet functional descriptor parsing,
  communication/data interface discovery, MAC string decoding, bulk and
  interrupt endpoint validation, packet filter configuration, network
  connection and link-speed notification parsing.
- Bounded CDC-NCM NTB16 codec: NTH16/NDP16 encoding and decoding, multi-datagram
  aggregation, offset/overlap/chain validation and explicit malformed-transfer
  rejection. NTB32 and CRC modes are rejected or deferred.
- Transfer lifecycle safety: transaction IDs, device generation checks,
  cancellation, stale/duplicate completion rejection, stall and timeout
  recovery, disconnect during active transfer.
- Deterministic virtual USB Ethernet backend and host tests (including
  malformed-input and lifecycle stress). Host-tested only; no physical adapter
  qualification is claimed.

### Phase U9B: USB Ethernet Data-Plane Reliability (BH-USB-P1-007C2)
- Explicit transfer lifecycle (idle/submitted/in-progress/cancel-pending/
  completed/cancelled/failed/retiring) with per-device transaction IDs.
- Completion metadata validation and stale/duplicate rejection.
- Functional netdev lifecycle, link state, TX/RX delivery, bounded NCM path.
- Host-tested only; no physical adapter qualification claimed.

### Phase U10: USB Audio Class 1.0 Playback (BH-USB-P1-007D)
- Portable USB Audio Class 1.0 descriptor parsing: AudioControl/AudioStreaming
  interfaces, functional descriptors, terminals, feature units, format
  descriptors, sample rates, bit depths, channel counts, isochronous endpoints
  and alternate settings.
- Bounded PCM packetization and isochronous streaming foundation with
  caller-owned transfer buffers, completion validation, backpressure, underrun
  handling, cancellation and device-generation safety.
- Existing `bh_audio_sink_ops_t` integration: configure, write, capacity, start,
  stop, reset. No duplicate mixer/resampler/decoder.
- Deterministic virtual USB Audio device and isochronous transport backend
  with observability (frames submitted/received, packet sizes, dropped frames,
  stream position, errors, buffer occupancy).
- Host-executable end-to-end playback demonstration (44.1 and 48 kHz) with
  received sample-sequence verification and stop-with-outstanding-transfers.
- Host-tested only; no physical USB audio controller qualification claimed.
  High-Speed USB, UAC2, microphone capture and asynchronous feedback modes
  are deferred.
