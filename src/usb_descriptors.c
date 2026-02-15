#include "tusb.h"

#include <string.h>

#include "ffb_reports.h"

// TinyUSB device descriptor
#define USB_VID 0xCAFE
#define USB_PID 0x4020
#define USB_BCD 0x0100

// Endpoint addresses
#define EPNUM_HID_IN  0x81
#define EPNUM_HID_OUT 0x01

enum {
  ITF_NUM_HID = 0,
  ITF_NUM_TOTAL
};

// --------------------------------------------------------------------
// HID Report Descriptor (Joystick + PID)
// --------------------------------------------------------------------

// Note: This project aims to be compatible with Windows' built-in HID PID stack
// (pid.dll). The descriptor below follows the USB PID 1.01 examples: PID reports
// live inside the Joystick application collection, and we expose the minimum set
// of reports needed for DirectInput to create and start a ConstantForce effect.
static uint8_t const hid_report_desc[] = {
    // Joystick (2 axes + 8 buttons)
    0x05, 0x01, // Usage Page (Generic Desktop)
    0x09, 0x04, // Usage (Joystick)
    0xA1, 0x01, // Collection (Application)

    0xA1, 0x00, //   Collection (Physical)

    0x85, REPORT_ID_JOYSTICK, //   Report ID (Input)
    0x05, 0x01,               //   Usage Page (Generic Desktop)
    0x09, 0x30,               //   Usage (X)
    0x09, 0x31,               //   Usage (Y)
    0x16, 0x00, 0x80,         //   Logical Minimum (-32768)
    0x26, 0xFF, 0x7F,         //   Logical Maximum (32767)
    0x75, 0x10,               //   Report Size (16)
    0x95, 0x02,               //   Report Count (2)
    0x81, 0x02,               //   Input (Data,Var,Abs)

    0x05, 0x09, //   Usage Page (Button)
    0x19, 0x01, //   Usage Minimum (1)
    0x29, 0x08, //   Usage Maximum (8)
    0x15, 0x00, //   Logical Minimum (0)
    0x25, 0x01, //   Logical Maximum (1)
    0x75, 0x01, //   Report Size (1)
    0x95, 0x08, //   Report Count (8)
    0x81, 0x02, //   Input (Data,Var,Abs)

    0xC0, //   End Collection (Physical)

    // -----------------------------------------------------------------
    // PID / Force Feedback reports (inside the Joystick Application)
    // -----------------------------------------------------------------
    // Some Windows stacks appear to require seeing a "Physical Interface Device"
    // (PID usage 0x01) collection, but making it a nested *Application* collection
    // can cause Windows to split the HID device into multiple collections/devices.
    // Keep it as a non-Application collection so the joystick stays a single
    // DirectInput device.
    0x05, 0x0F, // Usage Page (Physical Interface / PID)
    0x09, 0x01, // Usage (Physical Interface Device)
    0xA1, 0x02, // Collection (Logical)
    0x09, 0x20, //   Usage (Normal)
    0xA1, 0x00, //   Collection (Physical)

    // PID State Report (Input)
    0x09, 0x92, // Usage (PID State Report)
    0xA1, 0x02, // Collection (Logical)
    0x85, REPORT_ID_PID_STATE, //   Report ID (Input)
    0x09, 0x22, //   Usage (Effect Block Index)
    0x15, 0x01, //   Logical Minimum (1)
    0x25, 0x7F, //   Logical Maximum (127)
    0x75, 0x07, //   Report Size (7)
    0x95, 0x01, //   Report Count (1)
    0x81, 0x02, //   Input (Data,Var,Abs)
    0x09, 0x24, //   Usage (ROM Flag)
    0x75, 0x01, //   Report Size (1)
    0x95, 0x01, //   Report Count (1)
    0x81, 0x02, //   Input (Data,Var,Abs)
    // PID 1.0 example uses: Effect Playing, Actuators Enabled, Safety Switch,
    // Actuator Power. Keep 4 bits so Windows' pid.dll sees the expected usages.
    0x09, 0x94, //   Usage (Effect Playing)
    0x09, 0xA0, //   Usage (Actuators Enabled)
    0x09, 0xA4, //   Usage (Safety Switch)
    0x09, 0xA6, //   Usage (Actuator Power)
    0x15, 0x00, //   Logical Minimum (0)
    0x25, 0x01, //   Logical Maximum (1)
    0x75, 0x01, //   Report Size (1)
    0x95, 0x04, //   Report Count (4)
    0x81, 0x02, //   Input (Data,Var,Abs)
    0x95, 0x04, //   Report Count (4)
    0x81, 0x03, //   Input (Const,Var,Abs) padding
    0xC0,       // End Collection

    // Set Effect Report (Output)
    0x09, 0x21, // Usage (Set Effect Report)
    0xA1, 0x02, // Collection (Logical)
    0x85, REPORT_ID_SET_EFFECT, // Report ID (Output)
    0x09, 0x22, //   Usage (Effect Block Index)
    0x15, 0x01, //   Logical Minimum (1)
    0x25, 0x7F, //   Logical Maximum (127)
    0x75, 0x07, //   Report Size (7)
    0x95, 0x01, //   Report Count (1)
    0x91, 0x02, //   Output (Data,Var,Abs)
    0x09, 0x24, //   Usage (ROM Flag)
    0x75, 0x01, //   Report Size (1)
    0x95, 0x01, //   Report Count (1)
    0x91, 0x02, //   Output (Data,Var,Abs)

    0x09, 0x25, //   Usage (Effect Type)
    0xA1, 0x02, //   Collection (Logical)
    0x09, 0x26, //     Usage (ET Constant Force)
    0x09, 0x27, //     Usage (ET Ramp Force)
    0x09, 0x30, //     Usage (ET Square)
    0x09, 0x31, //     Usage (ET Sine)
    0x09, 0x32, //     Usage (ET Triangle)
    0x09, 0x33, //     Usage (ET Sawtooth Up)
    0x09, 0x34, //     Usage (ET Sawtooth Down)
    0x09, 0x40, //     Usage (ET Spring)
    0x09, 0x41, //     Usage (ET Damper)
    0x09, 0x42, //     Usage (ET Inertia)
    0x09, 0x43, //     Usage (ET Friction)
    0x09, 0x28, //     Usage (ET Custom Force Data)
    0x15, 0x01, //     Logical Minimum (1)
    0x25, 0x0C, //     Logical Maximum (12)
    0x75, 0x08, //     Report Size (8)
    0x95, 0x01, //     Report Count (1)
    0x91, 0x00, //     Output (Data,Array,Abs)
    0xC0,       //   End Collection

    0x09, 0x50, //   Usage (Duration)
    0x09, 0x54, //   Usage (Trigger Repeat Interval)
    0x15, 0x00, //   Logical Minimum (0)
    0x26, 0x10, 0x27, // Logical Maximum (10000)
    0x75, 0x10, //   Report Size (16)
    0x95, 0x02, //   Report Count (2)
    0x91, 0x02, //   Output (Data,Var,Abs)

    0x09, 0x51, //   Usage (Sample Period)
    0x15, 0x00, //   Logical Minimum (0)
    0x26, 0x10, 0x27, // Logical Maximum (10000)
    0x75, 0x10, //   Report Size (16)
    0x95, 0x01, //   Report Count (1)
    0x91, 0x02, //   Output (Data,Var,Abs)

    0x09, 0x52, //   Usage (Gain)
    0x09, 0x53, //   Usage (Trigger Button)
    0x15, 0x00, //   Logical Minimum (0)
    0x25, 0xFF, //   Logical Maximum (255)
    0x75, 0x08, //   Report Size (8)
    0x95, 0x02, //   Report Count (2)
    0x91, 0x02, //   Output (Data,Var,Abs)

    // Axes Enable (bitfield for X/Y)
    0x09, 0x55, //   Usage (Axes Enable)
    0xA1, 0x02, //   Collection (Logical)
    0x05, 0x01, //     Usage Page (Generic Desktop)
    0x09, 0x30, //     Usage (X)
    0x09, 0x31, //     Usage (Y)
    0x15, 0x00, //     Logical Minimum (0)
    0x25, 0x01, //     Logical Maximum (1)
    0x75, 0x01, //     Report Size (1)
    0x95, 0x02, //     Report Count (2)
    0x91, 0x02, //     Output (Data,Var,Abs)
    0xC0,       //   End Collection
    0x75, 0x06, //   Report Size (6)
    0x95, 0x01, //   Report Count (1)
    0x91, 0x03, //   Output (Const,Var,Abs) padding

    // IMPORTANT: Usage Page is a *global* item. Axes Enable switches it to
    // Generic Desktop for the X/Y bits; switch it back before PID usages below.
    0x05, 0x0F, //   Usage Page (Physical Interface / PID)

    // Direction (2x 8-bit components for X/Y)
    0x09, 0x57, //   Usage (Direction)
    0xA1, 0x02, //   Collection (Logical)
    0x05, 0x01, //     Usage Page (Generic Desktop)
    0x09, 0x30, //     Usage (X)
    0x09, 0x31, //     Usage (Y)
    0x15, 0x00, //     Logical Minimum (0)
    0x25, 0xFF, //     Logical Maximum (255)
    0x75, 0x08, //     Report Size (8)
    0x95, 0x02, //     Report Count (2)
    0x91, 0x02, //     Output (Data,Var,Abs)
    0xC0,       //   End Collection

    // IMPORTANT: Usage Page is a *global* item. Direction switches it to Generic
    // Desktop for the X/Y components; switch it back before PID usages below.
    0x05, 0x0F, //   Usage Page (Physical Interface / PID)

    // Type Specific Block Offset (Instance 1 + 2)
    0x09, 0x58, //   Usage (Type Specific Block Offset)
    0xA1, 0x02, //   Collection (Logical)
    0x05, 0x0A, //     Usage Page (Ordinals)
    0x09, 0x01, //     Usage (Instance 1)
    0x09, 0x02, //     Usage (Instance 2)
    0x15, 0x00, //     Logical Minimum (0)
    0x26, 0xFD, 0x7F, // Logical Maximum (32765)
    0x75, 0x10, //     Report Size (16)
    0x95, 0x02, //     Report Count (2)
    0x91, 0x02, //     Output (Data,Var,Abs)
    0xC0,       //   End Collection
    0xC0,       // End Collection (Set Effect)

    // IMPORTANT: Usage Page is a *global* item. Set Effect temporarily switches
    // it to Generic Desktop / Ordinals for some fields. Reset to PID here so
    // all subsequent reports remain on the PID usage page.
    0x05, 0x0F, // Usage Page (Physical Interface / PID)

    // Set Envelope Report (Output)
    0x09, 0x5A, // Usage (Set Envelope Report)
    0xA1, 0x02, // Collection (Logical)
    0x85, REPORT_ID_SET_ENVELOPE, // Report ID (Output)
    0x09, 0x23, //   Usage (Parameter Block Offset)
    0x15, 0x00, //   Logical Minimum (0)
    0x26, 0xFD, 0x7F, // Logical Maximum (32765)
    0x75, 0x0F, //   Report Size (15)
    0x95, 0x01, //   Report Count (1)
    0x91, 0x02, //   Output (Data,Var,Abs)
    0x09, 0x24, //   Usage (ROM Flag)
    0x75, 0x01, //   Report Size (1)
    0x95, 0x01, //   Report Count (1)
    0x91, 0x02, //   Output (Data,Var,Abs)
    0x09, 0x5B, //   Usage (Attack Level)
    0x09, 0x5D, //   Usage (Fade Level)
    0x15, 0x00, //   Logical Minimum (0)
    0x25, 0xFF, //   Logical Maximum (255)
    0x75, 0x08, //   Report Size (8)
    0x95, 0x02, //   Report Count (2)
    0x91, 0x02, //   Output (Data,Var,Abs)
    0x09, 0x5C, //   Usage (Attack Time)
    0x09, 0x5E, //   Usage (Fade Time)
    0x15, 0x00, //   Logical Minimum (0)
    0x26, 0x10, 0x27, // Logical Maximum (10000)
    0x75, 0x10, //   Report Size (16)
    0x95, 0x02, //   Report Count (2)
    0x91, 0x02, //   Output (Data,Var,Abs)
    0xC0,       // End Collection

    // Set Condition Report (Output)
    0x09, 0x5F, // Usage (Set Condition Report)
    0xA1, 0x02, // Collection (Logical)
    0x85, REPORT_ID_SET_CONDITION, // Report ID (Output)
    0x09, 0x23, //   Usage (Parameter Block Offset)
    0x15, 0x00, //   Logical Minimum (0)
    0x26, 0xFD, 0x7F, // Logical Maximum (32765)
    0x75, 0x0F, //   Report Size (15)
    0x95, 0x01, //   Report Count (1)
    0x91, 0x02, //   Output (Data,Var,Abs)
    0x09, 0x24, //   Usage (ROM Flag)
    0x75, 0x01, //   Report Size (1)
    0x95, 0x01, //   Report Count (1)
    0x91, 0x02, //   Output (Data,Var,Abs)
    // Condition parameters (6x 16-bit)
    0x09, 0x60, //   Usage (Center Point Offset)
    0x09, 0x61, //   Usage (Positive Coefficient)
    0x09, 0x62, //   Usage (Negative Coefficient)
    0x09, 0x63, //   Usage (Positive Saturation)
    0x09, 0x64, //   Usage (Negative Saturation)
    0x09, 0x65, //   Usage (Dead Band)
    0x16, 0x00, 0x80, // Logical Minimum (-32768)
    0x26, 0xFF, 0x7F, // Logical Maximum (32767)
    0x75, 0x10, //   Report Size (16)
    0x95, 0x06, //   Report Count (6)
    0x91, 0x02, //   Output (Data,Var,Abs)
    0xC0,       // End Collection

    // Set Constant Force Report (Output)
    0x09, 0x73, // Usage (Set Constant Force Report)
    0xA1, 0x02, // Collection (Logical)
    0x85, REPORT_ID_SET_CONSTANT_FORCE, // Report ID (Output)
    0x09, 0x23, //   Usage (Parameter Block Offset)
    0x15, 0x00, //   Logical Minimum (0)
    0x26, 0xFD, 0x7F, // Logical Maximum (32765)
    0x75, 0x0F, //   Report Size (15)
    0x95, 0x01, //   Report Count (1)
    0x91, 0x02, //   Output (Data,Var,Abs)
    0x09, 0x24, //   Usage (ROM Flag)
    0x75, 0x01, //   Report Size (1)
    0x95, 0x01, //   Report Count (1)
    0x91, 0x02, //   Output (Data,Var,Abs)
    0x09, 0x70, //   Usage (Magnitude)
    0x15, 0x00, //   Logical Minimum (0)
    0x25, 0xFF, //   Logical Maximum (255)
    0x75, 0x08, //   Report Size (8)
    0x95, 0x01, //   Report Count (1)
    0x91, 0x02, //   Output (Data,Var,Abs)
    0xC0,       // End Collection

    // Effect Operation Report (Output)
    0x09, 0x77, // Usage (Effect Operation Report)
    0xA1, 0x02, // Collection (Logical)
    0x85, REPORT_ID_EFFECT_OPERATION, // Report ID (Output)
    0x09, 0x22, //   Usage (Effect Block Index)
    0x15, 0x01, //   Logical Minimum (1)
    0x25, 0x7F, //   Logical Maximum (127)
    0x75, 0x07, //   Report Size (7)
    0x95, 0x01, //   Report Count (1)
    0x91, 0x02, //   Output (Data,Var,Abs)
    0x09, 0x24, //   Usage (ROM Flag)
    0x75, 0x01, //   Report Size (1)
    0x95, 0x01, //   Report Count (1)
    0x91, 0x02, //   Output (Data,Var,Abs)
    0x09, 0x78, //   Usage (Effect Operation)
    0xA1, 0x02, //   Collection (Logical)
    0x19, 0x79, //     Usage Minimum (Op Effect Start)
    0x29, 0x7B, //     Usage Maximum (Op Effect Stop)
    0x15, 0x01, //     Logical Minimum (1)
    0x25, 0x03, //     Logical Maximum (3)
    0x75, 0x08, //     Report Size (8)
    0x95, 0x01, //     Report Count (1)
    0x91, 0x00, //     Output (Data,Array,Abs)
    0xC0,       //   End Collection
    0x09, 0x7C, //   Usage (Loop Count)
    0x15, 0x00, //   Logical Minimum (0)
    0x25, 0xFF, //   Logical Maximum (255)
    0x75, 0x08, //   Report Size (8)
    0x95, 0x01, //   Report Count (1)
    0x91, 0x02, //   Output (Data,Var,Abs)
    0xC0,       // End Collection

    // PID Device Control Report (Output)
    0x09, 0x95, // Usage (PID Device Control Report)
    0xA1, 0x02, // Collection (Logical)
    0x85, REPORT_ID_DEVICE_CONTROL, // Report ID (Output)
    0x09, 0x96, //   Usage (PID Device Control)
    0xA1, 0x02, //   Collection (Logical)
    0x19, 0x97, //     Usage Minimum (DC Enable Actuators)
    0x29, 0x9C, //     Usage Maximum (DC Device Continue)
    0x15, 0x01, //     Logical Minimum (1)
    0x25, 0x06, //     Logical Maximum (6)
    0x75, 0x08, //     Report Size (8)
    0x95, 0x01, //     Report Count (1)
    0x91, 0x00, //     Output (Data,Array,Abs)
    0xC0,       //   End Collection
    0xC0,       // End Collection

    // -----------------------------------------------------------------
    // Device-managed effect creation (Feature)
    // -----------------------------------------------------------------

    // Create New Effect Report (Feature)
    0x09, 0xAB, // Usage (Create New Effect Report)
    0xA1, 0x02, // Collection (Logical)
    0x85, REPORT_ID_CREATE_NEW_EFFECT, // Report ID (Feature)
    0x09, 0x25, //   Usage (Effect Type)
    0xA1, 0x02, //   Collection (Logical)
    0x09, 0x26, //     Usage (ET Constant Force)
    0x09, 0x27, //     Usage (ET Ramp Force)
    0x09, 0x30, //     Usage (ET Square)
    0x09, 0x31, //     Usage (ET Sine)
    0x09, 0x32, //     Usage (ET Triangle)
    0x09, 0x33, //     Usage (ET Sawtooth Up)
    0x09, 0x34, //     Usage (ET Sawtooth Down)
    0x09, 0x40, //     Usage (ET Spring)
    0x09, 0x41, //     Usage (ET Damper)
    0x09, 0x42, //     Usage (ET Inertia)
    0x09, 0x43, //     Usage (ET Friction)
    0x09, 0x28, //     Usage (ET Custom Force Data)
    0x15, 0x01, //     Logical Minimum (1)
    0x25, 0x0C, //     Logical Maximum (12)
    0x75, 0x08, //     Report Size (8)
    0x95, 0x01, //     Report Count (1)
    0xB1, 0x00, //     Feature (Data,Array,Abs)
    0xC0,       //   End Collection
    0x05, 0x01, //   Usage Page (Generic Desktop)
    // Extended usage 0x0001003B as used by PID 1.01 examples.
    0x0B, 0x3B, 0x00, 0x01, 0x00, // Usage (Byte Count)
    0x15, 0x00, //   Logical Minimum (0)
    0x25, 0xFF, //   Logical Maximum (255)
    0x75, 0x08, //   Report Size (8)
    0x95, 0x01, //   Report Count (1)
    0xB1, 0x02, //   Feature (Data,Var,Abs)
    0xC0,       // End Collection

    // Return to PID usage page after the Generic Desktop Byte Count field.
    0x05, 0x0F, // Usage Page (Physical Interface / PID)

    // PID Block Load Report (Feature)
    0x09, 0x89, // Usage (PID Block Load Report)
    0xA1, 0x02, // Collection (Logical)
    0x85, REPORT_ID_BLOCK_LOAD, // Report ID (Feature)
    0x09, 0x22, //   Usage (Effect Block Index)
    0x15, 0x01, //   Logical Minimum (1)
    0x25, 0x7F, //   Logical Maximum (127)
    0x75, 0x08, //   Report Size (8)
    0x95, 0x01, //   Report Count (1)
    0xB1, 0x02, //   Feature (Data,Var,Abs)
    0x09, 0x8B, //   Usage (Block Load Status)
    0xA1, 0x02, //   Collection (Logical)
    0x09, 0x8C, //     Usage (Block Load Success)
    0x09, 0x8D, //     Usage (Block Load Full)
    0x09, 0x8E, //     Usage (Block Load Error)
    0x15, 0x01, //     Logical Minimum (1)
    0x25, 0x03, //     Logical Maximum (3)
    0x75, 0x08, //     Report Size (8)
    0x95, 0x01, //     Report Count (1)
    0xB1, 0x00, //     Feature (Data,Array,Abs)
    0xC0,       //   End Collection
    0x09, 0xAC, //   Usage (RAM Pool Available)
    0x15, 0x00, //   Logical Minimum (0)
    0x27, 0xFF, 0xFF, 0x00, 0x00, // Logical Maximum (65535)
    0x75, 0x10, //   Report Size (16)
    0x95, 0x01, //   Report Count (1)
    0xB1, 0x02, //   Feature (Data,Var,Abs)
    0xC0,       // End Collection

    // PID Pool Report (Feature)
    0x09, 0x7F, // Usage (PID Pool Report)
    0xA1, 0x02, // Collection (Logical)
    0x85, REPORT_ID_PID_POOL, // Report ID (Feature)
    // Pool sizes (16-bit)
    0x09, 0x80, //   Usage (RAM Pool Size)
    0x09, 0x81, //   Usage (ROM Pool Size)
    0x15, 0x00, //   Logical Minimum (0)
    0x27, 0xFF, 0xFF, 0x00, 0x00, // Logical Maximum (65535)
    0x75, 0x10, //   Report Size (16)
    0x95, 0x02, //   Report Count (2)
    0xB1, 0x02, //   Feature (Data,Var,Abs)

    // Pool meta (8-bit)
    0x09, 0x82, //   Usage (ROM Effect Block Count)
    0x09, 0x83, //   Usage (Simultaneous Effects Max)
    0x09, 0x84, //   Usage (Pool Alignment)
    0x15, 0x00, //   Logical Minimum (0)
    0x25, 0xFF, //   Logical Maximum (255)
    0x75, 0x08, //   Report Size (8)
    0x95, 0x03, //   Report Count (3)
    0xB1, 0x02, //   Feature (Data,Var,Abs)

    0x09, 0xA8, //   Usage (Parameter Block Size)
    0xA1, 0x02, //   Collection (Logical)
    0x09, 0x21, //     Usage (Set Effect Report)
    0x09, 0x5A, //     Usage (Set Envelope Report)
    0x09, 0x5F, //     Usage (Set Condition Report)
    0x09, 0x6E, //     Usage (Set Periodic Report)
    0x09, 0x73, //     Usage (Set Constant Force Report)
    0x09, 0x74, //     Usage (Set Ramp Force Report)
    0x09, 0x6B, //     Usage (Set Custom Force Report)
    0x15, 0x00, //     Logical Minimum (0)
    0x26, 0xFF, 0x00, // Logical Maximum (255)
    0x75, 0x08, //     Report Size (8)
    0x95, 0x07, //     Report Count (7)
    0xB1, 0x02, //     Feature (Data,Var,Abs)
    0xC0,       //   End Collection

    // Pool flags (bitfield)
    0x09, 0xA9, //   Usage (Device Managed Pool)
    0x09, 0xAA, //   Usage (Shared Parameter Blocks)
    0x09, 0x67, //   Usage (Isoch Custom Force Enable)
    0x15, 0x00, //   Logical Minimum (0)
    0x25, 0x01, //   Logical Maximum (1)
    0x75, 0x01, //   Report Size (1)
    0x95, 0x03, //   Report Count (3)
    0xB1, 0x02, //   Feature (Data,Var,Abs)
    0x75, 0x05, //   Report Size (5)
    0x95, 0x01, //   Report Count (1)
    0xB1, 0x03, //   Feature (Const,Var,Abs) padding

    // RAM Pool Available (16-bit)
    0x09, 0xAC, //   Usage (RAM Pool Available)
    0x15, 0x00, //   Logical Minimum (0)
    0x27, 0xFF, 0xFF, 0x00, 0x00, // Logical Maximum (65535)
    0x75, 0x10, //   Report Size (16)
    0x95, 0x01, //   Report Count (1)
    0xB1, 0x02, //   Feature (Data,Var,Abs)
    0xC0,       // End Collection

    // PID Pool Move Report (Output)
    0x09, 0x85, // Usage (PID Pool Move Report)
    0xA1, 0x02, // Collection (Logical)
    0x85, REPORT_ID_POOL_MOVE, // Report ID (Output)
    0x09, 0x86, //   Usage (Move Source)
    0x09, 0x87, //   Usage (Move Destination)
    0x09, 0x88, //   Usage (Move Length)
    0x15, 0x00, //   Logical Minimum (0)
    0x26, 0xFD, 0x7F, // Logical Maximum (32765)
    0x75, 0x10, //   Report Size (16)
    0x95, 0x03, //   Report Count (3)
    0x91, 0x02, //   Output (Data,Var,Abs)
    0xC0,       // End Collection

    // Device Gain Report (Feature)
    0x09, 0x7D, // Usage (Device Gain Report)
    0xA1, 0x02, // Collection (Logical)
    0x85, REPORT_ID_DEVICE_GAIN, // Report ID (Feature)
    0x09, 0x7E, //   Usage (Device Gain)
    0x15, 0x00, //   Logical Minimum (0)
    0x25, 0xFF, //   Logical Maximum (255)
    0x75, 0x08, //   Report Size (8)
    0x95, 0x01, //   Report Count (1)
    0xB1, 0x02, //   Feature (Data,Var,Abs)
    0xC0,       // End Collection

    0xC0, //   End Collection (Normal / Physical)
    0xC0, // End Collection (Physical Interface Device / Logical)

    0xC0, // End Collection (Joystick Application)
};

