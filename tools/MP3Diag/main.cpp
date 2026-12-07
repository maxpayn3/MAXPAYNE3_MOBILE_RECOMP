// MP3Diag - inspect default.xex code layout and indirect-jump (bctr) patterns
#include <file.h>
#include <disasm.h>
#include <image.h>
#include <fmt/core.h>
#include <map>
#include <vector>
#include <string>
#include <algorithm>

int main(int argc, char** argv)
{
    if (argc < 2) { fmt::println("usage: MP3Diag default.xex"); return 1; }
    const auto file = LoadFile(argv[1]);
    fmt::println("file size: {} bytes", file.size());
    auto image = Image::ParseImage(file.data(), file.size());
    fmt::println("image base: 0x{:X}  size: 0x{:X}  entry: 0x{:X}", image.base, image.size, image.entry_point);
    fmt::println("sections: {}", image.sections.size());
    for (const auto& s : image.sections)
        fmt::println("  {:<10} base 0x{:08X} size 0x{:08X} flags {} {}", s.name, s.base, s.size, (int)s.flags,
                     (s.flags & SectionFlags_Code) ? "CODE" : "");

    size_t total = 0, invalid = 0, bctr = 0, bctrl = 0, bl = 0;
    std::map<std::string, std::vector<size_t>> patterns;
    ppc_insn insn;
    for (const auto& s : image.sections)
    {
        if (!(s.flags & SectionFlags_Code)) continue;
        auto* code = (const uint32_t*)s.data;
        size_t n = s.size / 4;
        for (size_t i = 0; i < n; i++)
        {
            total++;
            ppc::Disassemble(&code[i], s.base + i * 4, insn);
            if (!insn.opcode) { invalid++; continue; }
            std::string name = insn.opcode->name;
            if (name == "bl") bl++;
            if (name == "bctrl") bctrl++;
            if (name != "bctr") continue;
            bctr++;
            std::string key;
            for (int k = 8; k >= 1; k--)
            {
                if (i < (size_t)k) continue;
                ppc_insn p; ppc::Disassemble(&code[i - k], 0, p);
                key += p.opcode ? p.opcode->name : "??"; key += " ";
            }
            key += "bctr";
            patterns[key].push_back(s.base + i * 4);
        }
    }
    fmt::println("instructions: {}  invalid: {}  bl: {}  bctrl: {}  bctr: {}", total, invalid, bl, bctrl, bctr);

    std::vector<std::pair<std::string, std::vector<size_t>>> v(patterns.begin(), patterns.end());
    std::sort(v.begin(), v.end(), [](auto& a, auto& b){ return a.second.size() > b.second.size(); });
    fmt::println("---- top bctr patterns (8 instructions before) ----");
    for (size_t i = 0; i < v.size() && i < 12; i++)
        fmt::println("{:5}x  {}   e.g. 0x{:X}", v[i].second.size(), v[i].first, v[i].second[0]);

    fmt::println("---- full disassembly of top 3 examples ----");
    for (size_t i = 0; i < v.size() && i < 3; i++)
    {
        size_t addr = v[i].second[0];
        fmt::println("[pattern {}] at 0x{:X}", i + 1, addr);
        for (int k = 14; k >= 0; k--)
        {
            size_t a = addr - k * 4;
            auto* c = (const uint32_t*)image.Find(a);
            if (!c) continue;
            ppc::Disassemble(c, a, insn);
            fmt::println("  0x{:X}: {} {}", a, insn.opcode ? insn.opcode->name : "??", insn.op_str);
        }
    }
    return 0;
}
