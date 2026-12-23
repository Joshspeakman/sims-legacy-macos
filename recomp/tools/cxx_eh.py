"""Visual C++ C++-exception tables (FuncInfo magic 0x19930520-0x19930522: Visual C++ 5 to 2022, 32-bit).

A function with try/catch or with destructors to run on unwind registers an SEH frame whose handler is a stub
"mov eax, FuncInfo; jmp __CxxFrameHandler" (after a check of the stack cookies in /GS builds). The C runtime's frame handler calls the function's catch blocks and unwind
actions as funclets (_CallSettingFrame: "call eax" with the function's ebp), and a catch block that does not rethrow
returns the address where its function goes on (_JumpToContinuation: esp and ebp restored, "jmp eax").

For the recompiler: the funclets are functions of their own (analyze.py seeds them), and every continuation address is
a landing pad of the function that owns the stub (lift.py: like an __except block, it registers a setjmp pad at its
"mov fs:[0], esp"; runtime rt_call longjmps there). Images without such tables are not affected."""
import struct

MAGICS = (0x19930520, 0x19930521, 0x19930522)

def stub_entry(b, k):
    """Where the stub whose "mov eax, FuncInfo" is at b[k] starts: a /GS build (The Sims Legacy Collection) checks the
    frame's cookies first: mov edx, [esp + 8]; lea eax, [edx + n]; then once or twice mov ecx, [edx - m]; xor ecx, eax;
    call __security_check_cookie."""
    for s in range(k - 17, max(-1, k - 48), -1):
        if b[s:s + 5] != b'\x8b\x54\x24\x08\x8d' or b[s + 5] not in (0x42, 0x82): continue
        p = s + (7 if b[s + 5] == 0x42 else 10)
        while p < k and b[p] == 0x8b and b[p + 1] in (0x4a, 0x8a):
            p += 3 if b[p + 1] == 0x4a else 6
            if b[p:p + 3] != b'\x33\xc8\xe8': break
            p += 7
        if p == k: return s - 2 if b[max(0, s - 2):s] == b'\x90\x90' else s      # (Visual C++ 2022 starts it with two nops)
    return k

def cxx_tables(pe, lo, hi):
    """{stub address: {'funcinfo', 'catches': [funclet...], 'unwinds': [funclet...]}} for every C++ EH stub in the
    image's executable sections. A stub ends in B8 <FuncInfo> E9 <rel32>, with a FuncInfo whose magic and tables check
    out."""
    out = {}
    def ok_code(v): return lo <= v < hi
    for name, sva, vs, ra, rs, fl in pe.sections:
        if not fl & 0x20000000: continue
        b = pe.bytes_at(sva, min(vs, rs) if rs else vs)
        k = b.find(b'\xb8')
        while 0 <= k <= len(b) - 10:
            if b[k + 5] == 0xe9:
                fi = struct.unpack_from('<I', b, k + 1)[0]
                t = parse_funcinfo(pe, fi, ok_code)
                if t is not None: out[sva + stub_entry(b, k)] = t
            k = b.find(b'\xb8', k + 1)
    return out

def parse_funcinfo(pe, fi, ok_code):
    h = pe.bytes_at(fi, 28)
    if len(h) < 20: return None
    magic, maxstate, punwind, ntry, ptry = struct.unpack_from('<5I', h)
    if magic not in MAGICS or maxstate > 4096 or ntry > 1024: return None
    unwinds, catches = [], []
    for s in range(maxstate):
        e = pe.bytes_at(punwind + 8 * s, 8)
        if len(e) < 8: return None
        to, action = struct.unpack('<iI', e)
        if not -1 <= to < maxstate: return None
        if action:
            if not ok_code(action): return None
            unwinds.append(action)
    for t in range(ntry):
        e = pe.bytes_at(ptry + 20 * t, 20)
        if len(e) < 20: return None
        tlo, thi, chi, nc, ph = struct.unpack('<5I', e)
        if nc > 64: return None
        for c in range(nc):
            he = pe.bytes_at(ph + 16 * c, 16)
            if len(he) < 16: return None
            adj, ptype, disp, addr = struct.unpack('<4I', he)
            if not ok_code(addr): return None
            catches.append(addr)
    return {'funcinfo': fi, 'catches': sorted(set(catches)), 'unwinds': sorted(set(unwinds))}

def continuations(insns, lo, hi):
    """Continuation addresses a catch funclet returns: "mov eax, <code address>" right before a "ret" (insns: the
    funclet's decoded instructions by address, capstone)."""
    out = set()
    for va, i in insns.items():
        if i.mnemonic not in ('ret', 'repz ret'): continue
        for p in insns.values():
            if p.address + p.size == va and p.mnemonic == 'mov' and p.op_str.startswith('eax, 0x'):
                try: v = int(p.op_str[5:], 16)
                except ValueError: continue
                if lo <= v < hi: out.add(v)
    return sorted(out)
