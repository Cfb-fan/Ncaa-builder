// NCAA 14 recompiled runtime: Xenos shader microcode -> HLSL (Shader Model 5) translator.
// Personal project; not for redistribution.
//
// Microcode layout: control-flow instructions (48 bits, two per three dwords) at the start, then ALU and fetch
// instructions (three dwords each) addressed by the control flow. Control flow is translated to a program-counter
// state machine (one switch case per control-flow instruction), which handles execs, predicated/bool-conditional
// execs, loops, jumps and calls uniformly.
//
// Register conventions in the generated code: r[0..63] temporaries, p0 predicate, ps previous scalar result,
// a0 address register, aL loop counter. Vertex shaders start with r[0].x = vertex index; pixel shaders start with
// r[i] = interpolator i. Float constants: vertex shaders use C[0..255], pixel shaders C[256..511].
#include "xenos_shader.h"

#include <cstdio>
#include <set>
#include <sstream>

#include <cstring>

namespace
{
    bool g_legacyMul = true; // xenos::SetLegacyMultiply
    bool g_noComputedLod = false; // xenos::SetComputedLod(false): every fetch at level 0 (the old behaviour)

    struct Ctx
    {
        const std::vector<uint32_t>& code;
        uint32_t type;
        std::ostringstream o;
        std::set<uint32_t> tex, vfetch, tex3d, texcube; std::set<uint32_t> packedFetch;
        int32_t firstFetchSlot = -1; uint32_t firstFetchStride = 0, firstFetchOffset = 0, firstFetchFormat = 0;
        bool depth = false, kill = false, memexport = false;
        // pixel shader without loops, calls or backward jumps: laid out as straight blocks instead of the pc loop,
        // so texture fetches can use implicit derivatives (mip selection, anisotropy) like on the console
        bool linear = false;
        uint32_t colors = 0;
        // previous full vertex fetch (for mini fetches)
        uint32_t lastFetchSlot = 0, lastStride = 0;
        std::string lastIndex = "0";
        uint32_t blocks = 0;            // see TranslatedShader::constantBlocks
        void Reads(uint32_t reg, bool indexed) { blocks |= (indexed ? 0xFFFFu : 1u << (reg >> 4 & 15)) << (type ? 16 : 0); }
    };

    const char* kComp = "xyzw";

    std::string Swz(uint32_t s) // relative 2-bit-per-component source swizzle
    {
        std::string r = ".";
        for (int i = 0; i < 4; i++) r += kComp[((s >> (2 * i)) + i) & 3];
        return r;
    }

    std::string Mask(uint32_t m)
    {
        std::string r;
        for (int i = 0; i < 4; i++) if (m & (1 << i)) r += kComp[i];
        return r;
    }

    // ---------------------------------------------------------------- ALU

    struct Alu
    {
        uint32_t d0, d1, d2;
        uint32_t vdst() const { return d0 & 0x3F; }
        bool vdstRel() const { return (d0 >> 6) & 1; }
        bool absConst() const { return (d0 >> 7) & 1; }
        uint32_t sdst() const { return (d0 >> 8) & 0x3F; }
        bool sdstRel() const { return (d0 >> 14) & 1; }
        bool exportData() const { return (d0 >> 15) & 1; }
        uint32_t vmask() const { return (d0 >> 16) & 0xF; }
        uint32_t smask() const { return (d0 >> 20) & 0xF; }
        bool vclamp() const { return (d0 >> 24) & 1; }
        bool sclamp() const { return (d0 >> 25) & 1; }
        uint32_t sop() const { return (d0 >> 26) & 0x3F; }
        uint32_t swz(int i) const { return (d1 >> (8 * (3 - i))) & 0xFF; }
        bool neg(int i) const { return (d1 >> (27 - i)) & 1; }
        bool predCond() const { return (d1 >> 27) & 1; }
        bool predicated() const { return (d1 >> 28) & 1; }
        bool addrAbs() const { return (d1 >> 29) & 1; }
        bool const1Rel() const { return (d1 >> 30) & 1; }
        bool const0Rel() const { return (d1 >> 31) & 1; }
        uint32_t reg(int i) const { return (d2 >> (8 * (3 - i))) & 0xFF; }
        uint32_t vop() const { return (d2 >> 24) & 0x1F; }
        bool isTemp(int i) const { return (d2 >> (32 - i)) & 1; }
    };

    // Operand i (1-3) as a float4 expression (without swizzle)
    std::string Operand(Ctx& c, const Alu& a, int i, int constSlot)
    {
        uint32_t reg = a.reg(i);
        std::string e;
        if (a.isTemp(i))
        {
            uint32_t idx = reg & 0x3F;
            e = (reg & 0x40) ? "r[(" + std::to_string(idx) + " + aL) & 63]" : "r[" + std::to_string(idx) + "]";
            if (reg & 0x80) e = "abs(" + e + ")";
        }
        else
        {
            uint32_t base = c.type ? 256 : 0;
            bool rel = constSlot == 0 ? a.const0Rel() : a.const1Rel();
            std::string idx = std::to_string(reg);
            c.Reads(reg, rel);
            if (rel) idx = "((" + idx + " + " + (a.addrAbs() ? "a0" : "aL") + ") & 255)";
            e = "C[" + std::to_string(base) + " + " + idx + "]";
            if (a.absConst()) e = "abs(" + e + ")";
        }
        return e;
    }

    std::string Src(Ctx& c, const Alu& a, int i, int constSlot)
    {
        std::string e = "(" + Operand(c, a, i, constSlot) + ")" + Swz(a.swz(i));
        return a.neg(i) ? "(-" + e + ")" : e;
    }

    // scalar operand components (src3): a and b
    void ScalarAB(Ctx& c, const Alu& a, int constSlot, std::string& sa, std::string& sb)
    {
        std::string op = "(" + Operand(c, a, 3, constSlot) + ")";
        uint32_t s = a.swz(3);
        // as in Xenia (ParseAluInstructionOperand): a = the W position of src3's swizzle, b = the X position
        sa = op + "." + kComp[((s >> 6) + 3) & 3];
        sb = op + "." + kComp[s & 3];
        if (a.neg(3)) { sa = "(-" + sa + ")"; sb = "(-" + sb + ")"; }
    }

