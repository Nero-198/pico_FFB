#include <stdio.h>
#include <string.h>

#include "bsp/board.h"
#include "pico/stdlib.h"
#include "tusb.h"

#include "ffb_reports.h"

static bool g_actuators_enabled = true;
static bool g_device_paused = false;
static uint8_t g_device_gain = 0xFF;
static bool g_any_effect_playing = false;
static uint32_t g_led_activity_until_ms = 0;

static joystick_report_t g_last_joystick_report = {.x = 0, .y = 0, .buttons = 0};

static uint32_t g_cnt_get_feature_pool = 0;
static uint32_t g_cnt_get_feature_gain = 0;
static uint32_t g_cnt_get_feature_block_load = 0;
static uint32_t g_cnt_get_input_pid_state = 0;
static uint32_t g_cnt_get_input_joystick = 0;
static uint32_t g_cnt_set_output = 0;
static uint32_t g_cnt_set_gain = 0;
static uint32_t g_cnt_set_feature = 0;
static uint32_t g_cnt_set_feature_create_effect = 0;
static uint32_t g_cnt_set_other = 0;

static inline uint32_t now_ms(void) { return to_ms_since_boot(get_absolute_time()); }

static uint8_t g_last_create_effect_type_sel = 0;
static uint8_t g_last_block_load_effect_index = 1;
static uint8_t g_last_block_load_status_sel = 1; // 1=Success,2=Full,3=Error

static void led_pulse(uint32_t duration_ms) {
  uint32_t until = now_ms() + duration_ms;
  if (until > g_led_activity_until_ms) {
    g_led_activity_until_ms = until;
  }
}

static void dump_bytes(char const *tag, uint8_t const *buf, uint16_t len) {
  printf("%s (%u):", tag, (unsigned)len);
  for (uint16_t i = 0; i < len; i++) {
    printf(" %02X", buf[i]);
  }
  printf("\n");
}

static uint16_t le16(uint8_t const *p) { return (uint16_t)p[0] | ((uint16_t)p[1] << 8); }

void tud_mount_cb(void) { printf("USB mounted\n"); }
void tud_umount_cb(void) { printf("USB unmounted\n"); }

void tud_suspend_cb(bool remote_wakeup_en) {
  printf("USB suspend (remote_wakeup=%u)\n", remote_wakeup_en ? 1u : 0u);
}

void tud_resume_cb(void) { printf("USB resume\n"); }

// TinyUSB HID callbacks -------------------------------------------------------

