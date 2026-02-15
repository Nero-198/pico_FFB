#define DIRECTINPUT_VERSION 0x0800

#include <dinput.h>
#include <hidsdi.h>
#include <hidpi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <windows.h>

typedef struct {
  IDirectInput8 *di;
  IDirectInputDevice8 *dev;
  DWORD best_score;
  GUID best_ffdriver;
  DWORD enum_index;
  DWORD best_index;
  struct {
    int list_only;
    int any_device;
    int dump_hid;
    int effect_set;
    int effect; // 0=constant, 1=spring, 2=damper, 3=all
    DWORD seconds;
    DWORD update_ms; // 0=off
    int index_set;
    DWORD index;
    int name_set;
    const char *name_substr; // UTF-8 (ASCII expected)
    int vid_set;
    WORD vid;
    int pid_set;
    WORD pid;
  } opts;
} ctx_t;

#define COM_CALL(obj, method, ...) (obj)->lpVtbl->method((obj), __VA_ARGS__)
#define COM_CALL0(obj, method) (obj)->lpVtbl->method((obj))

static const char *av_op_name(ULONG_PTR op) {
  switch (op) {
  case 0:
    return "read";
  case 1:
    return "write";
  case 8:
    return "execute";
  default:
    return "unknown";
  }
}

static LONG WINAPI unhandled_exception_filter(EXCEPTION_POINTERS *ep) {
  if (!ep || !ep->ExceptionRecord) {
    return EXCEPTION_EXECUTE_HANDLER;
  }

  DWORD code = ep->ExceptionRecord->ExceptionCode;
  void *addr = ep->ExceptionRecord->ExceptionAddress;

  printf("\n*** UNHANDLED EXCEPTION ***\n");
  printf("code=0x%08lX addr=%p\n", (unsigned long)code, addr);

  if (code == EXCEPTION_ACCESS_VIOLATION && ep->ExceptionRecord->NumberParameters >= 2) {
    ULONG_PTR op = ep->ExceptionRecord->ExceptionInformation[0];
    void *fault_addr = (void *)ep->ExceptionRecord->ExceptionInformation[1];
    printf("access_violation: op=%s fault_addr=%p\n", av_op_name(op), fault_addr);
  }

  HMODULE mod = NULL;
  char mod_path[MAX_PATH];
  mod_path[0] = 0;

  if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                         (LPCSTR)addr,
                         &mod) &&
      mod) {
    GetModuleFileNameA(mod, mod_path, (DWORD)sizeof(mod_path));
    unsigned long long off = (unsigned long long)((uintptr_t)addr - (uintptr_t)mod);
    printf("module=%s base=%p offset=0x%llX\n", mod_path[0] ? mod_path : "(unknown)", (void *)mod, off);
  }

  fflush(stdout);
  return EXCEPTION_EXECUTE_HANDLER;
}

static void print_usage(const char *prog) {
  printf(
      "usage: %s [--list] [--any] [--index N] [--name SUBSTR] [--vid HEX] [--pid HEX] [--dump-hid]\n"
      "          [--effect constant|spring|damper|all] [--seconds N] [--update-ms N]\n",
      prog);
  printf("\n");
  printf("default: target VID=0xCAFE PID=0x4020\n");
  printf("default: effect=constant seconds=3\n");
  printf("\n");
  printf("examples:\n");
  printf("  %s --list\n", prog);
  printf("  %s --name vjoy\n", prog);
  printf("  %s --index 3\n", prog);
  printf("  %s --any\n", prog);
  printf("  %s --effect spring --seconds 5\n", prog);
  printf("  %s --effect damper --seconds 5 --update-ms 50\n", prog);
}

static int ascii_tolower(int c) {
  if (c >= 'A' && c <= 'Z') {
    return c - 'A' + 'a';
  }
  return c;
}

static int contains_substr_ascii_ci(const char *haystack_utf8, const char *needle_ascii) {
  if (!haystack_utf8 || !needle_ascii || !needle_ascii[0]) {
    return 0;
  }
  for (const char *h = haystack_utf8; *h; h++) {
    const char *h2 = h;
    const char *n2 = needle_ascii;
    while (*h2 && *n2) {
      int hc = (unsigned char)*h2;
      int nc = (unsigned char)*n2;
      if (ascii_tolower(hc) != ascii_tolower(nc)) {
        break;
      }
      h2++;
      n2++;
    }
    if (!*n2) {
      return 1;
    }
  }
  return 0;
}

static int streq_ascii_ci(const char *a, const char *b) {
  if (!a || !b) {
    return 0;
  }
  while (*a && *b) {
    if (ascii_tolower((unsigned char)*a) != ascii_tolower((unsigned char)*b)) {
      return 0;
    }
    a++;
    b++;
  }
  return *a == 0 && *b == 0;
}

static int parse_effect_kind(const char *s, int *out) {
  if (!s || !out) {
    return 0;
  }
  if (streq_ascii_ci(s, "constant") || streq_ascii_ci(s, "const") || streq_ascii_ci(s, "cf")) {
    *out = 0;
    return 1;
  }
  if (streq_ascii_ci(s, "spring")) {
    *out = 1;
    return 1;
  }
  if (streq_ascii_ci(s, "damper") || streq_ascii_ci(s, "damp")) {
    *out = 2;
    return 1;
  }
  if (streq_ascii_ci(s, "all")) {
    *out = 3;
    return 1;
  }
  return 0;
}

static void tstr_to_utf8(const TCHAR *ts, char *out, size_t out_size) {
  if (!out || out_size == 0) {
    return;
  }
  out[0] = 0;
  if (!ts) {
    return;
  }
#if defined(UNICODE) || defined(_UNICODE)
  int n = WideCharToMultiByte(CP_UTF8, 0, ts, -1, out, (int)out_size, NULL, NULL);
  if (n <= 0) {
    out[0] = 0;
    return;
  }
#else
  strncpy(out, ts, out_size - 1);
  out[out_size - 1] = 0;
#endif
}

