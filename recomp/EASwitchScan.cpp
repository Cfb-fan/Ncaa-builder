// EASwitchScan: dataflow-based jump table finder for Xbox 360 executables.
//
// XenonAnalyse matches jump tables with fixed instruction sequences. EA's compiler schedules the
// same instructions in a different order and sprinkles nops through them, so none match. This tool
// instead simulates the instructions between the bounds check and the bctr, tracking what each
// register holds, which makes it independent of instruction order.
//
// Usage: EASwitchScan <default.xex> <out_switch_tables.toml> [report.txt]
#include <file.h>
#include <image.h>
#include <disasm.h>
#include <fmt/core.h>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>
#include <algorithm>

static uint32_t BE32(const void* p) { return __builtin_bswap32(*(const uint32_t*)p); }
static uint16_t BE16(const void* p) { return __builtin_bswap16(*(const uint16_t*)p); }

enum Kind { UNK, CONST, IDX, LOAD, SUM };
struct Val
{
    Kind k = UNK;
    uint32_t c = 0;      // CONST value, or SUM base
    int shift = 0;       // IDX: index << shift ; LOAD/SUM: loaded value << shift
    int width = 0;       // LOAD/SUM: 1, 2 or 4 bytes per table entry
    uint32_t table = 0;  // LOAD/SUM: table address
    int src = -1;        // register that held the original index
};

struct Table
{
    uint32_t bctr = 0, r = 0, defaultLabel = 0, type = 0;
    std::vector<uint32_t> labels;
    std::string note; // set when the bound did not come from an adjacent cmplwi/bgt
    uint32_t fnStart = 0, fnEnd = 0; // explicit function extent when .pdata has no entry for the switch's function
};

struct Fail { uint32_t bctr; std::string why; };

static bool IsBranch(const ppc_insn& i) { return i.opcode->name[0] == 'b'; }
static bool IsStore(const ppc_insn& i) { return i.opcode->name[0] == 's' && i.opcode->name[1] == 't'; }
// true if the instruction (probably) writes GPR operand 0
static bool WritesOp0(const ppc_insn& i)
{
    if (IsBranch(i) || IsStore(i) || i.opcode->operands[0] == 0) return false;
    const char* n = i.opcode->name;
    if (!strncmp(n, "cmp", 3) || !strncmp(n, "mt", 2) || !strncmp(n, "dcb", 3) || !strcmp(n, "nop") || !strcmp(n, "sync") ||
        !strcmp(n, "lwsync") || !strcmp(n, "eieio") || !strcmp(n, "isync") || !strncmp(n, "tw", 2) || !strncmp(n, "td", 2))
        return false;
    if (n[0] == 'f' || n[0] == 'v' || !strncmp(n, "lf", 2) || !strncmp(n, "lv", 2)) return false; // FPR/VR destinations
    return true;
}