uint16_t tud_hid_get_report_cb(uint8_t instance,
                               uint8_t report_id,
                               hid_report_type_t report_type,
                               uint8_t *buffer,
                               uint16_t reqlen) {
  (void)instance;

  static bool seen_unknown_input[256];
  static bool seen_unknown_feature[256];
  static bool seen_unknown_other_type = false;

  if (report_type == HID_REPORT_TYPE_INPUT) {
    if (report_id == REPORT_ID_JOYSTICK) {
      g_cnt_get_input_joystick++;
      led_pulse(30);
      uint16_t n = (reqlen < sizeof(g_last_joystick_report)) ? reqlen : (uint16_t)sizeof(g_last_joystick_report);
      memcpy(buffer, &g_last_joystick_report, n);
      printf("GET_INPUT JOYSTICK (reqlen=%u)\n", (unsigned)reqlen);
      return n;
    }

    if (report_id == REPORT_ID_PID_STATE) {
      g_cnt_get_input_pid_state++;
      led_pulse(30);

      // PID Example format:
      // byte0: effect_block_index (7 bits) + rom_flag (1 bit)
      // byte1: effect_playing, device_paused, actuators_enabled, safety_switch + padding.
      pid_state_report_t st;
      st.effect_block_index_and_rom = 0x01; // index=1, rom=0
      // PID 1.0 example bit order: EffectPlaying, ActuatorsEnabled, SafetySwitch, ActuatorPower.
      st.flags = (uint8_t)((g_any_effect_playing ? 1u : 0u) |
                           ((g_actuators_enabled ? 1u : 0u) << 1) |
                           (1u << 2) | // Safety Switch=1
                           (1u << 3)); // Actuator Power=1

      uint16_t n = (reqlen < sizeof(st)) ? reqlen : (uint16_t)sizeof(st);
      memcpy(buffer, &st, n);
      printf("GET_INPUT PID_STATE (reqlen=%u)\n", (unsigned)reqlen);
      return n;
    }

    if (!seen_unknown_input[report_id]) {
      seen_unknown_input[report_id] = true;
      printf("GET_INPUT unknown rid=%u (reqlen=%u)\n", report_id, (unsigned)reqlen);
    }
    return 0;
  }

  if (report_type != HID_REPORT_TYPE_FEATURE) {
    if (!seen_unknown_other_type) {
      seen_unknown_other_type = true;
      printf("GET_REPORT unknown type=%u rid=%u (reqlen=%u)\n",
             (unsigned)report_type,
             report_id,
             (unsigned)reqlen);
    }
    return 0;
  }

  if (report_id == REPORT_ID_PID_POOL) {
    g_cnt_get_feature_pool++;
    led_pulse(30);
    printf("GET_FEATURE PID_POOL (reqlen=%u)\n", (unsigned)reqlen);

    pid_pool_report_t rep = {
        .ram_pool_size = FFB_RAM_POOL_SIZE,
        .rom_pool_size = 0,
        .rom_effect_block_count = 0,
        .simultaneous_effects_max = 16,
        .pool_alignment = 1,
        .parameter_block_size =
            {
                FFB_PBS_SET_EFFECT,
                FFB_PBS_SET_ENVELOPE,
                FFB_PBS_SET_CONDITION,
                FFB_PBS_SET_PERIODIC,
                FFB_PBS_SET_CONSTANT_FORCE,
                FFB_PBS_SET_RAMP_FORCE,
                FFB_PBS_SET_CUSTOM_FORCE,
            },
        .flags = 1, // device-managed pool (try to keep pid.dll on the safer path)
        .ram_pool_available = FFB_RAM_POOL_SIZE,
    };

    uint16_t n = (reqlen < sizeof(rep)) ? reqlen : (uint16_t)sizeof(rep);
    memcpy(buffer, &rep, n);
    return n;
  }

  if (report_id == REPORT_ID_BLOCK_LOAD) {
    g_cnt_get_feature_block_load++;
    led_pulse(30);
    printf("GET_FEATURE BLOCK_LOAD (reqlen=%u)\n", (unsigned)reqlen);

    pid_block_load_report_t rep = {
        .effect_block_index = g_last_block_load_effect_index,
        .block_load_status_sel = g_last_block_load_status_sel,
        .ram_pool_available = FFB_RAM_POOL_SIZE,
    };

    uint16_t n = (reqlen < sizeof(rep)) ? reqlen : (uint16_t)sizeof(rep);
    memcpy(buffer, &rep, n);
    return n;
  }

  if (report_id == REPORT_ID_DEVICE_GAIN) {
    g_cnt_get_feature_gain++;
    led_pulse(30);
    printf("GET_FEATURE DEVICE_GAIN (reqlen=%u)\n", (unsigned)reqlen);

    device_gain_report_t rep = {.gain = g_device_gain};
    uint16_t n = (reqlen < sizeof(rep)) ? reqlen : (uint16_t)sizeof(rep);
    memcpy(buffer, &rep, n);
    return n;
  }

  if (!seen_unknown_feature[report_id]) {
    seen_unknown_feature[report_id] = true;
    printf("GET_FEATURE unknown rid=%u (reqlen=%u)\n", report_id, (unsigned)reqlen);
  }
  return 0;
}

