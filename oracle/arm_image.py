"""Loads the original PitchLab Pro ARM32 shared library into Unicorn and lets Python call
its functions (AAPCS, softfp). Imported library functions are replaced by Python stubs.

The original binary is read from the decomp folder (never copied into this repository) and
checked against its SHA-1.
"""

import hashlib
import math
import struct

from unicorn import Uc, UC_ARCH_ARM, UC_MODE_ARM, UC_HOOK_CODE, UC_HOOK_MEM_UNMAPPED
from unicorn import arm_const as arm

ORIGINAL_SHA1_PREFIX = "502188b0"

BASE = 0x10000000          # load address of the library
STUBS = 0x30000000         # one 4-byte "bx lr" per imported symbol
HEAP = 0x40000000
HEAP_SIZE = 0x08000000     # 128 MiB bump heap
STACK = 0x60000000
STACK_SIZE = 0x00400000
STOP = 0x70000000          # return address that ends a call

BX_LR = struct.pack("<I", 0xE12FFF1E)

R_ARM_ABS32, R_ARM_GLOB_DAT, R_ARM_JUMP_SLOT, R_ARM_RELATIVE = 2, 21, 22, 23


def f32_bits(x):
    return struct.unpack("<I", struct.pack("<f", x))[0]


def bits_f32(v):
    return struct.unpack("<f", struct.pack("<I", v & 0xFFFFFFFF))[0]


def f64_words(x):
    lo, hi = struct.unpack("<II", struct.pack("<d", x))
    return lo, hi


def words_f64(lo, hi):
    return struct.unpack("<d", struct.pack("<II", lo & 0xFFFFFFFF, hi & 0xFFFFFFFF))[0]