static int parse_u32(const char *s, DWORD *out) {
  if (!s || !out) {
    return 0;
  }
  char *end = NULL;
  unsigned long v = strtoul(s, &end, 0);
  if (!end || *end != '\0') {
    return 0;
  }
  *out = (DWORD)v;
  return 1;
}

static int parse_word_hex(const char *s, WORD *out) {
  if (!s || !out) {
    return 0;
  }
  char *end = NULL;
  unsigned long v = strtoul(s, &end, 0);
  if (!end || *end != '\0' || v > 0xFFFFul) {
    return 0;
  }
  *out = (WORD)v;
  return 1;
}

static void print_wstr_utf8(const WCHAR *ws) {
  if (!ws) {
    printf("(null)");
    return;
  }
  char buf[2048];
  int n = WideCharToMultiByte(CP_UTF8, 0, ws, -1, buf, (int)sizeof(buf), NULL, NULL);
  if (n <= 0) {
    printf("(wstr conv failed)");
    return;
  }
  printf("%s", buf);
}

static void print_tstr(const TCHAR *ts) {
#if defined(UNICODE) || defined(_UNICODE)
  print_wstr_utf8(ts);
#else
  printf("%s", ts ? ts : "(null)");
#endif
}

static HWND create_hidden_window(void) {
  HINSTANCE hinst = GetModuleHandleA(NULL);

  WNDCLASSEXA wc;
  ZeroMemory(&wc, sizeof(wc));
  wc.cbSize = sizeof(wc);
  wc.lpfnWndProc = DefWindowProcA;
  wc.hInstance = hinst;
  wc.lpszClassName = "dinput_ffb_test_hidden_window";

  RegisterClassExA(&wc); // OK if already registered

  HWND hwnd = CreateWindowExA(0,
                              wc.lpszClassName,
                              "dinput_ffb_test",
                              WS_OVERLAPPEDWINDOW,
                              CW_USEDEFAULT,
                              CW_USEDEFAULT,
                              320,
                              240,
                              NULL,
                              NULL,
                              hinst,
                              NULL);
  if (hwnd) {
    // Keep it visible (minimized) so DirectInput always gets a "real" HWND that
    // belongs to this process even under Windows Terminal / ConPTY.
    ShowWindow(hwnd, SW_SHOWMINNOACTIVE);
    UpdateWindow(hwnd);
  }
  return hwnd;
}

static void print_guid(const GUID *g) {
  printf("{%08lX-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X}",
         (unsigned long)g->Data1,
         (unsigned)g->Data2,
         (unsigned)g->Data3,
         (unsigned)g->Data4[0],
         (unsigned)g->Data4[1],
         (unsigned)g->Data4[2],
         (unsigned)g->Data4[3],
         (unsigned)g->Data4[4],
         (unsigned)g->Data4[5],
         (unsigned)g->Data4[6],
         (unsigned)g->Data4[7]);
}

static void com_probe_clsid(const char *name, const GUID *clsid) {
  IUnknown *unk = NULL;
  HRESULT hr = CoCreateInstance(clsid, NULL, CLSCTX_INPROC_SERVER, &IID_IUnknown, (void **)&unk);
  printf("CoCreateInstance(%s) hr=0x%08lX unk=%p\n", name, (unsigned long)hr, (void *)unk);
  if (unk) {
    COM_CALL0(unk, Release);
  }
}

static void probe_effect_info(IDirectInputDevice8 *dev, const char *name, const GUID *guid) {
  if (!dev || !guid) {
    return;
  }
  DIEFFECTINFO ei;
  ZeroMemory(&ei, sizeof(ei));
  ei.dwSize = sizeof(ei);
  HRESULT hr = COM_CALL(dev, GetEffectInfo, &ei, guid);
  printf("GetEffectInfo(%s) hr=0x%08lX", name, (unsigned long)hr);
  if (SUCCEEDED(hr)) {
    printf(" effType=0x%08lX staticParams=0x%08lX dynamicParams=0x%08lX\n",
           (unsigned long)ei.dwEffType,
           (unsigned long)ei.dwStaticParams,
           (unsigned long)ei.dwDynamicParams);
  } else {
    printf("\n");
  }
}

static HRESULT get_vidpid(IDirectInputDevice8 *dev, WORD *vid, WORD *pid) {
  DIPROPDWORD pd;
  ZeroMemory(&pd, sizeof(pd));
  pd.diph.dwSize = sizeof(pd);
  pd.diph.dwHeaderSize = sizeof(pd.diph);
  pd.diph.dwObj = 0;
  pd.diph.dwHow = DIPH_DEVICE;

  HRESULT hr = COM_CALL(dev, GetProperty, DIPROP_VIDPID, &pd.diph);
  if (FAILED(hr)) {
    return hr;
  }

  // Typically: LOWORD=VID, HIWORD=PID (documented as MAKELONG(VID,PID)).
  *vid = LOWORD(pd.dwData);
  *pid = HIWORD(pd.dwData);
  return S_OK;
}

static HRESULT get_guidandpath(IDirectInputDevice8 *dev, DIPROPGUIDANDPATH *out) {
  if (!out) {
    return E_INVALIDARG;
  }
  ZeroMemory(out, sizeof(*out));
  out->diph.dwSize = sizeof(*out);
  out->diph.dwHeaderSize = sizeof(out->diph);
  out->diph.dwObj = 0;
  out->diph.dwHow = DIPH_DEVICE;
  return COM_CALL(dev, GetProperty, DIPROP_GUIDANDPATH, &out->diph);
}