    void EmitAlu(Ctx& c, const Alu& a, const std::string& ind)
    {
        auto& o = c.o;
        std::string in = ind;
        if (a.predicated()) { o << ind << "if (p0 == " << (a.predCond() ? "true" : "false") << ") {\n"; in += "  "; }
        // which operands are constants, in order, decides const slot 0/1
        int constSlot[4] = { 0, 0, 0, 0 };
        { int n = 0; for (int i = 1; i <= 3; i++) if (!a.isTemp(i)) constSlot[i] = n++ > 0 ? 1 : 0; }

        // Xenos multiplies like Direct3D 9 hardware: 0 * anything (even Inf or NaN) is 0, where PC GPUs give NaN.
        // HDR passes depend on it (an exp2 overflow times a zero weight must vanish, not turn the pixel NaN/white)
        auto M = [](const std::string& x, const std::string& y) {
            return g_legacyMul ? "XMul(" + x + ", " + y + ")" : "(" + x + " * " + y + ")"; };
        auto MS = [](const std::string& x, const std::string& y) {
            return g_legacyMul ? "XMulS(" + x + ", " + y + ")" : "(" + x + " * " + y + ")"; };
        auto D = [](const std::string& x, const std::string& y, const char* sw) {
            std::string n = std::to_string(strlen(sw));
            return g_legacyMul ? "XDot" + n + "(" + x + "." + sw + ", " + y + "." + sw + ").xxxx"
                               : "dot(" + x + "." + sw + ", " + y + "." + sw + ").xxxx"; };
        // ---------------- vector op
        uint32_t vop = a.vop();
        bool vecUsed = a.vmask() != 0 || (vop >= 20 && vop <= 27) || vop == 29;
        std::string s1 = Src(c, a, 1, constSlot[1]), s2 = Src(c, a, 2, constSlot[2]), s3 = Src(c, a, 3, constSlot[3]);
        std::string v;
        std::string setA0; // the new address register, which this instruction's own relative constants do not see yet
        switch (vop)
        {
        case 0: v = s1 + " + " + s2; break;
        case 1: v = M(s1, s2); break;
        case 2: v = "max(" + s1 + ", " + s2 + ")"; break;
        case 3: v = "min(" + s1 + ", " + s2 + ")"; break;
        case 4: v = "float4(" + s1 + " == " + s2 + ")"; break;
        case 5: v = "float4(" + s1 + " > " + s2 + ")"; break;
        case 6: v = "float4(" + s1 + " >= " + s2 + ")"; break;
        case 7: v = "float4(" + s1 + " != " + s2 + ")"; break;
        case 8: v = "frac(" + s1 + ")"; break;
        case 9: v = "trunc(" + s1 + ")"; break;
        case 10: v = "floor(" + s1 + ")"; break;
        case 11: v = M(s1, s2) + " + " + s3; break;
        case 12: v = "(" + s1 + " == 0.0f ? " + s2 + " : " + s3 + ")"; break;
        case 13: v = "(" + s1 + " >= 0.0f ? " + s2 + " : " + s3 + ")"; break;
        case 14: v = "(" + s1 + " > 0.0f ? " + s2 + " : " + s3 + ")"; break;
        case 15: v = D("(" + s1 + ")", "(" + s2 + ")", "xyzw"); break;
        case 16: v = D("(" + s1 + ")", "(" + s2 + ")", "xyz"); break;
        case 17: v = "(" + D("(" + s1 + ")", "(" + s2 + ")", "xy") + ".x + (" + s3 + ").x).xxxx"; break;
        case 18: v = "XCube(" + s1 + ", " + s2 + ")"; break;
        case 19: v = "max(max((" + s1 + ").x, (" + s1 + ").y), max((" + s1 + ").z, (" + s1 + ").w)).xxxx"; break;
        case 20: case 21: case 22: case 23: // PRED_SETx_PUSH: p0 from w of both sources
        {
            static const char* cmp[] = { "==", "!=", ">", ">=" };
            v = "XPredPush(" + s1 + ", " + s2 + ", " + std::to_string(vop - 20) + ")";
            (void)cmp;
            break;
        }
        case 24: case 25: case 26: case 27: // KILLx
        {
            static const char* cmp[] = { "==", ">", ">=", "!=" };
            c.kill = true;
            std::string cond = "any(" + s1 + " " + cmp[vop - 24] + " " + s2 + ")";
            o << in << "if (" << cond << ") { " << (c.type ? "discard;" : "") << " }\n";
            v = "float4(" + cond + ", 0, 0, 0).xxxx";
            break;
        }
        case 28: v = "float4(1.0f, " + MS("(" + s1 + ").y", "(" + s2 + ").y") + ", (" + s1 + ").z, (" + s2 + ").w)"; break;
        case 29: // MAXAv: max of the sources; a0 = round(src1.w), clamped to -256..255
            v = "max(" + s1 + ", " + s2 + ")";
            setA0 = "a0 = clamp((int)floor((" + s1 + ").w + 0.5f), -256, 255);\n"; // (from the first source, as in Xenia)
            break;
        default: v = "float4(0, 0, 0, 0)"; break;
        }
        (void)vecUsed;

        // ---------------- scalar op
        uint32_t sop = a.sop();
        std::string sa, sb;
        ScalarAB(c, a, constSlot[3], sa, sb);
        std::string s;
        switch (sop)
        {
        case 0: s = sa + " + " + sb; break;
        case 1: s = sa + " + ps"; break;
        case 2: s = MS(sa, sb); break;
        case 3: s = MS(sa, "ps"); break;
        case 4: s = "XMulPrev2(" + sa + ", " + sb + ", ps)"; break;
        case 5: s = "(" + sa + " >= " + sb + " ? " + sa + " : " + sb + ")"; break;
        case 6: s = "(" + sa + " < " + sb + " ? " + sa + " : " + sb + ")"; break;
        case 7: s = "float(" + sa + " == 0.0f)"; break;
        case 8: s = "float(" + sa + " > 0.0f)"; break;
        case 9: s = "float(" + sa + " >= 0.0f)"; break;
        case 10: s = "float(" + sa + " != 0.0f)"; break;
        case 11: s = "frac(" + sa + ")"; break;
        case 12: s = "trunc(" + sa + ")"; break;
        case 13: s = "floor(" + sa + ")"; break;
        case 14: s = "exp2(" + sa + ")"; break;
        case 15: s = "max(log2(" + sa + "), -3.402823466e+38f)"; break;
        case 16: s = "log2(" + sa + ")"; break;
        case 17: s = "clamp(1.0f / " + sa + ", -3.402823466e+38f, 3.402823466e+38f)"; break;
        case 18: s = "XRcpFF(" + sa + ")"; break;
        case 19: s = "(1.0f / " + sa + ")"; break;
        case 20: s = "clamp(rsqrt(" + sa + "), -3.402823466e+38f, 3.402823466e+38f)"; break;
        case 21: s = "XRsqFF(" + sa + ")"; break;
        case 22: s = "rsqrt(" + sa + ")"; break;
        case 23: // MAXAs: max(a, b), a0 = round(a)
            s = "(" + sa + " >= " + sb + " ? " + sa + " : " + sb + ")";
            setA0 = "a0 = clamp((int)floor(" + sa + " + 0.5f), -256, 255);\n";
            break;
        case 24: // MAXASFs: max(a, b), a0 = floor(a)
            s = "(" + sa + " >= " + sb + " ? " + sa + " : " + sb + ")";
            setA0 = "a0 = clamp((int)floor(" + sa + "), -256, 255);\n";
            break;
        case 25: s = sa + " - " + sb; break;
        case 26: s = sa + " - ps"; break;
        case 27: s = "XPset(" + sa + " == 0.0f)"; break;
        case 28: s = "XPset(" + sa + " != 0.0f)"; break;
        case 29: s = "XPset(" + sa + " > 0.0f)"; break;
        case 30: s = "XPset(" + sa + " >= 0.0f)"; break;
        case 31: s = "XPsetInv(" + sa + ")"; break;
        case 32: s = "XPsetPop(" + sa + ")"; break;
        case 33: s = "XPsetClr()"; break;
        case 34: s = "XPsetRestore(" + sa + ")"; break;
        case 35: case 36: case 37: case 38: case 39:
        {
            static const char* cmp[] = { "== 0.0f", "> 0.0f", ">= 0.0f", "!= 0.0f", "== 1.0f" };
            c.kill = true;
            std::string cond = "(" + sa + " " + cmp[sop - 35] + ")";
            o << in << "if " << cond << " { " << (c.type ? "discard;" : "") << " }\n";
            s = "float" + cond;
            break;
        }
        case 40: s = "sqrt(" + sa + ")"; break;
        case 42: case 43: case 44: case 45: case 46: case 47:
        {
            // operands: a constant (src3 register field) and a temporary encoded in the swizzle/opcode bits
            uint32_t sw = a.swz(3);
            uint32_t tempReg = (sop & 1) | (sw & 0x3C) | (a.isTemp(3) ? 2 : 0);
            c.Reads(a.reg(3), false);
            std::string cst = "C[" + std::to_string(c.type ? 256 : 0) + " + " + std::to_string(a.reg(3)) + "]." + kComp[((sw >> 6) + 3) & 3];
            if (a.absConst()) cst = "abs(" + cst + ")";
            if (a.neg(3)) cst = "(-" + cst + ")";
            // (as in Xenia: src3's negate and the abs-constants flag apply to both operands)
            std::string tmp = "r[" + std::to_string(tempReg) + "]." + kComp[sw & 3];
            if (a.absConst()) tmp = "abs(" + tmp + ")";
            if (a.neg(3)) tmp = "(-" + tmp + ")";
            if (sop <= 43) s = MS(cst, tmp);
            else if (sop <= 45) s = cst + " + " + tmp;
            else s = cst + " - " + tmp;
            break;
        }
        case 48: s = "sin(" + sa + ")"; break;
        case 49: s = "cos(" + sa + ")"; break;
        case 50: s = "ps"; break;
        default: s = "0.0f"; break;
        }

        // compute both, then write (vector and scalar units read their sources before either writes)
        // The vector and scalar halves run together, so relative constants still use the old a0. Revamped's players store
        // the heaviest bone first and showed it: one matrix row came from the next bone and their legs were smeared.
        const bool lateA0 = !setA0.empty() && (v.find("a0") != std::string::npos || s.find("a0") != std::string::npos);
        if (!setA0.empty() && !lateA0) o << in << setA0;
        o << in << "{\n";
        o << in << "  float4 vres = " << v << ";\n";
        o << in << "  float sres = " << s << ";\n";
        if (lateA0) o << in << "  " << setA0;
        if (a.vclamp()) o << in << "  vres = saturate(vres);\n";
        if (a.sclamp()) o << in << "  sres = saturate(sres);\n";
        if (!a.exportData())
        {
            if (a.vmask())
            {
                std::string d = a.vdstRel() ? "r[(" + std::to_string(a.vdst()) + " + aL) & 63]" : "r[" + std::to_string(a.vdst()) + "]";
                o << in << "  " << d << "." << Mask(a.vmask()) << " = vres." << Mask(a.vmask()) << ";\n";
            }
            if (a.smask())
            {
                std::string d = a.sdstRel() ? "r[(" + std::to_string(a.sdst()) + " + aL) & 63]" : "r[" + std::to_string(a.sdst()) + "]";
                o << in << "  " << d << "." << Mask(a.smask()) << " = sres." << std::string(Mask(a.smask()).size(), 'x') << ";\n";
            }
        }
        else
        {
            // exports: vector and scalar results may go to (different components of) export registers
            auto exportReg = [&](uint32_t r) -> std::string {
                // memory export (both shader types): eA = stream address/format, eM0-eM4 = data of elements index+0..4
                if (r == 32) { c.memexport = true; return "eA"; }
                if (r >= 33 && r <= 37) { c.memexport = true; return "eM[" + std::to_string(r - 33) + "]"; }
                if (c.type == 0)
                {
                    if (r == 62) return "oPos";
                    if (r == 63) return "oPts";
                    if (r < 16) return "oT[" + std::to_string(r) + "]";
                    return "oDummy";
                }
                if (r < 4) { c.colors |= 1u << r; return "oC[" + std::to_string(r) + "]"; }
                if (r == 61) { c.depth = true; return "oDepth4"; }
                return "oDummy";
            };
            // Export masking (as in Xenia's ucode.h): both results go to the vector_dest export register; components
            // in both masks get constant 1, components in neither get constant 0 when scalar_dest_rel is set.
            uint32_t vm = a.vmask() & ~a.smask(), sm = a.smask() & ~a.vmask(), one = a.vmask() & a.smask();
            uint32_t zero = a.sdstRel() ? 0xFu & ~(a.vmask() | a.smask()) : 0;
            std::string reg = exportReg(a.vdst());
            if (vm) o << in << "  " << reg << "." << Mask(vm) << " = vres." << Mask(vm) << ";\n";
            if (sm) o << in << "  " << reg << "." << Mask(sm) << " = sres." << std::string(Mask(sm).size(), 'x') << ";\n";
            if (one) o << in << "  " << reg << "." << Mask(one) << " = 1.0f;\n";
            if (zero) o << in << "  " << reg << "." << Mask(zero) << " = 0.0f;\n";
            if (a.vdst() >= 33 && a.vdst() <= 37) o << in << "  XExport(" << (a.vdst() - 33) << "u);\n";
        }
        o << in << "  ps = sres;\n";
        o << in << "}\n";
        if (a.predicated()) o << ind << "}\n";
    }