uint8_t const *tud_hid_descriptor_report_cb(uint8_t instance) {
  (void)instance;
  return hid_report_desc;
}

// --------------------------------------------------------------------
// Device Descriptor
// --------------------------------------------------------------------

tusb_desc_device_t const desc_device = {
    .bLength = sizeof(tusb_desc_device_t),
    .bDescriptorType = TUSB_DESC_DEVICE,
    .bcdUSB = 0x0200,

    .bDeviceClass = TUSB_CLASS_UNSPECIFIED,
    .bDeviceSubClass = 0x00,
    .bDeviceProtocol = 0x00,

    .bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE,

    .idVendor = USB_VID,
    .idProduct = USB_PID,
    .bcdDevice = USB_BCD,

    .iManufacturer = 0x01,
    .iProduct = 0x02,
    .iSerialNumber = 0x03,

    .bNumConfigurations = 0x01,
};

uint8_t const *tud_descriptor_device_cb(void) { return (uint8_t const *)&desc_device; }

// --------------------------------------------------------------------
// Configuration Descriptor (1x HID, IN+OUT)
// --------------------------------------------------------------------

// Total length: Config (9) + Interface (9) + HID (9) + EP IN (7) + EP OUT (7) = 41
#define CONFIG_TOTAL_LEN 41

