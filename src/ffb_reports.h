#pragma once

#include <stdint.h>

// This project is intentionally a "probe": it advertises a minimal
// HID PID (Force Feedback) interface and logs what Windows/DirectInput sends.
//
// The report descriptor is based on the USB PID 1.01 examples. We currently
// advertise a device-managed pool (so Windows uses Create New Effect + Block Load).

// ---------------------------------------------------------------------------
// IDs
// ---------------------------------------------------------------------------
// Note: While HID allows reusing Report IDs across Input/Output/Feature, some
// Windows stacks (DirectInput + pid.dll) appear to behave better when Report IDs
// are unique across all report types. We therefore keep them unique.

// Input reports
#define REPORT_ID_JOYSTICK  (1u)
#define REPORT_ID_PID_STATE (2u)

// Output reports
#define REPORT_ID_SET_EFFECT          (10u)
#define REPORT_ID_SET_ENVELOPE        (11u)
#define REPORT_ID_SET_CONSTANT_FORCE  (12u)
#define REPORT_ID_EFFECT_OPERATION    (13u)
#define REPORT_ID_DEVICE_CONTROL      (14u)
#define REPORT_ID_POOL_MOVE           (15u)
#define REPORT_ID_SET_CONDITION       (16u)

// Feature reports
#define REPORT_ID_PID_POOL    (20u)
#define REPORT_ID_DEVICE_GAIN (21u)
// Device-managed pool reports (Feature)
#define REPORT_ID_CREATE_NEW_EFFECT (22u)
#define REPORT_ID_BLOCK_LOAD        (23u)

// ---------------------------------------------------------------------------
// Sizes / Limits
// ---------------------------------------------------------------------------

// "Effect Block Index" is 7-bit in the PID example (1..127). We accept whatever
// Windows sends, and do not actually allocate effect slots in the probe.
#define FFB_EFFECT_BLOCK_INDEX_MAX (0x7Fu)

// PID Pool: how much parameter memory we pretend to have (bytes).
// Keep it comfortably non-zero so Windows can allocate parameter blocks.
#define FFB_RAM_POOL_SIZE (4096u)

// Parameter Block Sizes (bytes) advertised in PID_POOL.
// These sizes exclude the addressing fields (Parameter Block Offset / ROM Flag).
#define FFB_PBS_SET_EFFECT         (16u)
#define FFB_PBS_SET_ENVELOPE       (6u)
#define FFB_PBS_SET_CONDITION      (12u) // 6x int16 (Center/Coefs/Sat/DeadBand)
#define FFB_PBS_SET_PERIODIC       (0u) // not implemented (yet)
#define FFB_PBS_SET_CONSTANT_FORCE (1u)
#define FFB_PBS_SET_RAMP_FORCE     (0u) // not implemented (yet)
#define FFB_PBS_SET_CUSTOM_FORCE   (0u) // not implemented (yet)

// ---------------------------------------------------------------------------
// Report payload structs (no Report ID byte)
// ---------------------------------------------------------------------------

typedef struct __attribute__((packed)) {
  int16_t x;
  int16_t y;
  uint8_t buttons; // 8 buttons (bits)
} joystick_report_t;

typedef struct __attribute__((packed)) {
  // bits0..6: Effect Block Index (1..127), bit7: ROM Flag
  uint8_t effect_block_index_and_rom;
  // bits0..3: Effect Playing / Actuators Enabled / Safety Switch / Actuator Power
  // bits4..7: padding
  uint8_t flags;
} pid_state_report_t;

typedef struct __attribute__((packed)) {
  // HID PID Pool Report layout (Feature), matching fields that Windows pid.dll
  // typically queries via HidP_GetUsageValue().
  //
  // NOTE: Do not reorder without updating the report descriptor.
  uint16_t ram_pool_size;
  uint16_t rom_pool_size;
  uint8_t rom_effect_block_count;
  uint8_t simultaneous_effects_max;
  uint8_t pool_alignment;
  // Order per PID example: SetEffect, SetEnvelope, SetCondition, SetPeriodic,
  // SetConstantForce, SetRampForce, SetCustomForce.
  uint8_t parameter_block_size[7];
  // bit0: Device Managed Pool (0=driver-managed, 1=device-managed)
  // bit1: Shared Parameter Blocks
  // bit2: Isoch Custom Force Enable
  // bit3..7: padding
  uint8_t flags;
  uint16_t ram_pool_available;
} pid_pool_report_t;

typedef struct __attribute__((packed)) {
  uint8_t gain;
} device_gain_report_t;

// Device-managed: Create New Effect (Feature)
typedef struct __attribute__((packed)) {
  // Named array selector, per descriptor order:
  //  1=Constant, 2=Ramp, 3=Square, 4=Sine, 5=Triangle, 6=SawUp, 7=SawDown,
  //  8=Spring, 9=Damper, 10=Inertia, 11=Friction, 12=CustomForceData
  uint8_t effect_type_sel;
  // For Custom Force effects, host may use this to indicate how many bytes
  // of custom data it intends to send. For non-custom effects, 0 is typical.
  uint8_t byte_count;
} pid_create_new_effect_report_t;

// Device-managed: PID Block Load Report (Feature, returned by device)
typedef struct __attribute__((packed)) {
  uint8_t effect_block_index;
  // Named array selector:
  //  1=Success, 2=Full, 3=Error
  uint8_t block_load_status_sel;
  uint16_t ram_pool_available;
} pid_block_load_report_t;
