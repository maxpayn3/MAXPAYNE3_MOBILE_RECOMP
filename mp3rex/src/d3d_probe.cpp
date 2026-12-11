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
      g_capture.store(2, std::memory_order_release);
    } else if (st == 2) {
      g_capture.store(3, std::memory_order_release);
      const uint32_t n = std::min(g_event_count.load(std::memory_order_relaxed), kMaxEvents);
      const int number = g_capture_number.fetch_add(1) + 1;
      std::vector<Event> copy(g_events.begin(), g_events.begin() + n);
      std::thread([copy = std::move(copy), number, n]() {
        WriteCapture(copy, number, n);
        g_capture.store(0, std::memory_order_release);
      }).detach();
    }
  } else if (g_capture.load(std::memory_order_relaxed) == 2 && (lr < kRegionLo || lr >= kRegionHi)) {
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

}  // namespace mp3::d3d_probe