    // ---------------------------------------------------------------- fetches

    std::string DstSwizzleAssign(const std::string& dst, const std::string& val, uint32_t dswz)
    {
        std::string out;
        for (int i = 0; i < 4; i++)
        {
            uint32_t s = (dswz >> (3 * i)) & 7;
            if (s == 7) continue;
            std::string v = s < 4 ? val + "." + kComp[s] : (s == 5 ? "1.0f" : "0.0f");
            out += dst + "." + kComp[i] + " = " + v + "; ";
        }
        return out;
    }

    void EmitVertexFetch(Ctx& c, uint32_t d0, uint32_t d1, uint32_t d2, const std::string& ind)
    {
        auto& o = c.o;
        uint32_t src = (d0 >> 5) & 0x3F, dst = (d0 >> 12) & 0x3F;
        uint32_t slot = ((d0 >> 20) & 0x1F) * 3 + ((d0 >> 25) & 3);
        uint32_t srcComp = (d0 >> 30) & 3;
        uint32_t dswz = d1 & 0xFFF;
        bool isSigned = (d1 >> 12) & 1, isInteger = (d1 >> 13) & 1;
        uint32_t fmt = (d1 >> 16) & 0x3F;
        int expAdjust = int((d1 >> 24) & 0x3F); if (expAdjust & 0x20) expAdjust -= 0x40;
        bool rounded = (d1 >> 15) & 1;
        bool mini = (d1 >> 30) & 1;
        uint32_t stride = d2 & 0xFF, offset = (d2 >> 8) & 0x7FFFFF;
        bool pred = (d1 >> 31) & 1, predCond = (d2 >> 31) & 1;
        std::string index;
        if (mini) { slot = c.lastFetchSlot; stride = c.lastStride; index = c.lastIndex; }
        else
        {
            index = "(int)floor(r[" + std::to_string(src) + "]." + kComp[srcComp] + (rounded ? " + 0.5f)" : ")");
            c.lastFetchSlot = slot; c.lastStride = stride; c.lastIndex = index;
        }
        c.vfetch.insert(slot);
        if (c.firstFetchSlot < 0) { c.firstFetchSlot = int32_t(slot); c.firstFetchStride = stride; c.firstFetchOffset = offset; c.firstFetchFormat = fmt; }
        std::string in = ind;
        if (pred) { o << ind << "if (p0 == " << (predCond ? "true" : "false") << ") {\n"; in += "  "; }
        o << in << "{ // vfetch r" << dst << " <- const " << slot << " format " << fmt << "\n";
        o << in << "  uint vaddr = (uint(" << index << ") * " << stride << "u + " << offset << "u) * 4u;\n";
        if (fmt == 16 || fmt == 17)
        {
            // 10_11_11: x and y are 11 bits, z the top 10; 11_11_10: x is 10 bits, y and z 11 (the names list the fields
            // from the top). Written out here and not in kHelpers so that every other shader keeps its cached copy.
            // College Football Revamped's player models keep their normals and binormals in format 16.
            c.packedFetch.insert(slot);
            uint32_t bx = fmt == 16 ? 11 : 10, bz = fmt == 16 ? 10 : 11;
            std::string tail = std::string(isSigned ? ", true" : ", false") + (isInteger ? ", true)" : ", false)");
            o << in << "  uint pv = XRaw_" << slot << "(vaddr);\n";
            o << in << "  float4 f = float4(XNorm(pv & " << ((1u << bx) - 1) << "u, " << bx << "u" << tail << ", XNorm((pv >> " << bx
              << "u) & 2047u, 11u" << tail << ", XNorm(pv >> " << (32 - bz) << "u, " << bz << "u" << tail << ", 1.0f);\n";
        }
        else
        o << in << "  float4 f = XFetch_" << slot << "(vaddr, " << fmt << "u, " << (isSigned ? "true" : "false") << ", "
          << (isInteger ? "true" : "false") << ");\n";
        if (expAdjust) o << in << "  f *= exp2(" << expAdjust << ".0f);\n";
        o << in << "  " << DstSwizzleAssign("r[" + std::to_string(dst) + "]", "f", dswz) << "\n";
        o << in << "}\n";
        if (pred) o << ind << "}\n";
    }