static uint8_t const desc_configuration[] = {
    // Configuration Descriptor
    0x09,                         // bLength
    TUSB_DESC_CONFIGURATION,      // bDescriptorType
    U16_TO_U8S_LE(CONFIG_TOTAL_LEN), // wTotalLength
    ITF_NUM_TOTAL,                // bNumInterfaces
    0x01,                         // bConfigurationValue
    0x00,                         // iConfiguration
    0xA0,                         // bmAttributes (Bus powered + Remote Wakeup)
    100,                          // bMaxPower (2mA units) => 200mA

    // Interface Descriptor
    0x09,                    // bLength
    TUSB_DESC_INTERFACE,     // bDescriptorType
    ITF_NUM_HID,             // bInterfaceNumber
    0x00,                    // bAlternateSetting
    0x02,                    // bNumEndpoints (IN, OUT)
    TUSB_CLASS_HID,          // bInterfaceClass
    0x00,                    // bInterfaceSubClass
    0x00,                    // bInterfaceProtocol
    0x00,                    // iInterface

    // HID Descriptor
    0x09,                    // bLength
    HID_DESC_TYPE_HID,       // bDescriptorType
    U16_TO_U8S_LE(0x0111),   // bcdHID
    0x00,                    // bCountryCode
    0x01,                    // bNumDescriptors
    HID_DESC_TYPE_REPORT,    // bDescriptorType
    U16_TO_U8S_LE(sizeof(hid_report_desc)), // wDescriptorLength

    // Endpoint Descriptor (IN)
    0x07,                    // bLength
    TUSB_DESC_ENDPOINT,      // bDescriptorType
    EPNUM_HID_IN,            // bEndpointAddress
    0x03,                    // bmAttributes (Interrupt)
    U16_TO_U8S_LE(CFG_TUD_HID_EP_BUFSIZE), // wMaxPacketSize
    0x01,                    // bInterval (1ms)

    // Endpoint Descriptor (OUT)
    0x07,                    // bLength
    TUSB_DESC_ENDPOINT,      // bDescriptorType
    EPNUM_HID_OUT,           // bEndpointAddress
    0x03,                    // bmAttributes (Interrupt)
    U16_TO_U8S_LE(CFG_TUD_HID_EP_BUFSIZE), // wMaxPacketSize
    0x01,                    // bInterval (1ms)
};