void tud_hid_set_report_cb(uint8_t instance,
                           uint8_t report_id,
                           hid_report_type_t report_type,
                           uint8_t const *buffer,
                           uint16_t bufsize) {
  (void)instance;

  // TinyUSB passes report_id separately for SET_REPORT(control). Depending on
  // transport, the raw buffer may or may not include Report ID; handle both.
  uint8_t rid = report_id;
  uint8_t const *payload = buffer;
  uint16_t payload_size = bufsize;
  if (rid == 0 && bufsize > 0) {
    rid = buffer[0];
    payload = buffer + 1;
    payload_size = bufsize - 1;
  }

  if (report_type == HID_REPORT_TYPE_FEATURE) {
    g_cnt_set_feature++;
    led_pulse(100);
    if (rid == REPORT_ID_CREATE_NEW_EFFECT) {
      if (payload_size < 2) {
        dump_bytes("CreateNewEffect short", payload, payload_size);
        return;
      }

      g_cnt_set_feature_create_effect++;
      uint8_t type_sel = payload[0];
      uint8_t byte_count = payload[1];
      g_last_create_effect_type_sel = type_sel;

      // Deterministic indices per effect type selector.
      // Constant=1, Spring=2, Damper=3 (others not supported yet).
      uint8_t idx = 1;
      switch (type_sel) {
      case 1: // Constant
        idx = 1;
        break;
      case 8: // Spring
        idx = 2;
        break;
      case 9: // Damper
        idx = 3;
        break;
      default:
        idx = 1;
        break;
      }

      g_last_block_load_effect_index = idx;
      g_last_block_load_status_sel = (type_sel == 1 || type_sel == 8 || type_sel == 9) ? 1u : 3u;

      printf("CreateNewEffect(FEAT): type_sel=%u byte_count=%u -> idx=%u status=%u\n",
             (unsigned)type_sel,
             (unsigned)byte_count,
             (unsigned)g_last_block_load_effect_index,
             (unsigned)g_last_block_load_status_sel);
      return;
    }
    if (rid == REPORT_ID_DEVICE_GAIN && payload_size >= 1) {
      g_device_gain = payload[0];
      g_cnt_set_gain++;
      printf("DeviceGain(FEAT): %u\n", (unsigned)g_device_gain);
      return;
    }

    printf("SET_FEATURE rid=%u len=%u\n", rid, (unsigned)payload_size);
    dump_bytes("raw", payload, payload_size);
    return;
  }

  if (report_type != HID_REPORT_TYPE_OUTPUT) {
    g_cnt_set_other++;
    led_pulse(100);
    printf("SET_REPORT unknown type=%u rid=%u len=%u\n", (unsigned)report_type, rid, (unsigned)payload_size);
    dump_bytes("raw", payload, payload_size);
    return;
  }

  g_cnt_set_output++;
  led_pulse(100);

  switch (rid) {
  case REPORT_ID_DEVICE_GAIN: {
    if (payload_size < 1) {
      dump_bytes("DeviceGain(OUT) short", payload, payload_size);
      return;
    }
    g_device_gain = payload[0];
    g_cnt_set_gain++;
    printf("DeviceGain(OUT): %u\n", (unsigned)g_device_gain);
  } break;

  case REPORT_ID_DEVICE_CONTROL: {
    if (payload_size < 1) {
      dump_bytes("DeviceControl short", payload, payload_size);
      return;
    }
    uint8_t ctrl = payload[0];
    uint8_t mapped = ctrl;
    if (ctrl >= 0x97 && ctrl <= 0x9C) {
      mapped = (uint8_t)(ctrl - 0x96); // => 1..6
    }
    printf("DeviceControl: raw=0x%02X mapped=%u\n", (unsigned)ctrl, (unsigned)mapped);
    switch (mapped) {
    case 1: // Enable Actuators
      g_actuators_enabled = true;
      break;
    case 2: // Disable Actuators
      g_actuators_enabled = false;
      break;
    case 3: // Stop All Effects
      g_any_effect_playing = false;
      break;
    case 4: // Device Reset
      // Some hosts (e.g., games) issue "Device Reset" without subsequently
      // sending "Enable Actuators". Treat reset as returning to a usable
      // power-on state (actuators enabled) so effects can be started.
      g_actuators_enabled = true;
      g_device_paused = false;
      g_any_effect_playing = false;
      break;
    case 5: // Device Pause
      g_device_paused = true;
      break;
    case 6: // Device Continue
      g_device_paused = false;
      break;
    default:
      break;
    }
  } break;

  case REPORT_ID_POOL_MOVE: {
    if (payload_size < 6) {
      dump_bytes("PoolMove short", payload, payload_size);
      return;
    }
    uint16_t src = le16(payload + 0);
    uint16_t dst = le16(payload + 2);
    uint16_t len = le16(payload + 4);
    printf("PoolMove: src=%u dst=%u len=%u\n", (unsigned)src, (unsigned)dst, (unsigned)len);
  } break;

  case REPORT_ID_SET_EFFECT: {
    if (payload_size < 17) {
      dump_bytes("SetEffect short", payload, payload_size);
      return;
    }

    uint8_t idx_rom = payload[0];
    uint8_t idx = (uint8_t)(idx_rom & 0x7Fu);
    uint8_t rom = (uint8_t)((idx_rom >> 7) & 1u);
    uint8_t effect_type = payload[1];
    uint16_t duration = le16(payload + 2);
    uint16_t trig_rep = le16(payload + 4);
    uint16_t sample = le16(payload + 6);
    uint8_t gain = payload[8];
    uint8_t trig_btn = payload[9];
    uint8_t axes = payload[10];
    uint8_t dir_x = payload[11];
    uint8_t dir_y = payload[12];
    uint16_t tsbo1 = le16(payload + 13);
    uint16_t tsbo2 = le16(payload + 15);

    printf("SetEffect: idx=%u rom=%u type_sel=%u dur=%u trig_rep=%u sample=%u gain=%u trig_btn=%u axes=0x%02X dir=[%u,%u] tsbo=[%u,%u]\n",
           (unsigned)idx,
           (unsigned)rom,
           (unsigned)effect_type,
           (unsigned)duration,
           (unsigned)trig_rep,
           (unsigned)sample,
           (unsigned)gain,
           (unsigned)trig_btn,
           (unsigned)axes,
           (unsigned)dir_x,
           (unsigned)dir_y,
           (unsigned)tsbo1,
           (unsigned)tsbo2);
  } break;

  case REPORT_ID_SET_ENVELOPE: {
    if (payload_size < 8) {
      dump_bytes("SetEnvelope short", payload, payload_size);
      return;
    }
    uint16_t pbo_rom = le16(payload + 0);
    uint16_t pbo = (uint16_t)(pbo_rom & 0x7FFFu);
    uint8_t rom = (uint8_t)((pbo_rom >> 15) & 1u);
    uint8_t atk_lvl = payload[2];
    uint8_t fade_lvl = payload[3];
    uint16_t atk_t = le16(payload + 4);
    uint16_t fade_t = le16(payload + 6);
    printf("SetEnvelope: pbo=%u rom=%u atk_lvl=%u fade_lvl=%u atk_t=%u fade_t=%u\n",
           (unsigned)pbo,
           (unsigned)rom,
           (unsigned)atk_lvl,
           (unsigned)fade_lvl,
           (unsigned)atk_t,
           (unsigned)fade_t);
  } break;

  case REPORT_ID_SET_CONDITION: {
    if (payload_size < 14) {
      dump_bytes("SetCondition short", payload, payload_size);
      return;
    }
    uint16_t pbo_rom = le16(payload + 0);
    uint16_t pbo = (uint16_t)(pbo_rom & 0x7FFFu);
    uint8_t rom = (uint8_t)((pbo_rom >> 15) & 1u);

    int16_t cp_off = (int16_t)le16(payload + 2);
    int16_t pos_coeff = (int16_t)le16(payload + 4);
    int16_t neg_coeff = (int16_t)le16(payload + 6);
    uint16_t pos_sat = le16(payload + 8);
    uint16_t neg_sat = le16(payload + 10);
    uint16_t dead_band = le16(payload + 12);

    printf("SetCondition: pbo=%u rom=%u cp_off=%d pos_coeff=%d neg_coeff=%d pos_sat=%u neg_sat=%u dead_band=%u\n",
           (unsigned)pbo,
           (unsigned)rom,
           (int)cp_off,
           (int)pos_coeff,
           (int)neg_coeff,
           (unsigned)pos_sat,
           (unsigned)neg_sat,
           (unsigned)dead_band);
  } break;

  case REPORT_ID_SET_CONSTANT_FORCE: {
    if (payload_size < 3) {
      dump_bytes("SetConstantForce short", payload, payload_size);
      return;
    }
    uint16_t pbo_rom = le16(payload + 0);
    uint16_t pbo = (uint16_t)(pbo_rom & 0x7FFFu);
    uint8_t rom = (uint8_t)((pbo_rom >> 15) & 1u);
    uint8_t mag = payload[2];
    printf("SetConstantForce: pbo=%u rom=%u mag=%u\n", (unsigned)pbo, (unsigned)rom, (unsigned)mag);
  } break;

  case REPORT_ID_EFFECT_OPERATION: {
    if (payload_size < 3) {
      dump_bytes("EffectOperation short", payload, payload_size);
      return;
    }
    uint8_t idx_rom = payload[0];
    uint8_t idx = (uint8_t)(idx_rom & 0x7Fu);
    uint8_t rom = (uint8_t)((idx_rom >> 7) & 1u);
    uint8_t op = payload[1];
    uint8_t mapped = op;
    if (op >= 0x79 && op <= 0x7B) {
      mapped = (uint8_t)(op - 0x78); // => 1..3 (usage IDs)
    }
    uint8_t loops = payload[2];

    if (mapped == 1 || mapped == 2) {
      g_any_effect_playing = true;
    } else if (mapped == 3) {
      g_any_effect_playing = false;
    }

    printf("EffectOperation: idx=%u rom=%u op_raw=0x%02X op=%u loops=%u\n",
           (unsigned)idx,
           (unsigned)rom,
           (unsigned)op,
           (unsigned)mapped,
           (unsigned)loops);
  } break;

  default:
    printf("HID OUT: rid=%u len=%u\n", (unsigned)rid, (unsigned)payload_size);
    dump_bytes("raw", payload, payload_size);
    break;
  }
}