    void EmitTextureFetch(Ctx& c, uint32_t d0, uint32_t d1, uint32_t d2, const std::string& ind)
    {
        auto& o = c.o;
        uint32_t op = d0 & 0x1F;
        uint32_t src = (d0 >> 5) & 0x3F, dst = (d0 >> 12) & 0x3F;
        uint32_t slot = (d0 >> 20) & 0x1F;
        bool denorm = (d0 >> 25) & 1;
        uint32_t sswz = (d0 >> 26) & 0x3F;
        uint32_t dswz = d1 & 0xFFF;
        bool pred = (d1 >> 31) & 1, predCond = (d2 >> 31) & 1;
        std::string in = ind;
        if (pred) { o << ind << "if (p0 == " << (predCond ? "true" : "false") << ") {\n"; in += "  "; }
        if (op != 1)
        {
            std::string coord = "r[" + std::to_string(src) + "]";
            std::string cx = coord + "." + kComp[sswz & 3], cy = coord + "." + kComp[(sswz >> 2) & 3], cz = coord + "." + kComp[(sswz >> 4) & 3];
            std::string val = "float4(0, 0, 0, 0)";
            if (op == 19) // getTextureWeights: the bilinear lerp factors at the coordinate (manual filtering)
            {
                c.tex.insert(slot);
                std::string sz = "XTexSize[" + std::to_string(slot) + "]";
                bool dn = denorm;
                std::string u = dn ? cx : "(" + cx + ") * " + sz + ".x", v = dn ? cy : "(" + cy + ") * " + sz + ".y", w = dn ? cz : "(" + cz + ") * " + sz + ".z";
                val = "float4(frac(" + u + " - 0.5f), frac(" + v + " - 0.5f), frac(" + w + " - 0.5f), 0.0f)";
            }
            if (op >= 16 && op <= 19) o << in << DstSwizzleAssign("r[" + std::to_string(dst) + "]", val, dswz) << "\n";
            if (pred) o << ind << "}\n";
            return;
        }
        c.tex.insert(slot);
        uint32_t dim = (d2 >> 14) & 3; // 0 = 1D, 1 = 2D, 2 = 3D, 3 = cube
        if (dim == 2) c.tex3d.insert(slot);
        if (dim == 3) c.texcube.insert(slot);
        std::string coord = "r[" + std::to_string(src) + "]";
        std::string uv;
        if (dim == 3)
        {
            // cube: (s, t) in 1..2 and the face index, as the CUBE instruction and the shader's mad leave them -> a direction
            uv = "XCubeDir(float3(" + coord + "." + kComp[sswz & 3] + ", " + coord + "." + kComp[(sswz >> 2) & 3] + ", " + coord + "." + kComp[(sswz >> 4) & 3] + "))";
        }
        else if (dim == 2)
        {
            uv = "float3(" + coord + "." + kComp[sswz & 3] + ", " + coord + "." + kComp[(sswz >> 2) & 3] + ", " + coord + "." + kComp[(sswz >> 4) & 3] + ")";
            if (denorm) uv = "(" + uv + " / XTexSize[" + std::to_string(slot) + "].xyz)";
        }
        else
        {
            uv = dim == 0 ? "float2(" + coord + "." + kComp[sswz & 3] + ", 0.0f)"
                          : "float2(" + coord + "." + kComp[sswz & 3] + ", " + coord + "." + kComp[(sswz >> 2) & 3] + ")";
            if (denorm) uv = "(" + uv + " / XTexSize[" + std::to_string(slot) + "].xy)";
        }
        {
            // offsets (signed 5-bit, in half texels): used by blur and filter kernels
            auto off = [&](int sh) { int v = int((d2 >> sh) & 31); if (v & 16) v -= 32; return v * 0.5f; };
            float ox = off(16), oy = off(21), oz = off(26);
            if (dim != 3 && (ox != 0.0f || oy != 0.0f || (dim == 2 && oz != 0.0f)))
            {
                char b[160];
                // (uv is already normalised here, also for denormalised fetches)
                if (dim == 2) snprintf(b, sizeof(b), " + float3(%g, %g, %g) / XTexSize[%u].xyz", ox, oy, oz, slot);
                else snprintf(b, sizeof(b), " + float2(%g, %g) / XTexSize[%u].xy", ox, dim == 0 ? 0.0f : oy, slot);
                uv = "(" + uv + b + ")";
            }
        }
        { char w[64]; snprintf(w, sizeof(w), " [%08X %08X %08X]", d0, d1, d2);
          o << in << "{ // tfetch r" << dst << " <- tex" << slot << (dim == 2 ? " (3D)" : dim == 3 ? " (cube)" : "") << w << "\n"; }
        // use_computed_lod (word 1 bit 28) with the signed 3.4 fixed-point lod_bias (word 2 bits 2-8); a level of 0
        // otherwise, and always where derivatives aren't available (vertex shaders, shaders still in the pc loop)
        bool computedLod = ((d1 >> 28) & 1) && c.linear && !g_noComputedLod;
        float lodBias = float(int((d2 >> 2) & 0x7F) << 25 >> 25) / 16.0f;
        std::string sample;
        if (computedLod && lodBias != 0.0f) sample = ".SampleBias(S" + std::to_string(slot & 15) + ", " + uv + ", " + std::to_string(lodBias) + "f)";
        else if (computedLod) sample = ".Sample(S" + std::to_string(slot & 15) + ", " + uv + ")";
        else sample = ".SampleLevel(S" + std::to_string(slot & 15) + ", " + uv + ", 0.0f)";
        o << in << "  float4 t = XSwz(T" << slot << sample << ", XTexInfo[" << slot << "].x);\n";
        o << in << "  " << DstSwizzleAssign("r[" + std::to_string(dst) + "]", "t", dswz) << "\n";
        o << in << "}\n";
        if (pred) o << ind << "}\n";
    }