class ArmImage:
    def __init__(self, path):
        data = open(path, "rb").read()
        digest = hashlib.sha1(data).hexdigest()
        if not digest.startswith(ORIGINAL_SHA1_PREFIX):
            raise SystemExit(f"unexpected library SHA-1 {digest}")
        self.data = data
        self.uc = Uc(UC_ARCH_ARM, UC_MODE_ARM)
        self.heap_next = HEAP
        self.stub_by_name = {}
        self.stub_handlers = {}
        self.calls = {}
        self.missing = set()
        self.now_ms = 0
        self._load()
        self.uc.mem_map(HEAP, HEAP_SIZE)
        self.uc.mem_map(STACK, STACK_SIZE)
        self.uc.mem_map(STOP, 0x1000)
        self.uc.hook_add(UC_HOOK_CODE, self._stub_hook, begin=STUBS, end=STUBS + 0x100000)
        self.uc.hook_add(UC_HOOK_MEM_UNMAPPED, self._unmapped)
        self._install_default_stubs()

    # ---------------- ELF loading ----------------
    def _load(self):
        d = self.data
        e_phoff, = struct.unpack_from("<I", d, 0x1C)
        e_phentsize, e_phnum = struct.unpack_from("<HH", d, 0x2A)
        loads, dynamic = [], None
        for i in range(e_phnum):
            p_type, p_offset, p_vaddr, _, p_filesz, p_memsz, _, _ = struct.unpack_from(
                "<8I", d, e_phoff + i * e_phentsize)
            if p_type == 1:
                loads.append((p_offset, p_vaddr, p_filesz, p_memsz))
            elif p_type == 2:
                dynamic = (p_offset, p_filesz, p_vaddr)
        top = max(v + m for _, v, _, m in loads)
        self.uc.mem_map(BASE, (top + 0xFFFF) & ~0xFFFF)
        for off, vaddr, filesz, _ in loads:
            self.uc.mem_write(BASE + vaddr, d[off:off + filesz])
        self.load_ranges = loads

        dyn = {}
        off, size, _ = dynamic
        for i in range(0, size, 8):
            tag, val = struct.unpack_from("<iI", d, off + i)
            if tag == 0:
                break
            dyn.setdefault(tag, val)
        self.symtab = self._file_offset(dyn[6])
        self.strtab = self._file_offset(dyn[5])
        relocations = []
        if 17 in dyn:   # DT_REL / DT_RELSZ
            relocations.append((dyn[17], dyn[18]))
        if 23 in dyn:   # DT_JMPREL / DT_PLTRELSZ
            relocations.append((dyn[23], dyn[2]))
        self.stub_count = 0
        self.uc.mem_map(STUBS, 0x100000)
        for start, size in relocations:
            base = self._file_offset(start)
            for i in range(0, size, 8):
                r_offset, r_info = struct.unpack_from("<II", d, base + i)
                self._relocate(r_offset, r_info >> 8, r_info & 0xFF)

    def _file_offset(self, vaddr):
        for off, start, filesz, _ in self.load_ranges:
            if start <= vaddr < start + filesz:
                return vaddr - start + off
        raise ValueError(hex(vaddr))

    def _symbol(self, index):
        name_off, value, _, _, _, shndx = struct.unpack_from("<IIIBBH", self.data,
                                                            self.symtab + index * 16)
        end = self.data.index(b"\0", self.strtab + name_off)
        return self.data[self.strtab + name_off:end].decode(), value, shndx

    def _stub_address(self, name):
        if name not in self.stub_by_name:
            address = STUBS + 4 * len(self.stub_by_name)
            self.uc.mem_write(address, BX_LR)
            self.stub_by_name[name] = address
        return self.stub_by_name[name]

    def _relocate(self, r_offset, sym_index, r_type):
        place = BASE + r_offset
        current, = struct.unpack("<I", self.uc.mem_read(place, 4))
        if r_type == R_ARM_RELATIVE:
            value = current + BASE
        elif r_type in (R_ARM_GLOB_DAT, R_ARM_JUMP_SLOT, R_ARM_ABS32):
            name, value, shndx = self._symbol(sym_index)
            target = BASE + value if shndx != 0 else self._stub_address(name)
            value = target + (current if r_type == R_ARM_ABS32 else 0)
        else:
            return
        self.uc.mem_write(place, struct.pack("<I", value & 0xFFFFFFFF))

    # ---------------- memory helpers ----------------
    def alloc(self, size, align=16):
        address = (self.heap_next + align - 1) & ~(align - 1)
        self.heap_next = address + max(size, 1)
        if self.heap_next > HEAP + HEAP_SIZE:
            raise MemoryError("oracle heap exhausted")
        self.uc.mem_write(address, b"\0" * max(size, 1))
        return address

    def read(self, address, size):
        return bytes(self.uc.mem_read(address, size))

    def write(self, address, data):
        self.uc.mem_write(address, bytes(data))

    def u32(self, address):
        return struct.unpack("<I", self.read(address, 4))[0]

    def put_u32(self, address, value):
        self.write(address, struct.pack("<I", value & 0xFFFFFFFF))

    def vector(self, address, fmt):
        """Reads a std::vector (begin, end, capacity) of elements in struct format `fmt`."""
        begin, end = self.u32(address), self.u32(address + 4)
        size = struct.calcsize(fmt)
        count = (end - begin) // size if end >= begin else 0
        if count == 0:
            return []
        return list(struct.unpack(f"<{count}{fmt}", self.read(begin, count * size)))

    def make_vector(self, address, fmt, values):
        """Writes a std::vector object at `address` holding `values`."""
        payload = struct.pack(f"<{len(values)}{fmt}", *values)
        begin = self.alloc(len(payload))
        self.write(begin, payload)
        self.put_u32(address, begin)
        self.put_u32(address + 4, begin + len(payload))
        self.put_u32(address + 8, begin + len(payload))
        return begin

    # ---------------- calling ----------------
    def call(self, vaddr, *args, max_instructions=0):
        """Calls the function at library address `vaddr` with up to 4 register words
        followed by stack words. Returns (r0, r1)."""
        uc = self.uc
        sp = STACK + STACK_SIZE - 0x1000
        stack_args = list(args[4:])
        sp -= 4 * len(stack_args)
        sp &= ~7
        for i, word in enumerate(stack_args):
            self.put_u32(sp + 4 * i, word)
        regs = [arm.UC_ARM_REG_R0, arm.UC_ARM_REG_R1, arm.UC_ARM_REG_R2, arm.UC_ARM_REG_R3]
        for i, word in enumerate(args[:4]):
            uc.reg_write(regs[i], word & 0xFFFFFFFF)
        uc.reg_write(arm.UC_ARM_REG_SP, sp)
        uc.reg_write(arm.UC_ARM_REG_LR, STOP)
        # Enable VFP/NEON (CPACR full access, FPEXC.EN).
        uc.reg_write(arm.UC_ARM_REG_C1_C0_2, uc.reg_read(arm.UC_ARM_REG_C1_C0_2) | (0xF << 20))
        uc.reg_write(arm.UC_ARM_REG_FPEXC, 0x40000000)
        start = BASE + vaddr
        thumb = start & 1
        uc.emu_start(start, STOP, count=max_instructions)
        return uc.reg_read(arm.UC_ARM_REG_R0), uc.reg_read(arm.UC_ARM_REG_R1)

    # ---------------- stubs ----------------
    def stub(self, name):
        """Decorator: registers a Python implementation for an imported symbol."""
        def register(fn):
            self.stub_handlers[name] = fn
            return fn
        return register

    def _args(self, n):
        regs = [arm.UC_ARM_REG_R0, arm.UC_ARM_REG_R1, arm.UC_ARM_REG_R2, arm.UC_ARM_REG_R3]
        values = [self.uc.reg_read(r) for r in regs]
        if n > 4:
            sp = self.uc.reg_read(arm.UC_ARM_REG_SP)
            values += [self.u32(sp + 4 * i) for i in range(n - 4)]
        return values[:n]

    def _ret(self, r0=0, r1=None):
        self.uc.reg_write(arm.UC_ARM_REG_R0, r0 & 0xFFFFFFFF)
        if r1 is not None:
            self.uc.reg_write(arm.UC_ARM_REG_R1, r1 & 0xFFFFFFFF)

    def _stub_hook(self, uc, address, size, user):
        name = next((n for n, a in self.stub_by_name.items() if a == address), None)
        if name is None:
            return
        self.calls[name] = self.calls.get(name, 0) + 1
        handler = self.stub_handlers.get(name)
        if handler is None:
            self.missing.add(name)
            uc.emu_stop()
            raise RuntimeError(f"call to unstubbed import {name}")
        handler()

    def _unmapped(self, uc, access, address, size, value, user):
        pc = uc.reg_read(arm.UC_ARM_REG_PC)
        print(f"unmapped access {access} at {address:#x} (pc {pc:#x}, lib {pc - BASE:#x})")
        return False

    def _install_default_stubs(self):
        def a(n):
            return self._args(n)

        def d1():
            r = a(2)
            return words_f64(r[0], r[1])

        def d2():
            r = a(4)
            return words_f64(r[0], r[1]), words_f64(r[2], r[3])

        def ret_d(x):
            lo, hi = f64_words(x)
            self._ret(lo, hi)

        def ret_f(x):
            self._ret(f32_bits(x))

        def f1():
            return bits_f32(a(1)[0])

        h = self.stub_handlers
        # Memory
        h["_Znwj"] = h["_Znaj"] = h["malloc"] = lambda: self._ret(self.alloc(a(1)[0]))
        h["calloc"] = lambda: self._ret(self.alloc(a(2)[0] * a(2)[1]))
        h["_ZdlPv"] = h["_ZdaPv"] = h["free"] = lambda: self._ret(0)

        def memset():
            dst, value, n = a(3)
            if n:
                self.write(dst, bytes([value & 0xFF]) * n)
            self._ret(dst)

        def memcpy():
            dst, src, n = a(3)
            if n:
                self.write(dst, self.read(src, n))
            self._ret(dst)

        def aeabi_memset():  # __aeabi_memset(dest, n, c)
            dst, n, value = a(3)
            if n:
                self.write(dst, bytes([value & 0xFF]) * n)
            self._ret(dst)

        def aeabi_memclr():
            dst, n = a(2)
            if n:
                self.write(dst, b"\0" * n)
            self._ret(dst)

        h["memset"] = memset
        h["memcpy"] = h["memmove"] = h["__aeabi_memcpy"] = h["__aeabi_memmove"] = memcpy
        h["__aeabi_memcpy4"] = h["__aeabi_memcpy8"] = memcpy
        h["__aeabi_memset"] = aeabi_memset
        h["__aeabi_memclr"] = h["__aeabi_memclr4"] = h["__aeabi_memclr8"] = aeabi_memclr
        # libm, double (softfp: r0:r1, r2:r3)
        for name, fn in (("exp", math.exp), ("log", math.log), ("log10", math.log10),
                         ("sqrt", math.sqrt), ("floor", math.floor), ("ceil", math.ceil),
                         ("sin", math.sin), ("cos", math.cos), ("atan", math.atan),
                         ("log2", math.log2), ("fabs", math.fabs)):
            h[name] = (lambda f: lambda: ret_d(float(f(d1()))))(fn)
        h["pow"] = lambda: ret_d(math.pow(*d2()))
        h["atan2"] = lambda: ret_d(math.atan2(*d2()))
        h["fmod"] = lambda: ret_d(math.fmod(*d2()))
        # libm, float
        for name, fn in (("expf", math.exp), ("logf", math.log), ("log10f", math.log10),
                         ("sqrtf", math.sqrt), ("floorf", math.floor), ("ceilf", math.ceil),
                         ("sinf", math.sin), ("cosf", math.cos), ("log2f", math.log2)):
            h[name] = (lambda f: lambda: ret_f(struct.unpack(
                "<f", struct.pack("<f", float(f(f1()))))[0]))(fn)
        h["powf"] = lambda: ret_f(math.pow(bits_f32(a(2)[0]), bits_f32(a(2)[1])))
        h["fmodf"] = lambda: ret_f(math.fmod(bits_f32(a(2)[0]), bits_f32(a(2)[1])))
        h["atan2f"] = lambda: ret_f(math.atan2(bits_f32(a(2)[0]), bits_f32(a(2)[1])))
        h["atanf"] = lambda: ret_f(math.atan(f1()))

        def roundf():  # C roundf: halfway cases away from zero
            x = f1()
            ret_f(math.copysign(math.floor(abs(x) + 0.5), x))
        h["roundf"] = roundf
        # Threading primitives: the oracle is single-threaded.
        for name in ("pthread_mutex_lock", "pthread_mutex_unlock", "pthread_mutex_init",
                     "pthread_mutex_destroy", "pthread_mutexattr_init",
                     "pthread_mutexattr_settype", "sem_init", "sem_post", "sem_destroy"):
            h[name] = lambda: self._ret(0)
        errno_cell = self.alloc(4)
        h["__errno"] = lambda: self._ret(errno_cell)
        # Time
        def gettimeofday():
            tv = a(1)[0]
            ms = int(self.now_ms)
            self.put_u32(tv, ms // 1000)
            self.put_u32(tv + 4, (ms % 1000) * 1000)
            self._ret(0)
        h["gettimeofday"] = gettimeofday
        # C++ runtime bits that are harmless to ignore here
        h["__cxa_atexit"] = h["atexit"] = lambda: self._ret(0)
        h["__cxa_guard_acquire"] = lambda: self._guard_acquire()
        h["__cxa_guard_release"] = lambda: self._ret(0)
        h["__stack_chk_fail"] = lambda: (_ for _ in ()).throw(RuntimeError("stack check"))
        h["abort"] = lambda: (_ for _ in ()).throw(RuntimeError("abort"))

    def hook_function(self, vaddr, handler):
        """Replaces the library-internal function at `vaddr` with a Python handler. The handler
        reads arguments with args() and sets the result with ret(); control returns to LR."""
        def run(uc, address, size, user):
            handler()
            uc.reg_write(arm.UC_ARM_REG_PC, uc.reg_read(arm.UC_ARM_REG_LR))
        self.uc.hook_add(UC_HOOK_CODE, run, begin=BASE + vaddr, end=BASE + vaddr)

    def args(self, n):
        return self._args(n)

    def ret(self, r0=0, r1=None):
        self._ret(r0, r1)

    def _guard_acquire(self):
        guard = self._args(1)[0]
        first = self.u32(guard) & 1 == 0
        if first:
            self.put_u32(guard, 1)
        self._ret(1 if first else 0)
