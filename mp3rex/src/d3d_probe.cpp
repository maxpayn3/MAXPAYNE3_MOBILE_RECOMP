// MAX PAYNE 3 MOBILE (CATONIX) - native renderer Stage 1: graphics call probe.
//
// Counts every call to the ~1,900 guest functions of the game's Direct3D runtime region (d3d_probe_list.inc) and,
// every 5 seconds, writes per-frame call counts, a sample of each function's arguments and its main callers to
// Download/MP3Mobile/logs/d3d_probe.csv, plus a top-40 summary to the log. Frames are counted at the present
// function 0x83037BB0 (the one that calls VdSwap). The numbers identify the draw / state / resolve / clear functions
// for the native renderer (docs/native/STAGE0_D3D_MAP.md).
//
// Guest threads only do relaxed atomic adds and a few plain stores (a race just mixes two samples, harmless here); a
// separate host thread writes the report. MP3_D3D_PROBE=0 turns it off.
//
// Stage 2 (frame capture): every MP3_CAPTURE_EVERY_S seconds (default 30, at most 8 times) the reporter arms a
// capture; the next Swap starts it and the one after ends it. Every call into the runtime from outside it (the API
// calls RAGE makes) in that frame is written in order to Download/MP3Mobile/logs/d3d_frame_<n>.csv, with its
// arguments, caller, thread and, for the two draw functions, the device's register shadow (RB_* at dev+10368,
// depth / stencil controls at dev+10548). The same moment arms the GPU emulator's own frame log ("DIAG FD" / "DIAG FR"
// lines in the runtime log, rex_mp3_request_framelog in the SDK patch) so both views of a frame can be compared.
#include "d3d_probe.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <thread>
#include <vector>

#include <dlfcn.h>
#include <mutex>
#include <string>
#include <sys/uio.h>
#include <unistd.h>
#include <sys/syscall.h>