    void EmitExec(Ctx& c, uint32_t address, uint32_t count, uint32_t seq, const std::string& ind)
    {
        for (uint32_t k = 0; k < count; k++)
        {
            uint32_t at = (address + k) * 3;
            if (at + 2 >= c.code.size()) break;
            uint32_t d0 = c.code[at], d1 = c.code[at + 1], d2 = c.code[at + 2];
            if ((seq >> (2 * k)) & 1)
            {
                if ((d0 & 0x1F) == 0) EmitVertexFetch(c, d0, d1, d2, ind);
                else EmitTextureFetch(c, d0, d1, d2, ind);
            }
            else EmitAlu(c, Alu{ d0, d1, d2 }, ind);
        }
    }

    const char* kHelpers = R"(
// Direct3D 9 / Xenos multiplication: a zero operand gives 0 even when the other is Inf or NaN
float4 XMul(float4 a, float4 b) { return (a == 0.0f || b == 0.0f) ? 0.0f : a * b; }
float XMulS(float a, float b) { return (a == 0.0f || b == 0.0f) ? 0.0f : a * b; }
float XDot4(float4 a, float4 b) { float4 m = XMul(a, b); return m.x + m.y + m.z + m.w; }
float XDot3(float3 a, float3 b) { float3 m = XMul(float4(a, 0.0f), float4(b, 0.0f)).xyz; return m.x + m.y + m.z; }
float XDot2(float2 a, float2 b) { float2 m = XMul(float4(a, 0.0f, 0.0f), float4(b, 0.0f, 0.0f)).xy; return m.x + m.y; }
uint XSwap(uint v, uint e)
{
    if (e == 1u) return ((v & 0x00FF00FFu) << 8) | ((v >> 8) & 0x00FF00FFu);
    if (e == 2u) return (v >> 24) | ((v >> 8) & 0xFF00u) | ((v << 8) & 0xFF0000u) | (v << 24);
    if (e == 3u) return (v << 16) | (v >> 16);
    return v;
}
float XNorm(uint v, uint bits, bool sgn, bool integer)
{
    if (sgn)
    {
        int s = int(v << (32u - bits)) >> (32u - bits);
        if (integer) return float(s);
        return max(float(s) / float((1u << (bits - 1u)) - 1u), -1.0f);
    }
    if (integer) return float(v);
    return float(v) / float(bits == 32u ? 4294967295.0f : float((1u << bits) - 1u));
}
float4 XDecode(uint4 w, uint fmt, bool sgn, bool integer)
{
    float4 f = float4(0, 0, 0, 1);
    if (fmt == 6u) { f = float4(XNorm(w.x & 0xFFu, 8u, sgn, integer), XNorm((w.x >> 8) & 0xFFu, 8u, sgn, integer), XNorm((w.x >> 16) & 0xFFu, 8u, sgn, integer), XNorm(w.x >> 24, 8u, sgn, integer)); }
    else if (fmt == 7u) { f = float4(XNorm(w.x & 0x3FFu, 10u, sgn, integer), XNorm((w.x >> 10) & 0x3FFu, 10u, sgn, integer), XNorm((w.x >> 20) & 0x3FFu, 10u, sgn, integer), XNorm(w.x >> 30, 2u, sgn, integer)); }
    else if (fmt == 25u) { f = float4(XNorm(w.x & 0xFFFFu, 16u, sgn, integer), XNorm(w.x >> 16, 16u, sgn, integer), 0, 1); }
    else if (fmt == 26u) { f = float4(XNorm(w.x & 0xFFFFu, 16u, sgn, integer), XNorm(w.x >> 16, 16u, sgn, integer), XNorm(w.y & 0xFFFFu, 16u, sgn, integer), XNorm(w.y >> 16, 16u, sgn, integer)); }
    else if (fmt == 31u) { f = float4(f16tof32(w.x), f16tof32(w.x >> 16), 0, 1); }
    else if (fmt == 32u) { f = float4(f16tof32(w.x), f16tof32(w.x >> 16), f16tof32(w.y), f16tof32(w.y >> 16)); }
    else if (fmt == 33u) { f = float4(XNorm(w.x, 32u, sgn, integer), 0, 0, 1); }
    else if (fmt == 34u) { f = float4(XNorm(w.x, 32u, sgn, integer), XNorm(w.y, 32u, sgn, integer), 0, 1); }
    else if (fmt == 35u) { f = float4(XNorm(w.x, 32u, sgn, integer), XNorm(w.y, 32u, sgn, integer), XNorm(w.z, 32u, sgn, integer), XNorm(w.w, 32u, sgn, integer)); }
    else if (fmt == 36u) { f = float4(asfloat(w.x), 0, 0, 1); }
    else if (fmt == 37u) { f = float4(asfloat(w.x), asfloat(w.y), 0, 1); }
    else if (fmt == 38u) { f = asfloat(w); }
    else if (fmt == 57u) { f = float4(asfloat(w.x), asfloat(w.y), asfloat(w.z), 1); }
    else if (fmt == 16u) { f = float4(float(w.x & 0x3FFu) / 1023.0f, float((w.x >> 10) & 0x7FFu) / 2047.0f, float(w.x >> 21) / 2047.0f, 1); }
    else if (fmt == 17u) { f = float4(float(w.x & 0x7FFu) / 2047.0f, float((w.x >> 11) & 0x7FFu) / 2047.0f, float(w.x >> 22) / 1023.0f, 1); }
    return f;
}
float XSwzC(float4 t, uint c) { return c == 0u ? t.x : c == 1u ? t.y : c == 2u ? t.z : c == 3u ? t.w : c == 4u ? 0.0f : 1.0f; }
float4 XSwz(float4 t, uint s)
{
    // texture fetch constant swizzle: 3 bits per channel, 0-3 = x/y/z/w, 4 = 0, 5 = 1
    // (no local array: FXC fails on some shaders with "invalid access of unbound variable" when one is indexed)
    // bits 12-17: the fetch constant's signed exponent adjust (result * 2^exp)
    int e = int((s >> 12) & 63u); if (e >= 32) e -= 64;
    float4 r = float4(XSwzC(t, s & 7u), XSwzC(t, (s >> 3) & 7u), XSwzC(t, (s >> 6) & 7u), XSwzC(t, (s >> 9) & 7u));
    return e != 0 ? r * exp2(float(e)) : r;
}
// a cube fetch's coordinates (sc/|ma|*0.5+1.5, tc/|ma|*0.5+1.5, face) back to a direction (inverse of XCube)
float3 XCubeDir(float3 c)
{
    float sc = c.x * 2.0f - 3.0f, tc = c.y * 2.0f - 3.0f;
    int f = int(c.z + 0.5f);
    return f == 0 ? float3(1.0f, -tc, -sc) : f == 1 ? float3(-1.0f, -tc, sc) : f == 2 ? float3(sc, 1.0f, tc)
         : f == 3 ? float3(sc, -1.0f, -tc) : f == 4 ? float3(sc, -tc, 1.0f) : float3(-sc, -tc, -1.0f);
}
float4 XCube(float4 a, float4 b)
{
    // a = src.zzxy (as the compiler emits it): face selection and projected coordinates
    float3 v = float3(a.z, a.w, a.x);
    float3 av = abs(v);
    float sc, tc, ma, face;
    if (av.z >= av.x && av.z >= av.y) { ma = v.z; face = v.z < 0 ? 5 : 4; sc = v.z < 0 ? -v.x : v.x; tc = -v.y; }
    else if (av.y >= av.x) { ma = v.y; face = v.y < 0 ? 3 : 2; sc = v.x; tc = v.y < 0 ? -v.z : v.z; }
    else { ma = v.x; face = v.x < 0 ? 1 : 0; sc = v.x < 0 ? v.z : -v.z; tc = -v.y; }
    return float4(tc, sc, 2.0f * ma, face);
}
)";
}