// -----------------------------------------------------------------------------

static void led_task(void) {
  static uint32_t last_blink_ms = 0;
  static bool blink_on = false;

  uint32_t t = now_ms();

  if (t - last_blink_ms >= 500) {
    blink_on = !blink_on;
    last_blink_ms = t;
  }

  bool led_on = blink_on;
  if (t < g_led_activity_until_ms) {
    led_on = true;
  }
  board_led_write(led_on);
}

static void heartbeat_log_task(void) {
  static uint32_t last_ms = 0;
  uint32_t t = now_ms();
  if (t - last_ms < 1000) {
    return;
  }
  last_ms = t;

  printf("alive t=%ums mounted=%u gain=%u act=%u paused=%u playing=%u out=%u set_gain=%u set_feat=%u set_create=%u get_pool=%u get_gain=%u get_load=%u get_in_state=%u get_in_joy=%u\n",
         (unsigned)t,
         tud_mounted() ? 1u : 0u,
         (unsigned)g_device_gain,
         g_actuators_enabled ? 1u : 0u,
         g_device_paused ? 1u : 0u,
         g_any_effect_playing ? 1u : 0u,
         (unsigned)g_cnt_set_output,
         (unsigned)g_cnt_set_gain,
         (unsigned)g_cnt_set_feature,
         (unsigned)g_cnt_set_feature_create_effect,
         (unsigned)g_cnt_get_feature_pool,
         (unsigned)g_cnt_get_feature_gain,
         (unsigned)g_cnt_get_feature_block_load,
         (unsigned)g_cnt_get_input_pid_state,
         (unsigned)g_cnt_get_input_joystick);
}