static void dump_hid_value_caps(const char *label,
                                const HIDP_VALUE_CAPS *caps,
                                USHORT count,
                                USAGE only_page) {
  printf("HID %s value caps: count=%u\n", label, (unsigned)count);
  for (USHORT i = 0; i < count; i++) {
    const HIDP_VALUE_CAPS *c = &caps[i];
    if (only_page != 0 && c->UsagePage != only_page) {
      continue;
    }
    printf("  rid=%u page=0x%04X is_range=%u bit_size=%u report_count=%u\n",
           (unsigned)c->ReportID,
           (unsigned)c->UsagePage,
           (unsigned)c->IsRange,
           (unsigned)c->BitSize,
           (unsigned)c->ReportCount);
    if (c->IsRange) {
      printf("    usage=[0x%04X..0x%04X] data_index=[%u..%u]\n",
             (unsigned)c->Range.UsageMin,
             (unsigned)c->Range.UsageMax,
             (unsigned)c->Range.DataIndexMin,
             (unsigned)c->Range.DataIndexMax);
    } else {
      printf("    usage=0x%04X data_index=%u\n",
             (unsigned)c->NotRange.Usage,
             (unsigned)c->NotRange.DataIndex);
    }
  }
}

static void dump_hid_button_caps(const char *label,
                                 const HIDP_BUTTON_CAPS *caps,
                                 USHORT count,
                                 USAGE only_page) {
  printf("HID %s button caps: count=%u\n", label, (unsigned)count);
  for (USHORT i = 0; i < count; i++) {
    const HIDP_BUTTON_CAPS *c = &caps[i];
    if (only_page != 0 && c->UsagePage != only_page) {
      continue;
    }
    printf("  rid=%u page=0x%04X is_range=%u\n",
           (unsigned)c->ReportID,
           (unsigned)c->UsagePage,
           (unsigned)c->IsRange);
    if (c->IsRange) {
      printf("    usage=[0x%04X..0x%04X] data_index=[%u..%u]\n",
             (unsigned)c->Range.UsageMin,
             (unsigned)c->Range.UsageMax,
             (unsigned)c->Range.DataIndexMin,
             (unsigned)c->Range.DataIndexMax);
    } else {
      printf("    usage=0x%04X data_index=%u\n",
             (unsigned)c->NotRange.Usage,
             (unsigned)c->NotRange.DataIndex);
    }
  }
}

static void dump_hid_caps_from_path(const WCHAR *path) {
  if (!path || !path[0]) {
    printf("HID path: (empty)\n");
    return;
  }
  printf("HID path: ");
  print_wstr_utf8(path);
  printf("\n");

  HANDLE h = CreateFileW(path,
                         GENERIC_READ | GENERIC_WRITE,
                         FILE_SHARE_READ | FILE_SHARE_WRITE,
                         NULL,
                         OPEN_EXISTING,
                         0,
                         NULL);
  if (h == INVALID_HANDLE_VALUE) {
    printf("CreateFileW(HID path) failed: GetLastError=%lu\n", (unsigned long)GetLastError());
    return;
  }

  PHIDP_PREPARSED_DATA ppd = NULL;
  if (!HidD_GetPreparsedData(h, &ppd) || !ppd) {
    printf("HidD_GetPreparsedData failed: GetLastError=%lu\n", (unsigned long)GetLastError());
    CloseHandle(h);
    return;
  }

  HIDP_CAPS caps;
  NTSTATUS st = HidP_GetCaps(ppd, &caps);
  if (st != HIDP_STATUS_SUCCESS) {
    printf("HidP_GetCaps failed: NTSTATUS=0x%08lX\n", (unsigned long)st);
    HidD_FreePreparsedData(ppd);
    CloseHandle(h);
    return;
  }

  printf("HID caps: usage=0x%04X:%04X in=%u out=%u feat=%u\n",
         (unsigned)caps.UsagePage,
         (unsigned)caps.Usage,
         (unsigned)caps.InputReportByteLength,
         (unsigned)caps.OutputReportByteLength,
         (unsigned)caps.FeatureReportByteLength);
  printf("HID caps counts: in_val=%u out_val=%u feat_val=%u in_btn=%u out_btn=%u feat_btn=%u\n",
         (unsigned)caps.NumberInputValueCaps,
         (unsigned)caps.NumberOutputValueCaps,
         (unsigned)caps.NumberFeatureValueCaps,
         (unsigned)caps.NumberInputButtonCaps,
         (unsigned)caps.NumberOutputButtonCaps,
         (unsigned)caps.NumberFeatureButtonCaps);

  USAGE pid_page = 0x000F;

  if (caps.NumberOutputValueCaps) {
    HIDP_VALUE_CAPS *vc = (HIDP_VALUE_CAPS *)calloc(caps.NumberOutputValueCaps, sizeof(HIDP_VALUE_CAPS));
    if (vc) {
      USHORT n = caps.NumberOutputValueCaps;
      st = HidP_GetValueCaps(HidP_Output, vc, &n, ppd);
      if (st == HIDP_STATUS_SUCCESS) {
        dump_hid_value_caps("output", vc, n, pid_page);
      } else {
        printf("HidP_GetValueCaps(Output) failed: NTSTATUS=0x%08lX\n", (unsigned long)st);
      }
      free(vc);
    }
  }

  if (caps.NumberOutputButtonCaps) {
    HIDP_BUTTON_CAPS *bc = (HIDP_BUTTON_CAPS *)calloc(caps.NumberOutputButtonCaps, sizeof(HIDP_BUTTON_CAPS));
    if (bc) {
      USHORT n = caps.NumberOutputButtonCaps;
      st = HidP_GetButtonCaps(HidP_Output, bc, &n, ppd);
      if (st == HIDP_STATUS_SUCCESS) {
        dump_hid_button_caps("output", bc, n, pid_page);
      } else {
        printf("HidP_GetButtonCaps(Output) failed: NTSTATUS=0x%08lX\n", (unsigned long)st);
      }
      free(bc);
    }
  }

  if (caps.NumberFeatureValueCaps) {
    HIDP_VALUE_CAPS *vc = (HIDP_VALUE_CAPS *)calloc(caps.NumberFeatureValueCaps, sizeof(HIDP_VALUE_CAPS));
    if (vc) {
      USHORT n = caps.NumberFeatureValueCaps;
      st = HidP_GetValueCaps(HidP_Feature, vc, &n, ppd);
      if (st == HIDP_STATUS_SUCCESS) {
        dump_hid_value_caps("feature", vc, n, pid_page);
      } else {
        printf("HidP_GetValueCaps(Feature) failed: NTSTATUS=0x%08lX\n", (unsigned long)st);
      }
      free(vc);
    }
  }

  if (caps.NumberFeatureButtonCaps) {
    HIDP_BUTTON_CAPS *bc = (HIDP_BUTTON_CAPS *)calloc(caps.NumberFeatureButtonCaps, sizeof(HIDP_BUTTON_CAPS));
    if (bc) {
      USHORT n = caps.NumberFeatureButtonCaps;
      st = HidP_GetButtonCaps(HidP_Feature, bc, &n, ppd);
      if (st == HIDP_STATUS_SUCCESS) {
        dump_hid_button_caps("feature", bc, n, pid_page);
      } else {
        printf("HidP_GetButtonCaps(Feature) failed: NTSTATUS=0x%08lX\n", (unsigned long)st);
      }
      free(bc);
    }
  }

  HidD_FreePreparsedData(ppd);
  CloseHandle(h);
}