xenos::TranslatedShader xenos::TranslateShader(const std::vector<uint32_t>& code, uint32_t type)
{
    TranslatedShader result;
    Ctx c{ code, type };
    std::ostringstream body;

    // ---- control flow -> switch cases
    struct Cf { uint64_t bits; };
    std::vector<uint64_t> cfs;
    uint32_t firstInstruction = uint32_t(code.size()) / 3;
    for (uint32_t i = 0; i < firstInstruction && i * 3 + 2 < code.size(); i++)
    {
        uint32_t d0 = code[i * 3], d1 = code[i * 3 + 1], d2 = code[i * 3 + 2];
        uint64_t a = uint64_t(d0) | (uint64_t(d1 & 0xFFFF) << 32), b = uint64_t(d1 >> 16) | (uint64_t(d2) << 16);
        for (uint64_t cf : { a, b })
        {
            cfs.push_back(cf);
            uint32_t op = uint32_t(cf >> 44) & 0xF;
            if (op >= 1 && op <= 6 || op == 13 || op == 14)
            {
                uint32_t addr = uint32_t(cf) & 0xFFF;
                if (addr && addr < firstInstruction) firstInstruction = addr;
            }
        }
    }

    if (type == 1 && !g_noComputedLod)
    {
        c.linear = true;
        for (uint32_t i = 0; i < cfs.size(); i++)
        {
            uint32_t op = uint32_t(cfs[i] >> 44) & 0xF;
            if (op >= 7 && op <= 10) c.linear = false;                                   // loops, calls, returns
            if (op == 11 && (uint32_t(cfs[i]) & 0x1FFF) <= i) c.linear = false;          // backward jump
        }
    }
    std::string ind = "      ";
    // where control goes next: "pc = n; break;" in the pc loop, just "pc = n;" in a linear shader
    auto go = [&](int target) { return "pc = " + std::to_string(target) + ";" + (c.linear ? std::string() : std::string(" break;")); };
    for (uint32_t i = 0; i < cfs.size(); i++)
    {
        uint64_t cf = cfs[i];
        uint32_t op = uint32_t(cf >> 44) & 0xF;
        c.o.str(""); c.o.clear();
        if (c.linear) c.o << "    if (pc == " << i << ") {\n";
        else c.o << "    case " << i << ":\n";
        auto boolCond = [&](uint64_t f) {
            uint32_t b = uint32_t(f >> 34) & 0xFF; bool cond = (f >> 42) & 1;
            return std::string("(((B[") + std::to_string(b >> 7) + "][" + std::to_string((b >> 5) & 3) + "] >> " + std::to_string(b & 31) + ") & 1u) == " + (cond ? "1u" : "0u") + ")";
        };
        switch (op)
        {
        case 0: case 12: case 15: // NOP, ALLOC, MARK_VS_FETCH_DONE
            c.o << ind << go(int(i + 1)) << "\n";
            break;
        case 1: case 2: case 3: case 4: case 5: case 6: case 13: case 14:
        {
            uint32_t addr = uint32_t(cf) & 0xFFF, count = uint32_t(cf >> 12) & 7, seq = uint32_t(cf >> 16) & 0xFFF;
            bool end = op == 2 || op == 4 || op == 6 || op == 14;
            std::string cond;
            // 3/4 COND_EXEC and 13/14 COND_EXEC_PRED_CLEAN test a bool constant; 5/6 COND_EXEC_PRED test the predicate
            if (op == 3 || op == 4 || op == 13 || op == 14) cond = boolCond(cf);
            if (op == 5 || op == 6) cond = std::string("(p0 == ") + (((cf >> 42) & 1) ? "true" : "false") + ")";
            std::string in = ind;
            if (!cond.empty()) { c.o << ind << "if (" << cond << ") {\n"; in += "  "; }
            EmitExec(c, addr, count, seq, in);
            if (!cond.empty()) c.o << ind << "}\n";
            c.o << ind << go(end ? -1 : int(i + 1)) << "\n";
            break;
        }
        case 7: // LOOP_START: address = past the loop end, loop id
        {
            uint32_t addr = uint32_t(cf) & 0x1FFF, loop = uint32_t(cf >> 16) & 0x1F;
            c.o << ind << "{ uint lc = L[" << (loop >> 2) << "][" << (loop & 3) << "]; uint cnt = lc & 0xFFu;\n";
            c.o << ind << "  if (cnt == 0u) { pc = " << addr << "; break; }\n";
            c.o << ind << "  ls++; lcount[ls & 3] = cnt; lstep[ls & 3] = int((lc >> 16) & 0xFFu) << 24 >> 24; laL[ls & 3] = aL; aL = int((lc >> 8) & 0xFFu); }\n";
            c.o << ind << "pc = " << i + 1 << "; break;\n";
            break;
        }
        case 8: // LOOP_END: address = first instruction of the loop body
        {
            uint32_t addr = uint32_t(cf) & 0x1FFF;
            c.o << ind << "lcount[ls & 3]--; aL += lstep[ls & 3];\n";
            c.o << ind << "if (lcount[ls & 3] > 0u) { pc = " << addr << "; break; }\n";
            c.o << ind << "aL = laL[ls & 3]; ls--;\n";
            c.o << ind << "pc = " << i + 1 << "; break;\n";
            break;
        }
        case 9: case 11: // COND_CALL, COND_JMP
        {
            uint32_t addr = uint32_t(cf) & 0x1FFF;
            // word 0: address (13 bits), is_unconditional (bit 13), is_predicated (bit 14); bool address / condition in word 1
            bool uncond = (cf >> 13) & 1, predicated = (cf >> 14) & 1;
            std::string cond = uncond ? "true" : predicated ? std::string("(p0 == ") + (((cf >> 42) & 1) ? "true" : "false") + ")" : boolCond(cf);
            if (op == 9) c.o << ind << "if (" << cond << ") { cs++; cstack[cs & 3] = " << i + 1 << "; pc = " << addr << "; break; }\n";
            else if (c.linear) c.o << ind << "if (" << cond << ") pc = " << addr << "; else pc = " << i + 1 << ";\n";
            else c.o << ind << "if (" << cond << ") { pc = " << addr << "; break; }\n";
            if (!c.linear) c.o << ind << "pc = " << i + 1 << "; break;\n";
            break;
        }
        case 10: // RETURN
            c.o << ind << "if (cs >= 0) { pc = cstack[cs & 3]; cs--; } else pc = -1; break;\n";
            break;
        default:
            c.o << ind << go(int(i + 1)) << "\n";
        }
        if (c.linear) c.o << "    }\n";
        body << c.o.str();
        // stop after the last exec_end that isn't jumped over (conservative: keep all cases)
    }

    // ---- assemble
    std::ostringstream h;
    h << "// generated from Xenos " << (type ? "pixel" : "vertex") << " shader microcode\n";
    h << "cbuffer XenosConstants : register(b0) { float4 C[512]; uint4 B[2]; uint4 L[8]; };\n";
    h << "cbuffer XenosSystem : register(b1) { float4 XViewport; float4 XDepth; float4 XTarget; uint4 XVFetch[96]; float4 XTexSize[32]; uint4 XTexInfo[32]; float4 XClampLo[4]; float4 XClampHi[4]; float4 XPGen; };\n";
    for (uint32_t s : c.tex) h << (c.tex3d.count(s) ? "Texture3D<float4> T" : c.texcube.count(s) ? "TextureCube<float4> T" : "Texture2D<float4> T") << s << " : register(t" << 16 + s << ");\n";
    { std::set<uint32_t> samplers; for (uint32_t s : c.tex) samplers.insert(s & 15);
      for (uint32_t s : samplers) h << "SamplerState S" << s << " : register(s" << s << ");\n"; }
    // vertex buffers: one per fetch constant, slot index = position in the sorted list
    {
        uint32_t k = 0;
        for (uint32_t s : c.vfetch)
        {
            h << "ByteAddressBuffer VB" << s << " : register(t" << k << ");\n";
            k++;
        }
    }
    h << kHelpers;
    {
        uint32_t k = 0;
        for (uint32_t s : c.vfetch)
        {
            h << "float4 XFetch_" << s << "(uint addr, uint fmt, bool sgn, bool integer)\n{\n";
            h << "  uint e = XVFetch[" << k << "].x;\n";
            h << "  uint4 w = uint4(XSwap(VB" << s << ".Load(addr), e), XSwap(VB" << s << ".Load(addr + 4u), e), XSwap(VB" << s
              << ".Load(addr + 8u), e), XSwap(VB" << s << ".Load(addr + 12u), e));\n";
            h << "  return XDecode(w, fmt, sgn, integer);\n}\n";
            if (c.packedFetch.count(s)) h << "uint XRaw_" << s << "(uint addr) { return XSwap(VB" << s << ".Load(addr), XVFetch[" << k << "].x); }\n";
            k++;
        }
    }
    h << "float XMulPrev2(float a, float b, float p) { return (p == -3.402823466e+38f || isinf(p) || isnan(p) || isinf(b) || isnan(b) || b <= 0.0f) ? -3.402823466e+38f : a * p; }\n";
    h << "float XRcpFF(float a) { float r = 1.0f / a; return isinf(r) ? 0.0f : r; }\n";
    h << "float XRsqFF(float a) { float r = rsqrt(a); return isinf(r) ? 0.0f : r; }\n";
    h << "static bool p0;\n";
    h << "float XPset(bool c) { p0 = c; return c ? 0.0f : 1.0f; }\n";
    h << "float XPsetInv(float a) { p0 = a == 1.0f; return a == 0.0f ? 1.0f : (a == 1.0f ? 0.0f : a); }\n";
    h << "float XPsetPop(float a) { float r = a - 1.0f; p0 = r <= 0.0f; return r <= 0.0f ? 0.0f : r; }\n";
    h << "float XPsetClr() { p0 = false; return 3.402823466e+38f; }\n";
    h << "float XPsetRestore(float a) { p0 = a == 0.0f; return a; }\n";
    h << "float4 XPredPush(float4 a, float4 b, int k) { bool c = k == 0 ? (a.w == 0.0f && b.w == 0.0f) : k == 1 ? (a.w != 0.0f && b.w == 0.0f) : k == 2 ? (a.w > 0.0f && b.w == 0.0f) : (a.w >= 0.0f && b.w == 0.0f); p0 = c; return (a.x == 0.0f && b.x == 0.0f) ? (0.0f).xxxx : (a.x + 1.0f).xxxx; }\n";

    // registers as a static global: FXC tracks initialisation of a local array poorly through the big pc switch
    // and rejects some shaders with "variable 'r' used without having been completely initialized"
    h << "static float4 r[64];\n";
    if (c.memexport)
    {
        // memory export: each eM write is appended to a host buffer (eA, data, element) and written to guest memory after the draw
        h << "RWByteAddressBuffer XExp : register(u4);\n";
        h << "static float4 eA = (0.0f).xxxx; static float4 eM[5];\n";
        h << "void XExport(uint k) { uint i; XExp.InterlockedAdd(0, 1u, i); if (i < 262000u) { uint o = 64u + i * 48u; XExp.Store4(o, asuint(eA)); XExp.Store4(o + 16u, asuint(eM[k])); XExp.Store(o + 32u, k); } }\n";
    }
    if (type == 0)
    {
        h << "struct XVSOut { float4 pos : SV_Position; float4 t[16] : TEXCOORD0; float4 pts : PSIZE0; };\n";
        h << "XVSOut main(uint vertexId : SV_VertexID)\n{\n";
        h << "  [unroll] for (int i = 0; i < 64; i++) r[i] = (0.0f).xxxx;\n";
        h << "  r[0].x = float(vertexId);\n";
        h << "  float4 oPos = float4(0, 0, 0, 1); float4 oT[16]; [unroll] for (int j = 0; j < 16; j++) oT[j] = (0.0f).xxxx; float4 oPts = (0.0f).xxxx; float4 oDummy = (0.0f).xxxx;\n";
    }
    else
    {
        h << "struct XPSIn { float4 pos : SV_Position; float4 t[16] : TEXCOORD0; float4 pts : PSIZE0; bool face : SV_IsFrontFace; };\n";
        // a shader that exports depth (oDepth, export register 61) must write SV_Depth: NCAA restores the scene depth from its
        // resolved 24_8 copy this way in the tonemap pass, and every later ground decal (first-down line, routes, kick arrow)
        // is depth tested against it
        h << "struct XPSOut { float4 c0 : SV_Target0; float4 c1 : SV_Target1; float4 c2 : SV_Target2; float4 c3 : SV_Target3;"
          << (c.depth ? " float depth : SV_Depth;" : "") << " };\n";
        h << "XPSOut main(XPSIn input)\n{\n";
        h << "  [unroll] for (int i2 = 0; i2 < 64; i2++) r[i2] = (0.0f).xxxx;\n";
        // interpolants written one by one: with a loop FXC sometimes reports r "used without having been completely initialized"
        for (int i = 0; i < 16; i++) h << "  r[" << i << "] = input.t[" << i << "];\n";
        // SQ_PROGRAM_CNTL.param_gen: the interpolator SQ_CONTEXT_MISC.param_gen_pos gets the pixel parameters instead:
        // XY = position on screen (sign of X = back face, sign of Y = point), ZW = point sprite coordinate
        h << "  { int pg = int(XPGen.x); float2 sp = input.pos.xy - XPGen.y;\n";
        h << "    [unroll] for (int k = 0; k < 16; k++) if (k == pg) r[k] = float4(input.face ? sp.x : -sp.x, XPGen.z != 0.0f ? -sp.y : sp.y, input.pts.z, input.pts.w); }\n";
        h << "  float4 oC[4]; [unroll] for (int j = 0; j < 4; j++) oC[j] = (0.0f).xxxx; float4 oDepth4 = (0.0f).xxxx; float4 oDummy = (0.0f).xxxx;\n";
    }
    h << "  float ps = 0.0f; int a0 = 0; int aL = 0; p0 = false;\n";
    h << "  uint lcount[4]; int lstep[4]; int laL[4]; int ls = -1; int cstack[4]; int cs = -1;\n";
    h << "  [unroll] for (int q = 0; q < 4; q++) { lcount[q] = 0u; lstep[q] = 0; laL[q] = 0; cstack[q] = 0; }\n";
    h << "  int pc = 0;\n";
    if (c.linear) h << body.str(); // (control only moves forward: each block runs at most once, in order)
    else
    {
        h << "  [loop] for (int guard = 0; guard < 65536 && pc >= 0; guard++)\n  {\n";
        h << "    [forcecase] switch (pc)\n    {\n";
        h << body.str();
        h << "    default: pc = -1; break;\n    }\n  }\n";
    }
    if (type == 0)
    {
        // Xenos viewport transform (PA_CL_VTE_CNTL), mapped onto the host render target
        h << "  XVSOut o;\n";
        h << "  float w = XDepth.z != 0.0f ? 1.0f : oPos.w;\n";
        h << "  float2 sxy = (XDepth.z != 0.0f ? oPos.xy : oPos.xy / w) * XViewport.xy + XViewport.zw;\n";
        // The console rounds vertices to 1/16 pixel (PA_SU_VTX_CNTL: round to even, quantisation mode 0); Direct3D keeps 1/256.
        // Menu pieces whose edges differ by less than that (814.473 and 814.520) left a one-pixel gap. The menus are
        // drawn through a perspective camera (w = 537), so this cannot be limited to flat drawing. Not behind the camera.
        h << "  if (w > 0.0f) sxy = round(sxy * 16.0f) / 16.0f;\n";
        h << "  float sz = (XDepth.w != 0.0f ? oPos.z : oPos.z / w) * XDepth.x + XDepth.y;\n";
        h << "  float2 ndc = sxy * XTarget.xy + float2(-1.0f, 1.0f);\n";
        // geometry placed exactly on the far plane (z = w, e.g. the sky dome's .xyww position) must not be clipped by the
        // rounding of (z / w) * w: snap depths within rounding of 0 or 1 onto the plane, else whole sky triangles vanish
        // and the clear colour shows through as flat grey boxes
        h << "  float zc = sz * w; if (abs(sz - 1.0f) < 1e-5f) zc = w; else if (abs(sz) < 1e-7f) zc = 0.0f;\n";
        h << "  o.pos = float4(ndc * w, zc, w);\n";
        h << "  [unroll] for (int k = 0; k < 16; k++) o.t[k] = oT[k];\n";
        h << "  o.pts = float4(oPts.x, 0.0f, 0.0f, 0.0f);\n  return o;\n}\n";
    }
    else
    {
        h << "  XPSOut o; o.c0 = oC[0]; o.c1 = oC[1]; o.c2 = oC[2]; o.c3 = oC[3];\n";
        if (c.depth) h << "  o.depth = saturate(oDepth4.x);\n";
        // the render target format limits what is stored (8-bit and 10-bit unorm to 0-1, 7e3 float to 0-31.875); the host
        // targets are 16-bit float, so clamp here as the hardware does (also turns NaN into a finite value)
        h << "  o.c0 = clamp(o.c0, XClampLo[0], XClampHi[0]); o.c1 = clamp(o.c1, XClampLo[1], XClampHi[1]);\n";
        h << "  o.c2 = clamp(o.c2, XClampLo[2], XClampHi[2]); o.c3 = clamp(o.c3, XClampLo[3], XClampHi[3]);\n";
        // alpha test (RB_COLORCONTROL): XTarget.z = reference, XTarget.w = function (0-7), 8 = disabled
        h << "  { float a = o.c0.w, ref = XTarget.z; uint f = uint(XTarget.w);\n";
        h << "    bool aok = f == 0u ? false : f == 1u ? a < ref : f == 2u ? a == ref : f == 3u ? a <= ref : f == 4u ? a > ref : f == 5u ? a != ref : f == 6u ? a >= ref : true;\n";
        h << "    if (!aok) discard; }\n";
        h << "  return o;\n}\n";
    }
    result.hlsl = h.str();
    result.textureSlots.assign(c.tex.begin(), c.tex.end());
    result.texture3dSlots.assign(c.tex3d.begin(), c.tex3d.end());
    result.textureCubeSlots.assign(c.texcube.begin(), c.texcube.end());
    result.firstFetchSlot = c.firstFetchSlot; result.firstFetchStride = c.firstFetchStride;
    result.firstFetchOffset = c.firstFetchOffset; result.firstFetchFormat = c.firstFetchFormat;
    result.vertexFetchSlots.assign(c.vfetch.begin(), c.vfetch.end());
    result.writesDepth = c.depth;
    result.usesKill = c.kill;
    result.colorTargets = c.colors;
    result.memexport = c.memexport;
    result.constantBlocks = c.blocks;
    result.ok = true;
    return result;
}

namespace xenos
{
    void SetLegacyMultiply(bool on) { g_legacyMul = on; }
    void SetComputedLod(bool on) { g_noComputedLod = !on; }
}