static void send_input_reports_task(void) {
  static uint32_t last_joy_ms = 0;
  static uint32_t last_state_ms = 0;

  if (!tud_hid_ready()) {
    return;
  }

  uint32_t t = now_ms();

  if (t - last_joy_ms >= 4) {
    // Small motion so you can see it in joy.cpl, but it shouldn't matter for FFB.
    int16_t v = (int16_t)((t % 2000) - 1000) * 16;
    joystick_report_t rep = {
        .x = v,
        .y = (int16_t)-v,
        .buttons = 0,
    };
    g_last_joystick_report = rep;
    tud_hid_report(REPORT_ID_JOYSTICK, &rep, sizeof(rep));
    last_joy_ms = t;
  }

  if (t - last_state_ms >= 10) {
    pid_state_report_t st;
    st.effect_block_index_and_rom = 0x01; // index=1, rom=0
    // PID 1.0 example bit order: EffectPlaying, ActuatorsEnabled, SafetySwitch, ActuatorPower.
    st.flags = (uint8_t)((g_any_effect_playing ? 1u : 0u) |
                         ((g_actuators_enabled ? 1u : 0u) << 1) |
                         (1u << 2) | // Safety Switch=1
                         (1u << 3)); // Actuator Power=1
    tud_hid_report(REPORT_ID_PID_STATE, &st, sizeof(st));
    last_state_ms = t;
  }
}

int main(void) {
  stdio_init_all();

  sleep_ms(200);
  printf("\nRP2040 DCS FFB Probe boot (usb_serial=0042)\n");

  board_init();
  tusb_init();

  while (true) {
    tud_task();
    led_task();
    heartbeat_log_task();
    send_input_reports_task();
    tight_loop_contents();
  }
}