int main(int argc, char** argv)
{
    if (argc < 3) { printf("Usage: EASwitchScan <xex> <out.toml> [report.txt]\n"); return 1; }
    auto file = LoadFile(argv[1]);
    auto img = Image::ParseImage(file.data(), file.size());

    uint32_t textLo = UINT32_MAX, textHi = 0;
    for (auto& s : img.sections)
        if (s.flags & SectionFlags_Code) { textLo = std::min<uint32_t>(textLo, s.base); textHi = std::max<uint32_t>(textHi, s.base + s.size); }

    // function bounds from .pdata (begin address, then function length in words at bits 8-29)
    std::vector<std::pair<uint32_t, uint32_t>> funcs;
    for (auto& s : img.sections)
        if (s.name == ".pdata")
            for (uint32_t o = 0; o + 8 <= s.size; o += 8)
            {
                uint32_t beg = BE32(s.data + o), info = BE32(s.data + o + 4);
                uint32_t len = ((info >> 8) & 0x3FFFFF) * 4;
                if (beg) funcs.push_back({ beg, beg + len });
            }
    std::sort(funcs.begin(), funcs.end());

    // every address the recompiler will treat as a function start: .pdata starts and bl targets
    std::vector<uint32_t> starts;
    for (auto& f : funcs) starts.push_back(f.first);
    for (auto& s : img.sections)
    {
        if (!(s.flags & SectionFlags_Code)) continue;
        for (uint32_t o = 0; o + 4 <= s.size; o += 4)
        {
            uint32_t insn = BE32(s.data + o);
            if ((insn >> 26) == 18 && (insn & 3) == 1) // bl (relative, link)
            {
                int32_t li = int32_t(insn & 0x03FFFFFC); if (li & 0x02000000) li -= 0x04000000;
                uint32_t target = uint32_t(s.base + o + li);
                if (target >= s.base && target < s.base + s.size) starts.push_back(target);
            }
        }
    }
    // functions reached only through pointers stored in data (vtables, callback tables): a code address in a data
    // section that is outside every .pdata function and directly follows the end of another (blr / bctr / b / padding)
    {
        auto insidePdata = [&](uint32_t a)
            {
                auto it = std::upper_bound(funcs.begin(), funcs.end(), std::make_pair(a, UINT32_MAX));
                if (it == funcs.begin()) return false;
                --it;
                return a >= it->first && a < it->second;
            };
        size_t dataStarts = 0;
        for (auto& s : img.sections)
        {
            if ((s.flags & SectionFlags_Code) || !s.data || s.base < img.base || s.base >= img.base + img.size) continue;
            uint32_t limit = uint32_t(std::min<size_t>(s.size, img.base + img.size - s.base));
            for (uint32_t o = 0; o + 4 <= limit; o += 4)
            {
                uint32_t target = BE32(s.data + o);
                if (target < textLo + 4 || target >= textHi || (target & 3) || insidePdata(target)) continue;
                uint32_t prev = BE32(img.Find(target - 4));
                bool afterEnd = prev == 0x4E800020 || prev == 0x4E800420 || prev == 0 || ((prev >> 26) == 18 && (prev & 1) == 0);
                if (afterEnd) { starts.push_back(target); dataStarts++; }
            }
        }
        printf("function starts from data pointers: %zu\n", dataStarts);
    }
    std::sort(starts.begin(), starts.end());
    starts.erase(std::unique(starts.begin(), starts.end()), starts.end());
    auto funcOf = [&](uint32_t a) -> std::pair<uint32_t, uint32_t>
        {
            auto it = std::upper_bound(funcs.begin(), funcs.end(), std::make_pair(a, UINT32_MAX));
            if (it == funcs.begin()) return { 0, 0 };
            --it;
            return (a < it->second) ? *it : std::make_pair(0u, 0u);
        };

    std::vector<Table> tables;
    std::vector<Fail> fails;
    int bctrTotal = 0, indirectCalls = 0;

    for (auto& s : img.sections)
    {
        if (!(s.flags & SectionFlags_Code)) continue;
        auto* w = (const uint32_t*)s.data;
        const size_t n = s.size / 4;
        auto dis = [&](size_t idx, ppc_insn& insn) { ppc::Disassemble(&w[idx], s.base + idx * 4, insn); return insn.opcode != nullptr; };
        auto addrOf = [&](size_t idx) { return uint32_t(s.base + idx * 4); };

        // Simulate [from, to). Returns false (with a reason) on a branch or undecodable instruction in the range.
        auto simulate = [&](size_t from, size_t to, Val* reg, int idxReg, uint32_t idxDefWord, bool& idxIntact, std::string& why)
            {
                uint32_t written = 0;
                for (size_t j = from; j < to; j++)
                {
                    ppc_insn insn;
                    if (!dis(j, insn)) { why = "undecodable instruction"; return false; }
                    auto id = insn.opcode->id;
                    auto& op = insn.operands;
                    auto set = [&](uint32_t rd, Val v) { reg[rd] = v; written |= 1u << rd; if (int(rd) == idxReg) idxIntact = false; };

                    if (idxDefWord && BE32(&w[j]) == idxDefWord)
                    {
                        // the compiler recomputed the index with the identical instruction; valid if its input is unchanged
                        uint32_t src = (idxDefWord >> 26) == 14 ? (idxDefWord >> 16) & 31 : (idxDefWord >> 21) & 31;
                        if (!(written & (1u << src))) { reg[idxReg] = { IDX, 0, 0, 0, 0, idxReg }; written |= 1u << idxReg; continue; }
                    }

                    switch (id)
                    {
                    case PPC_INST_NOP: case PPC_INST_BGT: case PPC_INST_BGTLR: case PPC_INST_BLE: case PPC_INST_BLELR:
                    case PPC_INST_CMPLWI: case PPC_INST_CMPWI: case PPC_INST_CMPW: case PPC_INST_CMPLW:
                        break;
                    case PPC_INST_LIS: set(op[0], { CONST, uint32_t(op[1]) << 16 }); break;
                    case PPC_INST_LI: set(op[0], { CONST, uint32_t(int32_t(int16_t(op[1]))) }); break;
                    case PPC_INST_ADDI:
                        if (op[1] == 0) set(op[0], { CONST, uint32_t(int32_t(op[2])) });
                        else if (reg[op[1]].k == CONST) set(op[0], { CONST, reg[op[1]].c + uint32_t(int32_t(op[2])) });
                        else set(op[0], {});
                        break;
                    case PPC_INST_ORI:
                        if (reg[op[1]].k == CONST) set(op[0], { CONST, reg[op[1]].c | uint32_t(op[2]) }); else set(op[0], {});
                        break;
                    case PPC_INST_MR:
                        set(op[0], reg[op[1]]); break;
                    case PPC_INST_RLWINM:
                    {
                        // only pure left shifts: rlwinm rD, rS, sh, 0, 31-sh  (slwi)
                        Val v = reg[op[1]];
                        uint32_t sh = op[2], mb = op[3], me = op[4];
                        if (mb == 0 && me == 31 - sh && (v.k == IDX || v.k == LOAD)) { v.shift += sh; set(op[0], v); }
                        else set(op[0], {});
                        break;
                    }
                    case PPC_INST_LWZX: case PPC_INST_LHZX: case PPC_INST_LBZX:
                    {
                        int width = id == PPC_INST_LWZX ? 4 : id == PPC_INST_LHZX ? 2 : 1;
                        int want = width == 4 ? 2 : width == 2 ? 1 : 0;
                        Val a = op[1] ? reg[op[1]] : Val{ CONST, 0 }, b = reg[op[2]];
                        if (a.k == IDX && b.k == CONST) std::swap(a, b);
                        if (a.k == CONST && b.k == IDX && b.shift == want) set(op[0], { LOAD, 0, 0, width, a.c, b.src });
                        else set(op[0], {});
                        break;
                    }
                    case PPC_INST_ADD:
                    {
                        Val a = reg[op[1]], b = reg[op[2]];
                        if (a.k == LOAD && b.k == CONST) std::swap(a, b);
                        if (a.k == CONST && b.k == LOAD) { b.k = SUM; b.c = a.c; set(op[0], b); }
                        else set(op[0], {});
                        break;
                    }
                    default:
                        if (IsBranch(insn)) { why = fmt::format("branch {} inside switch prologue", insn.opcode->name); return false; }
                        if (WritesOp0(insn) && op[0] < 32) set(op[0], {});
                        break;
                    }
                }
                return true;
            };

        // Turn the simulated ctr value into a table. count == 0 means "infer from the table contents".
        auto build = [&](Table& t, const Val& v, uint32_t count, std::string& why)
            {
                auto fn = funcOf(t.bctr);
                auto inFn = [&](uint32_t l) { return !(l & 3) && l >= textLo && l < textHi && (!fn.first || (l >= fn.first && l < fn.second)); };
                const bool infer = count == 0;

                if (v.k == LOAD && v.width == 4 && v.shift == 0) t.type = 0;
                else if (v.k == SUM && (v.width == 1 || v.width == 2)) t.type = v.width == 1 ? 1 : 3;
                else
                {
                    const char* kn[] = { "unknown", "const", "index", "load", "sum" };
                    why = fmt::format("ctr value is {} (w{} s{})", kn[v.k], v.width, v.shift);
                    return false;
                }
                if (infer && !fn.first) { why = "no bound and no .pdata entry to infer one"; return false; }
                auto* p = (const uint8_t*)img.Find(v.table);
                if (!p) { why = "table not in image"; return false; }

                const uint32_t limit = infer ? 256 : count;
                for (uint32_t k = 0; k < limit; k++)
                {
                    const uint32_t ea = v.table + k * v.width;
                    if (!img.Find(ea + v.width - 1)) { if (infer) break; why = "table runs past image"; return false; }
                    uint32_t e = v.width == 4 ? BE32(p + k * 4) : v.width == 2 ? BE16(p + k * 2) : p[k];
                    uint32_t label = v.width == 4 ? e : v.c + (e << v.shift);
                    if (!inFn(label))
                    {
                        if (infer) break;
                        why = fmt::format("label {:X} outside function {:X}-{:X}", label, fn.first, fn.second);
                        return false;
                    }
                    t.labels.push_back(label);
                }
                if (t.labels.empty()) { why = "no valid labels"; return false; }

                if (!fn.first)
                {
                    // start: last known function start at or before the bctr
                    auto it = std::upper_bound(starts.begin(), starts.end(), t.bctr);
                    if (it == starts.begin()) { why = "no function start before switch"; return false; }
                    uint32_t start = *(it - 1);
                    uint32_t lo = *std::min_element(t.labels.begin(), t.labels.end());
                    uint32_t hi = std::max(t.bctr, *std::max_element(t.labels.begin(), t.labels.end()));
                    if (lo < start) { why = fmt::format("label {:X} before function start {:X}", lo, start); return false; }
                    // the range [start, hi] must not contain another function's start
                    auto nx = std::upper_bound(starts.begin(), starts.end(), start);
                    if (nx != starts.end() && *nx <= hi) { why = fmt::format("function {:X} starts inside switch range {:X}-{:X}", *nx, start, hi); return false; }
                    // end: first zero padding word or next known function start after the last label
                    uint32_t end = hi + 4;
                    while (end < textHi)
                    {
                        if (nx != starts.end() && end >= *nx) break;
                        auto* q = img.Find(end);
                        if (!q || BE32(q) == 0) break;
                        end += 4;
                    }
                    t.fnStart = start; t.fnEnd = end;
                }
                return true;
            };

        for (size_t i = 32; i < n; i++)
        {
            if (BE32(&w[i]) != 0x4E800420) continue; // bctr
            bctrTotal++;
            Table t;
            t.bctr = addrOf(i);
            ppc_insn insn;
            std::string why;

            // 1. mtctr (allow a few unrelated instructions between it and the bctr)
            int mtctrAt = -1, ctrReg = -1;
            for (int k = 1; k <= 4; k++)
                if (dis(i - k, insn) && insn.opcode->id == PPC_INST_MTCTR) { mtctrAt = int(i - k); ctrReg = insn.operands[0]; break; }
            if (mtctrAt < 0) { fails.push_back({ t.bctr, "no mtctr" }); continue; }

            // 2. adjacent bounds check: bgt/bgtlr/ble/blelr on crN, preceded by cmplwi crN, rI, N
            int brAt = -1, crf = -1, cmpAt = -1;
            for (int k = 1; k <= 24 && mtctrAt - k > 0; k++)
            {
                size_t j = mtctrAt - k;
                if (!dis(j, insn)) continue;
                auto id = insn.opcode->id;
                if (id == PPC_INST_BGT || id == PPC_INST_BGTLR || id == PPC_INST_BLE || id == PPC_INST_BLELR)
                {
                    brAt = int(j); crf = insn.operands[0];
                    if (id == PPC_INST_BGT || id == PPC_INST_BLE) t.defaultLabel = insn.operands[1];
                    break;
                }
                if (IsBranch(insn)) break; // left the basic block
            }
            if (brAt >= 0)
                for (int k = 1; k <= 8 && brAt - k > 0; k++)
                    if (dis(brAt - k, insn) && insn.opcode->id == PPC_INST_CMPLWI && int(insn.operands[0]) == crf) { cmpAt = brAt - k; break; }

            if (cmpAt >= 0)
            {
                dis(cmpAt, insn);
                const uint32_t idxReg = insn.operands[1], maxIdx = insn.operands[2];
                Val reg[32];
                reg[idxReg] = { IDX, 0, 0, 0, 0, int(idxReg) };

                // look just before the compare for (a) a copy of the index, (b) the instruction that computed it
                uint32_t idxDefWord = 0, written = 0;
                bool defSeen = false;
                for (int k = 1; k <= 8 && cmpAt - k > 0; k++)
                {
                    ppc_insn pi;
                    if (!dis(cmpAt - k, pi) || IsBranch(pi)) break;
                    if (pi.opcode->id == PPC_INST_MR)
                    {
                        uint32_t d = pi.operands[0], src = pi.operands[1];
                        bool idxStable = !(written & (1u << idxReg));
                        if (src == idxReg && idxStable && !(written & (1u << d))) reg[d] = { IDX, 0, 0, 0, 0, int(idxReg) };
                        if (d == idxReg && idxStable && !(written & (1u << src))) reg[src] = { IDX, 0, 0, 0, 0, int(idxReg) };
                    }
                    if (!defSeen && WritesOp0(pi) && pi.operands[0] == idxReg)
                    {
                        defSeen = true;
                        auto pid = pi.opcode->id;
                        if (pid == PPC_INST_ADDI || pid == PPC_INST_CLRLWI || pid == PPC_INST_EXTSB || pid == PPC_INST_EXTSH || pid == PPC_INST_RLWINM)
                            idxDefWord = BE32(&w[cmpAt - k]);
                    }
                    if (WritesOp0(pi) && pi.operands[0] < 32) written |= 1u << pi.operands[0];
                }

                bool idxIntact = true;
                if (!simulate(cmpAt + 1, mtctrAt, reg, idxReg, idxDefWord, idxIntact, why)) { fails.push_back({ t.bctr, why }); continue; }
                if (!build(t, reg[ctrReg], maxIdx + 1, why)) { fails.push_back({ t.bctr, why }); continue; }

                // the recompiler switches on the index register at the bctr, so it has to still hold the index
                if (idxIntact) t.r = idxReg;
                else
                {
                    int alt = -1;
                    for (int r = 0; r < 32; r++) if (reg[r].k == IDX && reg[r].shift == 0) { alt = r; break; }
                    if (alt < 0) { fails.push_back({ t.bctr, "index register overwritten before bctr" }); continue; }
                    t.r = alt;
                }
                tables.push_back(std::move(t));
                continue;
            }
            // A bounds branch whose cmplwi is further back than the window above (EA's scheduler can put 8+ stores
            // between them, e.g. 8348C8C4) is still a switch: let the far-bound search below find the compare. Most
            // sites here are virtual tail calls behind an unrelated guard branch; the table-jump test below keeps
            // those as indirect calls.

            // 3. no adjacent bounds check. Seed every register as "maybe the index" over the straight-line run
            //    before mtctr; a jump through a constant table reveals which register is the index.
            size_t from = mtctrAt;
            for (int k = 1; k <= 16 && mtctrAt - k > 0; k++)
            {
                ppc_insn pi;
                if (!dis(mtctrAt - k, pi) || IsBranch(pi)) break;
                from = mtctrAt - k;
            }
            Val reg[32];
            for (int r = 0; r < 32; r++) reg[r] = { IDX, 0, 0, 0, 0, r };
            bool unused = true;
            if (!simulate(from, mtctrAt, reg, -1, 0, unused, why)) { indirectCalls++; continue; }
            const Val v = reg[ctrReg];
            const bool tableJump = (v.k == LOAD && v.width == 4 && v.shift == 0) || (v.k == SUM && (v.width == 1 || v.width == 2));
            if (!tableJump || v.src <= 0) { indirectCalls++; continue; } // a call through a pointer, not a switch

            // find the bound further back: a cmplwi on the index, or a mask (clrlwi / andi.) that produced it
            const uint32_t idx = v.src;
            auto fn = funcOf(t.bctr);
            uint32_t count = 0;
            for (size_t j = from; j-- > 0 && from - j <= 400;)
            {
                if (fn.first && addrOf(j) < fn.first) break;
                ppc_insn pi;
                if (!dis(j, pi)) continue;
                auto pid = pi.opcode->id;
                if (pid == PPC_INST_CMPLWI && pi.operands[1] == idx)
                {
                    count = pi.operands[2] + 1;
                    t.note = fmt::format("bound from cmplwi at {:X}", addrOf(j));
                    break;
                }
                if (WritesOp0(pi) && pi.operands[0] == idx)
                {
                    if (pid == PPC_INST_CLRLWI) { count = 1u << (32 - pi.operands[2]); t.note = fmt::format("bound from clrlwi at {:X}", addrOf(j)); }
                    else if (pid == PPC_INST_ANDI && ((pi.operands[2] + 1) & pi.operands[2]) == 0) { count = pi.operands[2] + 1; t.note = fmt::format("bound from andi. at {:X}", addrOf(j)); }
                    break;
                }
            }
            if (count > 256) count = 0; // a mask that wide isn't a useful bound
            if (!count) t.note = "bound inferred from table contents (review)";
            t.r = idx;
            if (!build(t, v, count, why)) { fails.push_back({ t.bctr, "far-bound table: " + why }); continue; }
            tables.push_back(std::move(t));
        }
        // EASS_DUMP=1: disassembly before each rejected site, to see why it was rejected
        if (getenv("EASS_DUMP"))
            for (auto& fl : fails)
            {
                if (fl.bctr < s.base || fl.bctr >= s.base + s.size) continue;
                size_t at = (fl.bctr - s.base) / 4;
                printf("---- %08X %s\n", fl.bctr, fl.why.c_str());
                for (size_t j = at >= 40 ? at - 40 : 0; j <= at + 1 && j < n; j++)
                {
                    ppc_insn pi;
                    if (dis(j, pi)) printf("  %08X  %s %s\n", addrOf(j), pi.opcode->name, pi.op_str);
                    else printf("  %08X  .long 0x%08X\n", addrOf(j), BE32(&w[j]));
                }
            }
    }

    // TOML in XenonRecomp's switch table format. base = the bctr address (the recompiler accepts any
    // address in the function up to and including the bctr).
    std::string out = "# Generated by EASwitchScan (dataflow jump table finder)\n";
    out += fmt::format("# {} tables\n\n", tables.size());
    for (auto& t : tables)
    {
        out += "[[switch]]\n";
        if (!t.note.empty()) out += "# " + t.note + "\n";
        out += fmt::format("base = 0x{:X}\n", t.bctr);
        out += fmt::format("r = {}\n", t.r);
        out += fmt::format("default = 0x{:X}\n", t.defaultLabel);
        out += "labels = [\n";
        for (auto l : t.labels) out += fmt::format("    0x{:X},\n", l);
        out += "]\n\n";
    }
    FILE* f = fopen(argv[2], "wb"); fwrite(out.data(), 1, out.size(), f); fclose(f);

    // explicit boundaries for switch functions that .pdata doesn't cover (goes into the main recompiler TOML)
    std::map<uint32_t, uint32_t> extents;
    for (auto& t : tables) if (t.fnStart) extents[t.fnStart] = std::max(extents[t.fnStart], t.fnEnd);
    std::string fnOut = "# Explicit function boundaries for switch functions with no .pdata entry (generated by EASwitchScan)\n";
    fnOut += "functions = [\n";
    for (auto& [a, e] : extents) fnOut += fmt::format("    {{ address = 0x{:X}, size = 0x{:X} }},\n", a, e - a);
    fnOut += "]\n";
    std::string fnPath = std::string(argv[2]) + ".functions";
    FILE* ff = fopen(fnPath.c_str(), "wb"); fwrite(fnOut.data(), 1, fnOut.size(), ff); fclose(ff);
    printf("explicit function boundaries: %zu (written to %s)\n", extents.size(), fnPath.c_str());

    std::map<std::string, int> whyCount;
    for (auto& fl : fails)
    {
        std::string key = fl.why;
        if (key.find("label") != std::string::npos) key = key.substr(0, key.find("label")) + "label outside function";
        else if (key.rfind("branch ", 0) == 0) key = "branch inside switch prologue";
        whyCount[key]++;
    }
    int byType[4] = {}, notes = 0;
    for (auto& t : tables) { byType[t.type]++; notes += !t.note.empty(); }
    std::string rep = fmt::format(
        "bctr total: {}\nindirect jumps that aren't switches (calls through pointers / vtables): {}\n"
        "switch tables found: {} (absolute {}, byte-offset {}, short-offset {}); {} with a far/inferred bound\nrejected: {}\n",
        bctrTotal, indirectCalls, tables.size(), byType[0], byType[1], byType[3], notes, fails.size());
    for (auto& [k, c] : whyCount) rep += fmt::format("  {:5}  {}\n", c, k);
    rep += "\ntables with far or inferred bounds:\n";
    for (auto& t : tables) if (!t.note.empty()) rep += fmt::format("  {:08X}  {} cases, r{}  {}\n", t.bctr, t.labels.size(), t.r, t.note);
    rep += "\nrejected sites:\n";
    for (auto& fl : fails) rep += fmt::format("  {:08X}  {}\n", fl.bctr, fl.why);
    fputs(rep.substr(0, rep.find("\nrejected sites:")).c_str(), stdout);
    if (argc > 3) { FILE* r = fopen(argv[3], "wb"); fwrite(rep.data(), 1, rep.size(), r); fclose(r); }
    return 0;
}