static BOOL CALLBACK enum_dev_cb(const DIDEVICEINSTANCE *inst, VOID *user) {
  ctx_t *ctx = (ctx_t *)user;
  DWORD idx = ctx->enum_index++;

  IDirectInputDevice8 *dev = NULL;
  HRESULT hr = COM_CALL(ctx->di, CreateDevice, &inst->guidInstance, &dev, NULL);
  if (FAILED(hr) || !dev) {
    return DIENUM_CONTINUE;
  }

  WORD vid = 0, pid = 0;
  HRESULT hr_vidpid = get_vidpid(dev, &vid, &pid);

  DIDEVCAPS caps;
  ZeroMemory(&caps, sizeof(caps));
  caps.dwSize = sizeof(caps);
  HRESULT hr_caps = COM_CALL(dev, GetCapabilities, &caps);
  DWORD caps_flags = SUCCEEDED(hr_caps) ? caps.dwFlags : 0;
  int is_ffb = (caps_flags & DIDC_FORCEFEEDBACK) != 0;

  char product_utf8[512];
  char instance_utf8[512];
  tstr_to_utf8(inst->tszProductName, product_utf8, sizeof(product_utf8));
  tstr_to_utf8(inst->tszInstanceName, instance_utf8, sizeof(instance_utf8));

  int name_match = 0;
  if (ctx->opts.name_set && ctx->opts.name_substr) {
    name_match = contains_substr_ascii_ci(product_utf8, ctx->opts.name_substr) ||
                 contains_substr_ascii_ci(instance_utf8, ctx->opts.name_substr);
  }

  int vid_match = (!ctx->opts.vid_set) || (SUCCEEDED(hr_vidpid) && vid == ctx->opts.vid);
  int pid_match = (!ctx->opts.pid_set) || (SUCCEEDED(hr_vidpid) && pid == ctx->opts.pid);

  int is_target = 0;
  if (ctx->opts.index_set) {
    is_target = (idx == ctx->opts.index);
  } else if (ctx->opts.name_set) {
    is_target = name_match;
  } else if (ctx->opts.any_device) {
    is_target = 1;
  } else {
    is_target = vid_match && pid_match;
  }

  if (SUCCEEDED(hr_vidpid)) {
    printf("found[idx=%lu]: ", (unsigned long)idx);
    print_tstr(inst->tszProductName);
    printf(" [");
    print_tstr(inst->tszInstanceName);
    printf("] (VID=%04X PID=%04X usage=%04X:%04X ffdriver=",
           (unsigned)vid,
           (unsigned)pid,
           (unsigned)inst->wUsagePage,
           (unsigned)inst->wUsage);
    print_guid(&inst->guidFFDriver);
    printf(") caps=0x%08lX FFB=%s\n", (unsigned long)caps_flags, is_ffb ? "yes" : "no");
  } else {
    printf("found[idx=%lu]: ", (unsigned long)idx);
    print_tstr(inst->tszProductName);
    printf(" (VID/PID unknown, hr=0x%08lX) caps=0x%08lX FFB=%s\n",
           (unsigned long)hr_vidpid,
           (unsigned long)caps_flags,
           is_ffb ? "yes" : "no");
  }

  if (ctx->opts.list_only) {
    COM_CALL0(dev, Release);
    return DIENUM_CONTINUE;
  }

  if ((ctx->opts.dump_hid || (SUCCEEDED(hr_vidpid) && vid == 0xCAFE && pid == 0x4020)) && (ctx->opts.any_device || is_target)) {
    DIPROPGUIDANDPATH gp;
    HRESULT hr_gp = get_guidandpath(dev, &gp);
    if (SUCCEEDED(hr_gp)) {
      dump_hid_caps_from_path(gp.wszPath);
    } else {
      printf("GetProperty(DIPROP_GUIDANDPATH) failed: 0x%08lX\n", (unsigned long)hr_gp);
    }
  }

  if (is_target) {
    DWORD score = 0;
    if (ctx->opts.index_set) {
      score += 10000;
    }
    if (ctx->opts.name_set && name_match) {
      score += 8000;
    }
    if (ctx->opts.vid_set && SUCCEEDED(hr_vidpid) && vid == ctx->opts.vid) {
      score += 2000;
    }
    if (ctx->opts.pid_set && SUCCEEDED(hr_vidpid) && pid == ctx->opts.pid) {
      score += 2000;
    }
    if (is_ffb) {
      score += 100;
    }
    if (inst->wUsagePage == 0x0001 && (inst->wUsage == 0x0004 || inst->wUsage == 0x0005)) {
      score += 10; // generic desktop joystick/gamepad
    }

    printf("  -> target match: caps_hr=0x%08lX flags=0x%08lX score=%lu\n",
           (unsigned long)hr_caps,
           (unsigned long)caps_flags,
           (unsigned long)score);

    if (score >= ctx->best_score) {
      if (ctx->dev) {
        COM_CALL0(ctx->dev, Release);
      }
      ctx->dev = dev;
      ctx->best_score = score;
      ctx->best_ffdriver = inst->guidFFDriver;
      ctx->best_index = idx;
      printf("  -> selected as current best\n");
      return DIENUM_CONTINUE;
    }
  }

  COM_CALL0(dev, Release);
  return DIENUM_CONTINUE;
}

