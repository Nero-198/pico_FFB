#pragma once

// TinyUSB configuration for RP2040 device mode (HID only).
//
// Important: Keep this header to macro definitions only. Do not include
// board/usb headers here since they may include `tusb.h` which includes this
// file, and ordering matters.

// USB port (device mode, full speed)
#define CFG_TUSB_RHPORT0_MODE     (OPT_MODE_DEVICE | OPT_MODE_FULL_SPEED)

// TinyUSB internal buffer alignment
#ifndef CFG_TUSB_MEM_SECTION
#define CFG_TUSB_MEM_SECTION
#endif

#ifndef CFG_TUSB_MEM_ALIGN
#define CFG_TUSB_MEM_ALIGN        __attribute__((aligned(4)))
#endif

#define CFG_TUD_ENABLED           1

#define CFG_TUD_ENDPOINT0_SIZE    64

// Device class drivers
#define CFG_TUD_CDC               0
#define CFG_TUD_MSC               0
#define CFG_TUD_HID               1

// HID
#define CFG_TUD_HID_EP_BUFSIZE    64
