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

void Hit(uint32_t index, uint32_t r3, uint32_t r4, uint32_t r5, uint32_t r6, uint32_t r7, uint32_t r8, uint32_t lr) {
  if (index >= kCount) return;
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