typedef struct {
  DWORD axes[2];
  LONG dirs[2];
  DWORD count;
} axes_ctx_t;

static BOOL CALLBACK enum_obj_cb(const DIDEVICEOBJECTINSTANCE *obj, VOID *user) {
  axes_ctx_t *a = (axes_ctx_t *)user;

  if (obj->dwType & DIDFT_AXIS) {
    printf("axis: ");
    print_tstr(obj->tszName);
    printf(" ofs=%3lu flags=0x%08lX%s\n",
           (unsigned long)obj->dwOfs,
           (unsigned long)obj->dwFlags,
           (obj->dwFlags & DIDOI_FFACTUATOR) ? " FFACTUATOR" : "");
  }

  // Prefer force feedback actuators if flagged.
  if (!(obj->dwType & DIDFT_AXIS)) {
    return DIENUM_CONTINUE;
  }

  if ((obj->dwFlags & DIDOI_FFACTUATOR) == 0) {
    return DIENUM_CONTINUE;
  }

  if (a->count < 2) {
    a->axes[a->count] = obj->dwOfs;
    a->dirs[a->count] = 0; // cartesian direction component
    a->count++;
  }

  return DIENUM_CONTINUE;
}

static BOOL CALLBACK enum_effects_cb(const DIEFFECTINFO *info, VOID *user) {
  DWORD *count = (DWORD *)user;
  if (count) {
    (*count)++;
  }
  printf("effect: ");
  print_tstr(info->tszName);
  printf(" guid={%08lX-%04X-%04X-....} type=0x%08lX\n",
         (unsigned long)info->guid.Data1,
         (unsigned)info->guid.Data2,
         (unsigned)info->guid.Data3,
         (unsigned long)info->dwEffType);
  return DIENUM_CONTINUE;
}

