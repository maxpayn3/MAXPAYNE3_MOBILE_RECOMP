// MP3Find - locate the compiler register save/restore helpers XenonRecomp needs
#include <file.h>
#include <disasm.h>
#include <image.h>
#include <byteswap.h>
#include <fmt/core.h>
#include <string>
#include <cstring>

static uint32_t W(const uint32_t* p) { return ByteSwap(*p); }

int main(int argc, char** argv)
{
    if (argc < 2) { fmt::println("usage: MP3Find default.xex"); return 1; }
    const auto file = LoadFile(argv[1]);
    auto image = Image::ParseImage(file.data(), file.size());

    size_t savegpr = 0, restgpr = 0, savefpr = 0, restfpr = 0;
    size_t savevmx14 = 0, restvmx14 = 0, savevmx64 = 0, restvmx64 = 0;
    ppc_insn insn;

    for (const auto& s : image.sections)
    {
        if (!(s.flags & SectionFlags_Code)) continue;
        auto* code = (const uint32_t*)s.data;
        size_t n = s.size / 4;
        for (size_t i = 0; i + 1 < n; i++)
        {
            uint32_t w = W(&code[i]), nx = W(&code[i + 1]);
            size_t a = s.base + i * 4;
            if (w == 0xF9C1FF68 && !savegpr) savegpr = a;          // std r14,-0x98(r1)
            if (w == 0xE9C1FF68 && !restgpr) restgpr = a;          // ld  r14,-0x98(r1)
            if ((w == 0xD9C1FF70 || w == 0xD9CCFF70) && !savefpr) savefpr = a; // stfd f14,-0x90(r1|r12)
            if ((w == 0xC9C1FF70 || w == 0xC9CCFF70) && !restfpr) restfpr = a; // lfd  f14,-0x90(r1|r12)
            if (w == 0x3960FEE0 && nx == 0x7DCB61CE && !savevmx14) savevmx14 = a; // li r11,-0x120; stvx v14
            if (w == 0x3960FEE0 && nx == 0x7DCB60CE && !restvmx14) restvmx14 = a; // li r11,-0x120; lvx v14
            if (w == 0x3960FC00)                                    // li r11,-0x400 ; v64 helpers
            {
                ppc::Disassemble(&code[i + 1], a + 4, insn);
                if (insn.opcode)
                {
                    std::string nm = insn.opcode->name;
                    if (nm.rfind("stvx", 0) == 0 && !savevmx64) savevmx64 = a;
                    if (nm.rfind("lvx", 0) == 0 && !restvmx64) restvmx64 = a;
                }
            }
        }
    }

    auto show = [](const char* k, size_t v) {
        if (v) fmt::println("{} = 0x{:X}", k, v);
        else   fmt::println("# {} = NOT FOUND", k);
    };
    show("restgprlr_14_address", restgpr);
    show("savegprlr_14_address", savegpr);
    show("restfpr_14_address", restfpr);
    show("savefpr_14_address", savefpr);
    show("restvmx_14_address", restvmx14);
    show("savevmx_14_address", savevmx14);
    show("restvmx_64_address", restvmx64);
    show("savevmx_64_address", savevmx64);
    return 0;
}