namespace mp3::d3d_probe {
namespace {

constexpr uint32_t kAddresses[] = {
#define MP3_PROBE(name, address, index) address,
#include "d3d_probe_list.inc"
#undef MP3_PROBE
};
constexpr uint32_t kCount = sizeof(kAddresses) / sizeof(kAddresses[0]);
constexpr uint32_t kSwapAddress = 0x83037BB0u;
constexpr int kCallers = 4;

struct Slot {
  std::atomic<uint64_t> calls{0};
  // Last arguments seen (plain stores from guest threads: a sample, not a record).
  volatile uint32_t args[6] = {};
  // Up to 4 distinct callers (guest return addresses) with their counts.
  std::atomic<uint32_t> caller[kCallers] = {};
  std::atomic<uint64_t> caller_calls[kCallers] = {};
  std::atomic<uint64_t> other_callers{0};
};

Slot g_slots[kCount];

// --- Stage 2: frame capture ----------------------------------------------------------------------------------------
constexpr uint32_t kRegionLo = 0x82FD0000u, kRegionHi = 0x8304C000u;
constexpr uint32_t kDrawIndexed = 0x8302A120u, kDraw = 0x83029848u;
constexpr uint32_t kMaxEvents = 250000;
struct Event {
  uint32_t address, r[6], lr, tid;
  uint32_t shadow[16];  // draws only: dev+10368 [0..7] (regs 0x2000..), dev+10548 [8..15] (regs 0x2200..)
  bool has_shadow;
};
std::vector<Event> g_events;
std::atomic<uint32_t> g_event_count{0};
std::atomic<int> g_capture{0};  // 0 idle, 1 armed, 2 recording, 3 writing
std::atomic<int> g_capture_number{0};
uint64_t g_capture_frame = 0;

uint32_t LoadBE32(const uint8_t* base, uint32_t address) {
  uint32_t v;
  std::memcpy(&v, base + address, 4);
  return __builtin_bswap32(v);
}

// --- Stage 3a: the HUD's inputs, read from the game's own objects --------------------------------------------------
// During a capture frame: every shader object bound (83031690 / 83031898 r4) and texture object bound (83036A00 r5)
// is dumped once (its first dwords, and 64 bytes behind each pointer-like dword, to find the microcode / texture
// header layout by comparing with the emulator's shader dumps), and every DrawVertices (83029848: prim, count,
// stride) is dumped with its inline vertices (83029838) and the device's fetch-constant shadow (dev+0x480, 32 x 6
// dwords). Reads go through process_vm_readv, so an address that is not mapped returns an error instead of crashing.
constexpr uint32_t kSetVertexShader = 0x83031690u, kSetPixelShader = 0x83031898u, kSetTexture = 0x83036A00u,
                   kEndVertices = 0x83029838u, kShaderUpload = 0x8303CA38u;
std::mutex g_obj_mutex;
std::string g_obj_text;
std::vector<uint32_t> g_obj_seen;
uint32_t g_pending_prim = 0, g_pending_count = 0, g_pending_stride = 0, g_vertex_draws = 0;

bool SafeRead(const uint8_t* base, uint32_t address, void* out, size_t size) {
  if (!base || address < 0x1000u) return false;
  iovec local{out, size};
  iovec remote{const_cast<uint8_t*>(base) + address, size};
  return process_vm_readv(getpid(), &local, 1, &remote, 1, 0) == ssize_t(size);
}

void AppendDwords(std::string& t, const uint8_t* base, uint32_t address, uint32_t dwords) {
  std::vector<uint32_t> v(dwords);
  if (!SafeRead(base, address, v.data(), dwords * 4)) { t += " (unreadable)\n"; return; }
  for (uint32_t i = 0; i < dwords; ++i) {
    char b[24];
    std::snprintf(b, sizeof(b), "%s%08X", (i % 8) ? " " : (i ? "\n    " : "    "), __builtin_bswap32(v[i]));
    t += b;
  }
  t += "\n";
}

bool LooksLikePointer(uint32_t v) {
  return (v >= 0x00010000u && v < 0x20000000u) || (v >= 0x40000000u && v < 0x60000000u) ||
         (v >= 0x70000000u && v < 0x80000000u) || (v >= 0xA0000000u && v < 0xC0000000u);
}

void DumpObject(const char* kind, uint32_t object, const uint8_t* base) {
  if (!object) return;
  for (uint32_t o : g_obj_seen) if (o == object) return;
  g_obj_seen.push_back(object);
  char h[96];
  std::snprintf(h, sizeof(h), "%s %08X:\n", kind, object);
  g_obj_text += h;
  std::vector<uint32_t> v(32);
  if (!SafeRead(base, object, v.data(), 128)) { g_obj_text += "    (unreadable)\n"; return; }
  AppendDwords(g_obj_text, base, object, 32);
  for (int i = 0; i < 32; ++i) {
    const uint32_t d = __builtin_bswap32(v[i]);
    if (!LooksLikePointer(d)) continue;
    std::snprintf(h, sizeof(h), "  +0x%02X -> %08X:\n", i * 4, d);
    g_obj_text += h;
    AppendDwords(g_obj_text, base, d, 16);
    // Physical addresses (microcode, texture data) are seen through the 0xA0000000 view; flag bits in the top
    // nibble of some fields are dropped first.
    // Physical memory is seen through three views (0xA0000000 64 KB pages, 0xC0000000 16 MB pages, 0xE0000000 4 KB
    // pages); which one the runtime allocated microcode in is not known, so all three are read.
    const uint32_t phys = d & 0x1FFFFFFFu;
    if (phys >= 0x1000u) {
      for (uint32_t view : {0xA0000000u, 0xC0000000u, 0xE0000000u}) {
        std::snprintf(h, sizeof(h), "  +0x%02X phys %08X via %08X:\n", i * 4, phys, view | phys);
        g_obj_text += h;
        AppendDwords(g_obj_text, base, view | phys, 8);
      }
    }
  }
}

void WriteObjects(int number) {
  std::lock_guard<std::mutex> lock(g_obj_mutex);
  char path[256];
  std::snprintf(path, sizeof(path), "/storage/emulated/0/Download/MP3Mobile/logs/d3d_objects_%d.txt", number);
  if (FILE* f = std::fopen(path, "w")) {
    std::fputs(g_obj_text.c_str(), f);
    std::fclose(f);
  }
  g_obj_text.clear();
  g_obj_seen.clear();
  g_vertex_draws = 0;
}

void RequestGpuFrameLog() {
  static void (*fn)() = [] {
    void* h = dlopen("librexgpu.so", RTLD_NOW | RTLD_NOLOAD);
    void* f = h ? dlsym(h, "rex_mp3_request_framelog") : nullptr;
    if (!f) f = dlsym(RTLD_DEFAULT, "rex_mp3_request_framelog");
    std::printf("MP3Mobile: [d3d-capture] GPU frame log hook %s\n", f ? "found" : "NOT found");
    return reinterpret_cast<void (*)()>(f);
  }();
  if (fn) fn();
}

void WriteCapture(const std::vector<Event>& events, int number, uint32_t count) {
  char path[256];
  std::snprintf(path, sizeof(path), "/storage/emulated/0/Download/MP3Mobile/logs/d3d_frame_%d.csv", number);
  FILE* f = std::fopen(path, "w");
  if (!f) return;
  std::fprintf(f, "# frame %llu, %u calls into the D3D runtime from outside it (MP3 native renderer Stage 2)\n",
               (unsigned long long)g_capture_frame, count);
  std::fprintf(f, "seq,tid,address,caller,r3,r4,r5,r6,r7,r8,shadow_2000_2007,shadow_2200_2207\n");
  for (uint32_t i = 0; i < count && i < kMaxEvents; ++i) {
    const Event& e = events[i];
    std::fprintf(f, "%u,%u,%08X,%08X,%08X,%08X,%08X,%08X,%08X,%08X,", i, e.tid, e.address, e.lr, e.r[0], e.r[1],
                 e.r[2], e.r[3], e.r[4], e.r[5]);
    if (e.has_shadow) {
      for (int k = 0; k < 8; ++k) std::fprintf(f, "%08X%s", e.shadow[k], k < 7 ? " " : ",");
      for (int k = 8; k < 16; ++k) std::fprintf(f, "%08X%s", e.shadow[k], k < 15 ? " " : "");
    } else {
      std::fprintf(f, ",");
    }
    std::fprintf(f, "\n");
  }
  std::fclose(f);
  std::printf("MP3Mobile: [d3d-capture] frame %llu: %u calls -> %s\n", (unsigned long long)g_capture_frame, count, path);
}

uint32_t g_swap_index = UINT32_MAX;
std::atomic<bool> g_started{false};

bool ProbeEnabled() {
  const char* v = std::getenv("MP3_D3D_PROBE");
  return !(v && v[0] == '0');
}

void Reporter() {
  const char* dir = "/storage/emulated/0/Download/MP3Mobile/logs";
  char path[256];
  std::snprintf(path, sizeof(path), "%s/d3d_probe.csv", dir);
  FILE* csv = std::fopen(path, "w");
  if (csv) {
    std::fprintf(csv, "window,seconds,frames,address,calls,calls_per_frame,r3,r4,r5,r6,r7,r8,caller1,caller1_calls,"
                      "caller2,caller2_calls,caller3,caller3_calls,caller4,caller4_calls,other_callers\n");
    std::fflush(csv);
  }
  std::printf("MP3Mobile: [d3d-probe] %u functions probed, frames counted at 0x%08X, report every 5 s -> %s\n",
              kCount, kSwapAddress, csv ? path : "(csv not writable, log only)");
  // Test settings in effect (so a log shows which configuration it is from).
  const char* tu = std::getenv("TU_DEBUG");
  const char* pp = std::getenv("REX_MP3_PRIVATE_PASSES");
  const char* sr = std::getenv("REX_MP3_SHADING_RATE");
  const char* ss = std::getenv("REX_MP3_SHADING_SCOPE");
  std::printf("MP3Mobile: [settings] TU_DEBUG=%s REX_MP3_PRIVATE_PASSES=%s REX_VK_DRIVER=%s shading=%s/%s\n",
              tu ? tu : "(unset)", pp ? pp : "(unset)",
              std::getenv("REX_VK_DRIVER") ? std::getenv("REX_VK_DRIVER") : "(phone)", sr ? sr : "off", ss ? ss : "-");
  std::vector<uint64_t> last_calls(kCount, 0), last_caller_calls(size_t(kCount) * kCallers, 0), last_other(kCount, 0);
  uint64_t last_frames = 0;
  auto last_time = std::chrono::steady_clock::now();
  for (uint32_t window = 1;; ++window) {
    std::this_thread::sleep_for(std::chrono::seconds(5));
    {
      static const int every = [] {
        const char* v = std::getenv("MP3_CAPTURE_EVERY_S");
        return v ? std::atoi(v) : 30;
      }();
      if (every > 0 && (window * 5) % every == 0 && g_capture_number.load() < 8 && g_capture.load() == 0) {
        g_capture.store(1);
      }
    }
    const auto now = std::chrono::steady_clock::now();
    const double seconds = std::chrono::duration<double>(now - last_time).count();
    last_time = now;
    const uint64_t frames_total = g_swap_index < kCount ? g_slots[g_swap_index].calls.load(std::memory_order_relaxed) : 0;
    const uint64_t frames = frames_total - last_frames;
    last_frames = frames_total;
    struct Row { uint32_t i; uint64_t calls; };
    std::vector<Row> rows;
    for (uint32_t i = 0; i < kCount; ++i) {
      const uint64_t c = g_slots[i].calls.load(std::memory_order_relaxed);
      const uint64_t d = c - last_calls[i];
      last_calls[i] = c;
      if (d) rows.push_back({i, d});
    }
    std::sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) { return a.calls > b.calls; });
    const double per = frames ? 1.0 / double(frames) : 0.0;
    std::printf("MP3Mobile: [d3d-probe] window %u: %.1f s, %llu frames (%.1f fps), %zu functions called\n", window,
                seconds, (unsigned long long)frames, seconds > 0 ? double(frames) / seconds : 0.0, rows.size());
    int shown = 0;
    for (const Row& r : rows) {
      Slot& s = g_slots[r.i];
      uint64_t cc[kCallers];
      for (int k = 0; k < kCallers; ++k) {
        const uint64_t v = s.caller_calls[k].load(std::memory_order_relaxed);
        cc[k] = v - last_caller_calls[size_t(r.i) * kCallers + k];
        last_caller_calls[size_t(r.i) * kCallers + k] = v;
      }
      const uint64_t oc = s.other_callers.load(std::memory_order_relaxed);
      const uint64_t od = oc - last_other[r.i];
      last_other[r.i] = oc;
      if (csv) {
        std::fprintf(csv, "%u,%.2f,%llu,%08X,%llu,%.2f,%08X,%08X,%08X,%08X,%08X,%08X", window, seconds,
                     (unsigned long long)frames, kAddresses[r.i], (unsigned long long)r.calls, double(r.calls) * per,
                     s.args[0], s.args[1], s.args[2], s.args[3], s.args[4], s.args[5]);
        for (int k = 0; k < kCallers; ++k)
          std::fprintf(csv, ",%08X,%llu", s.caller[k].load(std::memory_order_relaxed), (unsigned long long)cc[k]);
        std::fprintf(csv, ",%llu\n", (unsigned long long)od);
      }
      if (shown < 40) {
        std::printf("MP3Mobile: [d3d-probe]   %08X %9.1f/frame  r3 %08X r4 %08X r5 %08X  from %08X\n",
                    kAddresses[r.i], double(r.calls) * per, s.args[0], s.args[1], s.args[2],
                    s.caller[0].load(std::memory_order_relaxed));
        ++shown;
      }
    }
    if (csv) std::fflush(csv);
  }
}

}  // namespace