int main(int argc, char **argv) {
  // Ensure we get useful crash info (e.g. pid.dll faults) instead of a silent 0xC0000005.
  SetUnhandledExceptionFilter(unhandled_exception_filter);
  setvbuf(stdout, NULL, _IONBF, 0);

  HRESULT hr = CoInitialize(NULL);
  if (FAILED(hr)) {
    printf("CoInitialize failed: 0x%08lX\n", (unsigned long)hr);
    return 1;
  }

  ctx_t ctx;
  ZeroMemory(&ctx, sizeof(ctx));
  ctx.opts.seconds = 3;
  ctx.opts.effect = 0; // constant

  int has_selection = 0;
  for (int i = 1; i < argc; i++) {
    const char *a = argv[i];
    if (!a) {
      continue;
    }

    if (!strcmp(a, "--help") || !strcmp(a, "-h") || !strcmp(a, "/?")) {
      print_usage(argv[0]);
      CoUninitialize();
      return 0;
    }
    if (!strcmp(a, "--list")) {
      ctx.opts.list_only = 1;
      continue;
    }
    if (!strcmp(a, "--dump-hid")) {
      ctx.opts.dump_hid = 1;
      continue;
    }

    if (!strcmp(a, "--effect")) {
      if (i + 1 >= argc) {
        printf("missing value for --effect\n");
        print_usage(argv[0]);
        CoUninitialize();
        return 2;
      }
      int kind = 0;
      if (!parse_effect_kind(argv[++i], &kind)) {
        printf("invalid --effect value: %s\n", argv[i]);
        print_usage(argv[0]);
        CoUninitialize();
        return 2;
      }
      ctx.opts.effect_set = 1;
      ctx.opts.effect = kind;
      continue;
    }
    if (!strcmp(a, "--spring")) {
      ctx.opts.effect_set = 1;
      ctx.opts.effect = 1;
      continue;
    }
    if (!strcmp(a, "--damper")) {
      ctx.opts.effect_set = 1;
      ctx.opts.effect = 2;
      continue;
    }
    if (!strcmp(a, "--constant")) {
      ctx.opts.effect_set = 1;
      ctx.opts.effect = 0;
      continue;
    }
    if (!strcmp(a, "--all-effects")) {
      ctx.opts.effect_set = 1;
      ctx.opts.effect = 3;
      continue;
    }
    if (!strcmp(a, "--seconds")) {
      if (i + 1 >= argc) {
        printf("missing value for --seconds\n");
        print_usage(argv[0]);
        CoUninitialize();
        return 2;
      }
      DWORD v = 0;
      if (!parse_u32(argv[++i], &v) || v == 0) {
        printf("invalid --seconds value: %s\n", argv[i]);
        CoUninitialize();
        return 2;
      }
      ctx.opts.seconds = v;
      continue;
    }
    if (!strcmp(a, "--update-ms")) {
      if (i + 1 >= argc) {
        printf("missing value for --update-ms\n");
        print_usage(argv[0]);
        CoUninitialize();
        return 2;
      }
      DWORD v = 0;
      if (!parse_u32(argv[++i], &v)) {
        printf("invalid --update-ms value: %s\n", argv[i]);
        CoUninitialize();
        return 2;
      }
      ctx.opts.update_ms = v;
      continue;
    }

    if (!strcmp(a, "--any")) {
      has_selection = 1;
      ctx.opts.any_device = 1;
      ctx.opts.index_set = 0;
      ctx.opts.name_set = 0;
      ctx.opts.vid_set = 0;
      ctx.opts.pid_set = 0;
      continue;
    }

    if (!strcmp(a, "--index")) {
      if (i + 1 >= argc) {
        printf("missing value for --index\n");
        print_usage(argv[0]);
        CoUninitialize();
        return 2;
      }
      DWORD v = 0;
      if (!parse_u32(argv[++i], &v)) {
        printf("invalid --index value: %s\n", argv[i]);
        CoUninitialize();
        return 2;
      }
      has_selection = 1;
      ctx.opts.index_set = 1;
      ctx.opts.index = v;
      ctx.opts.any_device = 0;
      ctx.opts.name_set = 0;
      ctx.opts.vid_set = 0;
      ctx.opts.pid_set = 0;
      continue;
    }

    if (!strcmp(a, "--name")) {
      if (i + 1 >= argc) {
        printf("missing value for --name\n");
        print_usage(argv[0]);
        CoUninitialize();
        return 2;
      }
      has_selection = 1;
      ctx.opts.name_set = 1;
      ctx.opts.name_substr = argv[++i];
      ctx.opts.any_device = 0;
      ctx.opts.index_set = 0;
      ctx.opts.vid_set = 0;
      ctx.opts.pid_set = 0;
      continue;
    }

    if (!strcmp(a, "--vid")) {
      if (i + 1 >= argc) {
        printf("missing value for --vid\n");
        print_usage(argv[0]);
        CoUninitialize();
        return 2;
      }
      WORD v = 0;
      if (!parse_word_hex(argv[++i], &v)) {
        printf("invalid --vid value: %s\n", argv[i]);
        CoUninitialize();
        return 2;
      }
      has_selection = 1;
      ctx.opts.vid_set = 1;
      ctx.opts.vid = v;
      ctx.opts.any_device = 0;
      ctx.opts.index_set = 0;
      ctx.opts.name_set = 0;
      continue;
    }

    if (!strcmp(a, "--pid")) {
      if (i + 1 >= argc) {
        printf("missing value for --pid\n");
        print_usage(argv[0]);
        CoUninitialize();
        return 2;
      }
      WORD v = 0;
      if (!parse_word_hex(argv[++i], &v)) {
        printf("invalid --pid value: %s\n", argv[i]);
        CoUninitialize();
        return 2;
      }
      has_selection = 1;
      ctx.opts.pid_set = 1;
      ctx.opts.pid = v;
      ctx.opts.any_device = 0;
      ctx.opts.index_set = 0;
      ctx.opts.name_set = 0;
      continue;
    }

    printf("unknown arg: %s\n", a);
    print_usage(argv[0]);
    CoUninitialize();
    return 2;
  }

  if (!has_selection) {
    ctx.opts.vid_set = 1;
    ctx.opts.pid_set = 1;
    ctx.opts.vid = 0xCAFE;
    ctx.opts.pid = 0x4020;
  }

  printf("build: ptr_size=%u-bit built=%s %s\n",
         (unsigned)(8u * (unsigned)sizeof(void *)),
         __DATE__,
         __TIME__);
  // NOTE: Effect GUIDs (e.g. GUID_ConstantForce) are *not* COM classes in the
  // general case. Probing them via CoCreateInstance() is misleading because
  // 0x80040154 is also used by DirectInput as DIERR_DEVICENOTREG.

  hr = DirectInput8Create(GetModuleHandle(NULL), DIRECTINPUT_VERSION, &IID_IDirectInput8, (VOID **)&ctx.di, NULL);
  if (FAILED(hr) || !ctx.di) {
    printf("DirectInput8Create failed: 0x%08lX\n", (unsigned long)hr);
    CoUninitialize();
    return 1;
  }

  hr = COM_CALL(ctx.di, EnumDevices, DI8DEVCLASS_ALL, enum_dev_cb, &ctx, DIEDFL_ATTACHEDONLY);
  if (ctx.opts.list_only) {
    if (FAILED(hr)) {
      printf("EnumDevices failed: 0x%08lX\n", (unsigned long)hr);
    }
    COM_CALL0(ctx.di, Release);
    CoUninitialize();
    return FAILED(hr) ? 2 : 0;
  }
  if (FAILED(hr) || !ctx.dev) {
    printf("target device not found (hr=0x%08lX)\n", (unsigned long)hr);
    COM_CALL0(ctx.di, Release);
    CoUninitialize();
    return 2;
  }
  printf("-> final selected device (best_score=%lu)\n", (unsigned long)ctx.best_score);
  printf("selected index=%lu\n", (unsigned long)ctx.best_index);
  printf("selected guidFFDriver=");
  print_guid(&ctx.best_ffdriver);
  printf("\n");
  if (ctx.best_ffdriver.Data1 != 0) {
    com_probe_clsid("guidFFDriver", &ctx.best_ffdriver);
  }

  // Needed for Acquire/CreateEffect in many cases.
  hr = COM_CALL(ctx.dev, SetDataFormat, &c_dfDIJoystick2);
  if (FAILED(hr)) {
    printf("SetDataFormat failed: 0x%08lX\n", (unsigned long)hr);
  }

  WORD sel_vid = 0, sel_pid = 0;
  HRESULT hr_sel_vidpid = get_vidpid(ctx.dev, &sel_vid, &sel_pid);
  if (SUCCEEDED(hr_sel_vidpid)) {
    printf("selected VID=%04X PID=%04X\n", (unsigned)sel_vid, (unsigned)sel_pid);
  }
  int is_probe = SUCCEEDED(hr_sel_vidpid) && (sel_vid == 0xCAFE && sel_pid == 0x4020);
  if (ctx.opts.dump_hid || is_probe) {
    DIPROPGUIDANDPATH gp;
    hr = get_guidandpath(ctx.dev, &gp);
    if (SUCCEEDED(hr)) {
      dump_hid_caps_from_path(gp.wszPath);
    } else {
      printf("GetProperty(DIPROP_GUIDANDPATH) failed: 0x%08lX\n", (unsigned long)hr);
    }
  }

  HWND hwnd = create_hidden_window();
  if (!hwnd) {
    printf("create_hidden_window failed: GetLastError=%lu\n", (unsigned long)GetLastError());
    COM_CALL0(ctx.dev, Release);
    COM_CALL0(ctx.di, Release);
    CoUninitialize();
    return 3;
  }

  DWORD hwnd_pid = 0;
  GetWindowThreadProcessId(hwnd, &hwnd_pid);
  printf("hwnd=0x%p IsWindow=%d hwnd_pid=%lu self_pid=%lu\n",
         (void *)hwnd,
         IsWindow(hwnd) ? 1 : 0,
         (unsigned long)hwnd_pid,
         (unsigned long)GetCurrentProcessId());

  hr = COM_CALL(ctx.dev, SetCooperativeLevel, hwnd, DISCL_EXCLUSIVE | DISCL_BACKGROUND);
  if (FAILED(hr)) {
    printf("SetCooperativeLevel(exclusive) failed: 0x%08lX\n", (unsigned long)hr);
    hr = COM_CALL(ctx.dev, SetCooperativeLevel, hwnd, DISCL_NONEXCLUSIVE | DISCL_BACKGROUND);
    if (FAILED(hr)) {
      printf("SetCooperativeLevel(nonexclusive) failed: 0x%08lX\n", (unsigned long)hr);
    }
  }

  DIDEVCAPS caps;
  ZeroMemory(&caps, sizeof(caps));
  caps.dwSize = sizeof(caps);
  hr = COM_CALL(ctx.dev, GetCapabilities, &caps);
  if (FAILED(hr)) {
    printf("GetCapabilities failed: 0x%08lX\n", (unsigned long)hr);
  } else {
    printf("caps.dwFlags=0x%08lX (FORCEFEEDBACK=%s)\n",
           (unsigned long)caps.dwFlags,
           (caps.dwFlags & DIDC_FORCEFEEDBACK) ? "yes" : "no");
    printf("caps: axes=%lu buttons=%lu povs=%lu ffSamplePeriod=%lu ffMinTimeRes=%lu\n",
           (unsigned long)caps.dwAxes,
           (unsigned long)caps.dwButtons,
           (unsigned long)caps.dwPOVs,
           (unsigned long)caps.dwFFSamplePeriod,
           (unsigned long)caps.dwFFMinTimeResolution);
  }

  probe_effect_info(ctx.dev, "ConstantForce", &GUID_ConstantForce);
  probe_effect_info(ctx.dev, "Spring", &GUID_Spring);
  probe_effect_info(ctx.dev, "Damper", &GUID_Damper);

  // Try to acquire and send actuator-on/reset.
  hr = COM_CALL0(ctx.dev, Acquire);
  if (FAILED(hr)) {
    printf("Acquire failed: 0x%08lX\n", (unsigned long)hr);
  }

  hr = COM_CALL(ctx.dev, SendForceFeedbackCommand, DISFFC_RESET);
  printf("SendForceFeedbackCommand(RESET) hr=0x%08lX\n", (unsigned long)hr);

  hr = COM_CALL(ctx.dev, SendForceFeedbackCommand, DISFFC_SETACTUATORSON);
  printf("SendForceFeedbackCommand(ACTUATORS_ON) hr=0x%08lX\n", (unsigned long)hr);

  DWORD ff_state = 0;
  hr = COM_CALL(ctx.dev, GetForceFeedbackState, &ff_state);
  if (FAILED(hr)) {
    printf("GetForceFeedbackState failed: 0x%08lX\n", (unsigned long)hr);
  } else {
    printf("GetForceFeedbackState=0x%08lX\n", (unsigned long)ff_state);
  }

  printf("enumerating effects...\n");
  DWORD eff_count = 0;
  hr = COM_CALL(ctx.dev, EnumEffects, enum_effects_cb, &eff_count, DIEFT_ALL);
  if (FAILED(hr)) {
    printf("EnumEffects failed: 0x%08lX\n", (unsigned long)hr);
  }
  printf("effects_count=%lu\n", (unsigned long)eff_count);

  // Choose first FFB actuator axis (fallback to X offset).
  axes_ctx_t ax;
  ZeroMemory(&ax, sizeof(ax));
  ax.axes[0] = DIJOFS_X;
  ax.dirs[0] = 0;
  ax.count = 0;
  hr = COM_CALL(ctx.dev, EnumObjects, enum_obj_cb, &ax, DIDFT_AXIS);
  if (FAILED(hr)) {
    printf("EnumObjects failed: 0x%08lX\n", (unsigned long)hr);
  }

  DWORD axis = (ax.count >= 1) ? ax.axes[0] : DIJOFS_X;
  LONG dir = 0;

  DWORD seconds = ctx.opts.seconds;

  if (ctx.opts.effect == 0 || ctx.opts.effect == 3) {
    DICONSTANTFORCE cf;
    ZeroMemory(&cf, sizeof(cf));
    cf.lMagnitude = DI_FFNOMINALMAX / 2; // 50%

    DIEFFECT eff;
    ZeroMemory(&eff, sizeof(eff));
    eff.dwSize = sizeof(eff);
    eff.dwFlags = DIEFF_CARTESIAN | DIEFF_OBJECTOFFSETS;
    eff.dwDuration = seconds * DI_SECONDS;
    eff.dwGain = DI_FFNOMINALMAX;
    eff.dwTriggerButton = DIEB_NOTRIGGER;
    eff.cAxes = 1;
    eff.rgdwAxes = &axis;
    eff.rglDirection = &dir;
    eff.cbTypeSpecificParams = sizeof(cf);
    eff.lpvTypeSpecificParams = &cf;

    IDirectInputEffect *fx = NULL;
    hr = COM_CALL(ctx.dev, CreateEffect, &GUID_ConstantForce, &eff, &fx, NULL);
    if (FAILED(hr) || !fx) {
      printf("CreateEffect(ConstantForce) failed: 0x%08lX\n", (unsigned long)hr);
    } else {
      printf("starting ConstantForce for %lu seconds...\n", (unsigned long)seconds);
      COM_CALL(fx, Start, 1, 0);
      Sleep(seconds * 1000 + 200);
      COM_CALL0(fx, Stop);
      COM_CALL0(fx, Release);
      printf("done.\n");
    }
  }

  if (ctx.opts.effect == 1 || ctx.opts.effect == 2 || ctx.opts.effect == 3) {
    int kinds[2];
    DWORD kind_count = 0;
    if (ctx.opts.effect == 3) {
      kinds[0] = 1; // spring
      kinds[1] = 2; // damper
      kind_count = 2;
    } else {
      kinds[0] = ctx.opts.effect;
      kind_count = 1;
    }

    for (DWORD k = 0; k < kind_count; k++) {
      const char *name = (kinds[k] == 2) ? "Damper" : "Spring";
      const GUID *guid = (kinds[k] == 2) ? &GUID_Damper : &GUID_Spring;

      DWORD c_axes = (ax.count >= 1) ? ax.count : 1;
      if (c_axes > 2) {
        c_axes = 2;
      }
      DWORD axes[2] = {DIJOFS_X, DIJOFS_Y};
      LONG dirs[2] = {0, 0};
      if (ax.count >= 1) {
        axes[0] = ax.axes[0];
        dirs[0] = ax.dirs[0];
        if (c_axes >= 2) {
          axes[1] = ax.axes[1];
          dirs[1] = ax.dirs[1];
        }
      }

      DICONDITION cond[2];
      ZeroMemory(&cond, sizeof(cond));
      for (DWORD i = 0; i < c_axes; i++) {
        cond[i].lOffset = 0;
        cond[i].lPositiveCoefficient = 2000;
        cond[i].lNegativeCoefficient = 2000;
        cond[i].dwPositiveSaturation = 10000;
        cond[i].dwNegativeSaturation = 10000;
        cond[i].lDeadBand = 0;
      }

      DIEFFECT eff;
      ZeroMemory(&eff, sizeof(eff));
      eff.dwSize = sizeof(eff);
      eff.dwFlags = DIEFF_CARTESIAN | DIEFF_OBJECTOFFSETS;
      eff.dwDuration = INFINITE;
      eff.dwGain = DI_FFNOMINALMAX;
      eff.dwTriggerButton = DIEB_NOTRIGGER;
      eff.cAxes = c_axes;
      eff.rgdwAxes = axes;
      eff.rglDirection = dirs;
      eff.cbTypeSpecificParams = sizeof(DICONDITION) * c_axes;
      eff.lpvTypeSpecificParams = cond;

      IDirectInputEffect *fx = NULL;
      hr = COM_CALL(ctx.dev, CreateEffect, guid, &eff, &fx, NULL);
      if (FAILED(hr) || !fx) {
        printf("CreateEffect(%s) failed: 0x%08lX\n", name, (unsigned long)hr);
        continue;
      }

      printf("starting %s for %lu seconds...\n", name, (unsigned long)seconds);
      COM_CALL(fx, Start, 1, 0);

      DWORD remaining_ms = seconds * 1000;
      if (ctx.opts.update_ms > 0) {
        DWORD step_ms = ctx.opts.update_ms;
        if (step_ms < 1) {
          step_ms = 1;
        }
        DWORD iter = 0;
        while (remaining_ms > 0) {
          DWORD chunk = (remaining_ms > step_ms) ? step_ms : remaining_ms;
          Sleep(chunk);
          remaining_ms -= chunk;

          // Toggle coefficients to provoke SetCondition traffic.
          LONG kk = (iter & 1) ? 300 : 2000;
          for (DWORD i = 0; i < c_axes; i++) {
            cond[i].lPositiveCoefficient = kk;
            cond[i].lNegativeCoefficient = kk;
          }
          HRESULT hr2 = COM_CALL(fx, SetParameters, &eff, DIEP_TYPESPECIFICPARAMS);
          if (FAILED(hr2)) {
            printf("SetParameters(%s) failed: 0x%08lX\n", name, (unsigned long)hr2);
            break;
          }
          iter++;
        }
      } else {
        Sleep(remaining_ms + 200);
      }

      COM_CALL0(fx, Stop);
      COM_CALL0(fx, Release);
      printf("done.\n");
    }
  }

  hr = COM_CALL(ctx.dev, SendForceFeedbackCommand, DISFFC_SETACTUATORSOFF);
  printf("SendForceFeedbackCommand(ACTUATORS_OFF) hr=0x%08lX\n", (unsigned long)hr);

  COM_CALL0(ctx.dev, Unacquire);
  COM_CALL0(ctx.dev, Release);
  COM_CALL0(ctx.di, Release);
  CoUninitialize();
  return 0;
}