uint8_t const *tud_descriptor_configuration_cb(uint8_t index) {
  (void)index;
  return desc_configuration;
}

// --------------------------------------------------------------------
// String Descriptors
// --------------------------------------------------------------------

static char const *string_desc_arr[] = {
    (const char[]){0x09, 0x04}, // 0: English (0x0409)
    "Nero",                     // 1: Manufacturer
    "RP2040 DCS FFB Probe",     // 2: Product
    "0042",                     // 3: Serial (bump to avoid Windows descriptor caching)
};

static uint16_t _desc_str[32];

uint16_t const *tud_descriptor_string_cb(uint8_t index, uint16_t langid) {
  (void)langid;

  uint8_t chr_count;

  if (index == 0) {
    memcpy(&_desc_str[1], string_desc_arr[0], 2);
    chr_count = 1;
  } else {
    if (index >= (sizeof(string_desc_arr) / sizeof(string_desc_arr[0]))) {
      return NULL;
    }

    const char *str = string_desc_arr[index];
    chr_count = (uint8_t)strlen(str);
    if (chr_count > 31) {
      chr_count = 31;
    }

    for (uint8_t i = 0; i < chr_count; i++) {
      _desc_str[1 + i] = str[i];
    }
  }

  _desc_str[0] = (TUSB_DESC_STRING << 8) | (2 * chr_count + 2);
  return _desc_str;
}