bool g_on = ProbeEnabled();

void Hit(uint32_t index, uint32_t r3, uint32_t r4, uint32_t r5, uint32_t r6, uint32_t r7, uint32_t r8, uint32_t lr,
         const uint8_t* base) {
  if (index >= kCount) return;
  const uint32_t address = kAddresses[index];
  // Stage 2 frame capture.
  if (address == kSwapAddress) {
    const int st = g_capture.load(std::memory_order_acquire);
    if (st == 1) {
      if (g_events.empty()) g_events.resize(kMaxEvents);
      g_event_count.store(0, std::memory_order_relaxed);
      g_capture_frame = g_slots[index].calls.load(std::memory_order_relaxed);
      RequestGpuFrameLog();
      g_post_wanted = kShaderUpload;
      g_capture.store(2, std::memory_order_release);
    } else if (st == 2) {
      g_post_wanted = 0;
      g_capture.store(3, std::memory_order_release);
      const uint32_t n = std::min(g_event_count.load(std::memory_order_relaxed), kMaxEvents);
      const int number = g_capture_number.fetch_add(1) + 1;
      std::vector<Event> copy(g_events.begin(), g_events.begin() + n);
      std::thread([copy = std::move(copy), number, n]() {
        WriteCapture(copy, number, n);
        WriteObjects(number);
        g_capture.store(0, std::memory_order_release);
      }).detach();
    }
  } else if (g_capture.load(std::memory_order_relaxed) == 2 &&
             (lr < kRegionLo || lr >= kRegionHi || address == kShaderUpload)) {
    const uint32_t i = g_event_count.fetch_add(1, std::memory_order_relaxed);
    if (i < kMaxEvents) {
      Event& e = g_events[i];
      e.address = address;
      e.r[0] = r3; e.r[1] = r4; e.r[2] = r5; e.r[3] = r6; e.r[4] = r7; e.r[5] = r8;
      e.lr = lr;
      e.tid = uint32_t(syscall(SYS_gettid));
      e.has_shadow = (address == kDrawIndexed || address == kDraw) && base && r3 >= 0x40000000u && r3 < 0x50000000u;
      if (e.has_shadow) {
        for (int k = 0; k < 8; ++k) e.shadow[k] = LoadBE32(base, r3 + 10368 + 4 * k);
        for (int k = 0; k < 8; ++k) e.shadow[8 + k] = LoadBE32(base, r3 + 10548 + 4 * k);
      }
    }
    // Stage 3a dumps.
    if (address == kSetVertexShader || address == kSetPixelShader || address == kSetTexture || address == kDraw ||
        address == kEndVertices || address == kShaderUpload) {
      std::lock_guard<std::mutex> lock(g_obj_mutex);
      if (g_obj_text.size() < 8u * 1024 * 1024) {
        if (address == kSetVertexShader) DumpObject("vertex_shader", r4, base);
        else if (address == kSetPixelShader) DumpObject("pixel_shader", r4, base);
        else if (address == kSetTexture) DumpObject("texture", r5, base);
        // 8303CA38 (runtime-internal, called once per shader change with the command buffer pointer in r4): its
        // r3 / r5 objects are the likely microcode source (the shader objects' own address fields read as zeros).
        else if (address == kShaderUpload) { DumpObject("upload_r3", r3, base); DumpObject("upload_r5", r5, base); }
        else if (address == kDraw) {
          g_pending_prim = r4; g_pending_count = r5; g_pending_stride = r6;
          if (g_vertex_draws < 400 && r3 >= 0x40000000u && r3 < 0x50000000u) {
            char h[160];
            std::snprintf(h, sizeof(h), "draw_vertices #%u seq %u: prim %u count %u stride %u, fetch shadow dev+0x480:\n",
                          g_vertex_draws, i, r4, r5, r6);
            g_obj_text += h;
            AppendDwords(g_obj_text, base, r3 + 0x480, 192);
          }
        } else if (address == kEndVertices && g_vertex_draws < 400) {
          const uint32_t lo = std::min(r4, r7) >= 0x100u ? std::min(r4, r7) - 0x80u : 0;
          char h[160];
          std::snprintf(h, sizeof(h), "end_vertices #%u: r4 %08X r5 %08X r6 %08X r7 %08X r8 %08X, bytes from %08X:\n",
                        g_vertex_draws, r4, r5, r6, r7, r8, lo);
          g_obj_text += h;
          AppendDwords(g_obj_text, base, lo, std::min<uint32_t>(96, 32 + (g_pending_count * g_pending_stride) / 4));
          ++g_vertex_draws;
        }
      }
    }
  }
  if (!g_started.load(std::memory_order_relaxed)) {
    bool expected = false;
    if (g_started.compare_exchange_strong(expected, true)) {
      for (uint32_t i = 0; i < kCount; ++i)
        if (kAddresses[i] == kSwapAddress) g_swap_index = i;
      std::thread(Reporter).detach();
    }
  }
  Slot& s = g_slots[index];
  s.calls.fetch_add(1, std::memory_order_relaxed);
  s.args[0] = r3; s.args[1] = r4; s.args[2] = r5; s.args[3] = r6; s.args[4] = r7; s.args[5] = r8;
  for (int k = 0; k < kCallers; ++k) {
    uint32_t c = s.caller[k].load(std::memory_order_relaxed);
    if (c == lr) { s.caller_calls[k].fetch_add(1, std::memory_order_relaxed); return; }
    if (c == 0) {
      if (s.caller[k].compare_exchange_strong(c, lr, std::memory_order_relaxed) || c == lr) {
        s.caller_calls[k].fetch_add(1, std::memory_order_relaxed);
        return;
      }
    }
  }
  s.other_callers.fetch_add(1, std::memory_order_relaxed);
}

volatile uint32_t g_post_wanted = 0;

// After 0x8303CA38 wrote a shader change into the command buffer at r4: find the PM4 packets it wrote that load
// shader microcode - IM_LOAD (0x25: physical address | type, start << 16 | size in dwords) and IM_LOAD_IMMEDIATE (0x27:
// the microcode inline) - and dump what the GPU will read. This is the GPU's own input, so it settles where the
// microcode lives without guessing object layouts.
void PostHit(uint32_t address, uint32_t r4_in, const uint8_t* base) {
  if (address != kShaderUpload || g_capture.load(std::memory_order_relaxed) != 2) return;
  std::vector<uint32_t> cb(96);
  std::vector<uint32_t> raw(96);
  if (!SafeRead(base, r4_in, raw.data(), raw.size() * 4)) return;
  for (size_t i = 0; i < raw.size(); ++i) cb[i] = __builtin_bswap32(raw[i]);
  std::lock_guard<std::mutex> lock(g_obj_mutex);
  if (g_obj_text.size() > 8u * 1024 * 1024) return;
  static uint32_t logged = 0;
  for (size_t i = 0; i + 2 < cb.size(); ++i) {
    const uint32_t h = cb[i];
    if ((h >> 30) != 3) continue;
    const uint32_t op = (h >> 8) & 0x7F, count = ((h >> 16) & 0x3FFF) + 1;
    if (op != 0x25 && op != 0x27) continue;
    const uint32_t type = cb[i + 1] & 3, start = cb[i + 2] >> 16, size = cb[i + 2] & 0xFFFF;
    char line[200];
    if (op == 0x25) {
      const uint32_t phys = cb[i + 1] & ~3u;
      std::snprintf(line, sizeof(line),
                    "im_load at cb %08X+%zu: type %u (0 vs, 1 ps) phys %08X start %u size %u dwords; first dwords:\n",
                    r4_in, i * 4, type, phys, start, size);
      g_obj_text += line;
      for (uint32_t view : {0x00000000u, 0xA0000000u, 0xC0000000u, 0xE0000000u}) {
        std::snprintf(line, sizeof(line), "  via %08X:\n", view | (phys & 0x1FFFFFFFu));
        g_obj_text += line;
        AppendDwords(g_obj_text, base, view | (phys & 0x1FFFFFFFu), std::min<uint32_t>(size ? size : 16, 16));
      }
      // The whole program once per address (for hashing offline), up to 4,096 dwords.
      if (logged < 300 && size && size <= 4096) {
        ++logged;
        std::snprintf(line, sizeof(line), "  full program via %08X (%u dwords):\n", 0xA0000000u | (phys & 0x1FFFFFFFu), size);
        g_obj_text += line;
        AppendDwords(g_obj_text, base, 0xA0000000u | (phys & 0x1FFFFFFFu), size);
      }
    } else {
      std::snprintf(line, sizeof(line), "im_load_immediate at cb %08X+%zu: type %u start %u size %u dwords (packet %u)\n",
                    r4_in, i * 4, type, start, size, count);
      g_obj_text += line;
      if (logged < 300 && size && size <= 4096) {
        ++logged;
        AppendDwords(g_obj_text, base, r4_in + uint32_t(i * 4) + 12, size);
      }
    }
  }
}

}  // namespace mp3::d3d_probe
