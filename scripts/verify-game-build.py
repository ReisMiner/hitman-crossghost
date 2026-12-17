#!/usr/bin/env python3
"""Verify a kKnownBuilds entry against explicitly supplied, offline x64 game PE files.

Usage: python scripts/verify-game-build.py --epic PATH --steam PATH
Either storefront may be omitted. Each file's SHA-256 selects its entry in
kKnownBuilds (src/epic/epic_offsets.h, src/steam/steam_offsets.h); every field
of the entry is checked by its FieldKind. This is independent of the C++
signature scanner, which produced the entry. Nothing is executed, patched, or
discovered automatically. A successful code-start check establishes structural plausibility,
not the semantic identity of an unhooked helper. Runtime-only object fields and
initialized backend configuration cannot be verified from an installed image.
"""

import argparse
import ast
import bisect
import hashlib
import importlib.util
from pathlib import Path
import re
import struct
import sys


ROOT = Path(__file__).resolve().parent.parent
_spec = importlib.util.spec_from_file_location("inspect_pe", Path(__file__).with_name("inspect-pe.py"))
_inspect_pe = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(_inspect_pe)


def require(condition, message):
    if not condition:
        raise ValueError(message)


def source(path):
    # Preserve strings (notably URLs), while removing C++ comments.
    return re.sub(r'"(?:\\.|[^"\\])*"|//[^\n]*|/\*.*?\*/',
                  lambda m: m[0] if m[0].startswith('"') else " ",
                  path.read_text(encoding="utf-8"), flags=re.S)


def number(text):
    text = text.strip()
    require(re.fullmatch(r"(?:0[xX][0-9a-fA-F]+|[0-9]+)", text),
            f"unsupported integer expression: {text!r}")
    return int(text, 16 if text.lower().startswith("0x") else 10)


def balanced(text, start):
    """Index just past the brace group that opens at text[start]."""
    require(text[start] == "{", "expected {")
    depth = 0
    for index in range(start, len(text)):
        if text[index] == "{":
            depth += 1
        elif text[index] == "}":
            depth -= 1
            if depth == 0:
                return index + 1
    raise ValueError("unbalanced braces")


def designated(body):
    """Dotted field name -> value of a C++ designated initializer list."""
    fields, stack = {}, []
    for match in re.finditer(r"\.(\w+)\s*=\s*(\{|0[xX][0-9a-fA-F]+|[0-9]+)\s*,?|\}\s*,?|(\S)", body):
        require(match[3] is None, f"unsupported initializer text {match[3]!r}")
        if match[1] is None:
            require(stack, "unbalanced } in initializer")
            stack.pop()
            continue
        name = ".".join(stack + [match[1]])
        if match[2] == "{":
            stack.append(match[1])
        else:
            require(name not in fields, f"duplicate initializer {name}")
            fields[name] = number(match[2])
    require(not stack, "unbalanced { in initializer")
    return fields


def known_builds(text):
    """[(version, sha256, {field: value})] of `kKnownBuilds`, in table order."""
    table = re.search(r"\bkKnownBuilds\s*\[\s*\]\s*=\s*\{", text)
    require(table, "no kKnownBuilds table")
    body_end = balanced(text, table.end() - 1)
    body = text[table.end():body_end - 1]
    result, position = [], 0
    while True:
        entry = re.compile(r'\s*\{\s*"([0-9.]+)"\s*,\s*"([0-9a-f]{64})"\s*,\s*(?=\{)').match(body, position)
        if entry is None:
            require(not body[position:].strip(), f"unparsed kKnownBuilds text: {body[position:].strip()[:60]!r}")
            break
        fields_end = balanced(body, entry.end())
        closing = re.compile(r"\s*\}\s*,?").match(body, fields_end)
        require(closing, "unterminated kKnownBuilds entry")
        result.append((entry[1], entry[2], designated(body[entry.end() + 1:fields_end - 1])))
        position = closing.end()
    require(result, "empty kKnownBuilds table")
    require(len({sha for _, sha, _ in result}) == len(result), "duplicate SHA-256 in kKnownBuilds")
    return result


def field_kinds(text):
    """Field -> FieldKind name, from the header's ForEachField."""
    visits = re.findall(r'visit\("([\w.]+)",\s*FieldKind::(\w+),\s*o\.([\w.]+)\)', text)
    require(visits, "no ForEachField visits")
    for name, _, member in visits:
        require(name == member, f"ForEachField names {name!r} for o.{member}")
    result = {name: kind for name, kind, _ in visits}
    require(len(result) == len(visits), "duplicate ForEachField visit")
    return result


def hooks(text, slots):
    arrays = re.findall(r"const\s+Spec\s+specs\s*\[\s*\]\s*=\s*\{(.*?)\};", text, re.S)
    require(len(arrays) == 1, "expected exactly one hook Spec array")
    rows = re.findall(r"\{([^{}]+)\}", arrays[0])
    require(rows, "empty hook Spec array")
    residue = re.sub(r"\{[^{}]+\}", "", arrays[0]).replace(",", "").strip()
    require(not residue, "unparsed content in hook Spec array")
    result = []
    for row in rows:
        match = re.fullmatch(
            r"\s*g_hooks\.(\w+)\s*,\s*o\.(\w+)\s*,\s*(k\w+Slot)\s*,"
            r"\s*o\.(\w+)\s*,\s*&\w+\s*", row)
        require(match, f"unsupported hook specification: {row.strip()}")
        name, table, slot, expected = match.groups()
        require(slot in slots, f"unknown slot constant {slot}")
        result.append((name, table, slots[slot], expected))
    return result


class Image(_inspect_pe.PE):
    def __init__(self, path):
        super().__init__(path)
        require(self.data[:2] == b"MZ", "missing DOS signature")
        nt = self.u32(0x3c)
        require(self.u16(nt + 4) == 0x8664, "expected AMD64 PE")
        self.optional = nt + 24
        require(self.u16(self.optional) == 0x20b, "expected PE32+")
        require(self.u16(nt + 20) >= 112, "truncated optional header")
        self.directory_count = self.u32(self.optional + 108)
        require(112 + self.directory_count * 8 <= self.u16(nt + 20), "truncated data directories")
        table = self.optional + self.u16(nt + 20)
        self.flags = [self.u32(table + i * 40 + 36) for i in range(len(self.sections))]
        for _, _, _, size, raw in self.sections:
            require(raw + size <= len(self.data), "section extends beyond file")
        self.functions = []
        rva, size = self.directory(3)
        require(rva and size and size % 12 == 0, "missing or malformed exception directory")
        require(self.section(rva)[0] == ".pdata", "exception directory is not in .pdata")
        for begin, end, unwind in struct.iter_unpack("<III", self.bytes(rva, size)):
            if not (begin or end or unwind):
                continue
            require(begin < end and unwind, "invalid RUNTIME_FUNCTION entry")
            self.functions.append((begin, end))
        require(self.functions == sorted(self.functions), "unsorted .pdata functions")
        self.starts = [begin for begin, _ in self.functions]

    def directory(self, index):
        if index >= self.directory_count:
            return 0, 0
        return struct.unpack_from("<II", self.data, self.optional + 112 + index * 8)

    def section(self, rva, size=1):
        for section in self.sections:
            _, virtual, start, raw_size, _ = section
            if start <= rva and rva + size <= start + max(virtual, raw_size):
                return section
        raise ValueError(f"RVA 0x{rva:x} (+{size}) is outside mapped sections")

    def bytes(self, rva, size):
        _, _, start, raw_size, raw = self.section(rva, size)
        require(rva + size <= start + raw_size, f"RVA 0x{rva:x} (+{size}) is not file-backed")
        offset = raw + rva - start
        return self.data[offset:offset + size]

    def initial_data(self, rva, size):
        """File bytes plus loader zero-fill, never an observation of runtime data."""
        _, virtual, start, raw_size, _ = self.section(rva, size)
        require(not self.executable(rva), "expected non-executable data")
        require(rva + size <= start + virtual, "data extends beyond section VirtualSize")
        backed = min(size, max(0, start + raw_size - rva))
        value = self.bytes(rva, backed) if backed else b""
        return value + bytes(size - backed), backed != size

    def code_range(self, start, end):
        require(start < end, "empty/reversed code range")
        name, virtual, section_start, _, _ = self.section(start, end - start)
        require(name == ".text" and self.executable(start) and start == section_start
                and end == section_start + virtual,
                "code range must equal .text VirtualSize, excluding raw padding")
        return f"0x{start:x}..0x{end:x} (.text VirtualSize)"

    def unpack(self, fmt, rva):
        return struct.unpack(fmt, self.bytes(rva, struct.calcsize(fmt)))

    def cstring(self, rva, limit=1024):
        chars = bytearray()
        for i in range(limit):
            byte = self.bytes(rva + i, 1)[0]
            if not byte:
                return chars.decode("ascii")
            chars.append(byte)
        raise ValueError(f"unterminated string at RVA 0x{rva:x}")

    def executable(self, rva):
        return bool(self.flags[self.sections.index(self.section(rva))] & 0x20000000)

    def code_boundary(self, rva):
        require(self.executable(rva), f"RVA 0x{rva:x} is not executable")
        index = bisect.bisect_right(self.starts, rva) - 1
        if index >= 0:
            begin, end = self.functions[index]
            if begin == rva:
                return ".pdata function start"
            require(rva >= end, f"RVA 0x{rva:x} is inside function 0x{begin:x}..0x{end:x}")
        require(rva % 16 == 0 and self.bytes(rva - 1, 1) == b"\xcc",
                f"RVA 0x{rva:x} lacks .pdata entry or aligned/padded leaf boundary")
        return None

    def code_start(self, rva):
        boundary = self.code_boundary(rva)
        if boundary:
            return boundary
        # Deliberately narrow, complete instruction sequences for generic leaves.
        # Arbitrary executable bytes or an interior RET are not accepted.
        leaves = {
            b"\xc3": "ret",
            b"\x32\xc0\xc3": "xor al,al; ret",
            b"\x33\xc0\xc3": "xor eax,eax; ret",
            b"\x31\xc0\xc3": "xor eax,eax; ret",
            b"\xb0\x01\xc3": "mov al,1; ret",
            b"\xb8\x01\x00\x00\x00\xc3": "mov eax,1; ret",
            b"\x48\x8b\xc1\xc3": "mov rax,rcx; ret",
            b"\x48\x8b\xc2\xc3": "mov rax,rdx; ret",
            b"\x48\x89\xd0\xc3": "mov rax,rdx; ret",
        }
        for pattern, description in leaves.items():
            if self.bytes(rva, len(pattern)) == pattern:
                return f"generic leaf ({description})"
        raise ValueError(f"RVA 0x{rva:x} is not a recognized generic leaf: {self.bytes(rva, 12).hex(' ')}")

    def rtti(self, table):
        require(not self.executable(table), "vtable is in an executable section")
        col = self.unpack("<Q", table - 8)[0] - self.base
        signature, displacement, _, descriptor, hierarchy, self_rva = self.unpack("<6I", col)
        require(signature == 1 and self_rva == col, "invalid x64 complete object locator")
        name = self.cstring(descriptor + 16)
        require(name.startswith((".?AV", ".?AU")), f"invalid RTTI type name {name!r}")
        _, _, count, array = self.unpack("<4I", hierarchy)
        require(0 < count < 1024, "invalid RTTI base count")
        bases = []
        for i in range(count):
            base_descriptor = self.unpack("<I", array + i * 4)[0]
            type_descriptor = self.unpack("<I", base_descriptor)[0]
            bases.append(self.cstring(type_descriptor + 16))
        require(name in bases, "RTTI hierarchy omits complete type")
        return name, displacement, bases

    def import_at(self, target):
        rva, size = self.directory(1)
        require(rva and size >= 20, "missing import directory")
        for delta in range(0, size - 19, 20):
            lookup, timestamp, forwarder, name_rva, iat = self.unpack("<5I", rva + delta)
            if not any((lookup, timestamp, forwarder, name_rva, iat)):
                break
            dll = self.cstring(name_rva)
            # Bound imports without the original lookup table cannot establish names.
            require(lookup or not timestamp, f"{dll}: bound import has no lookup table")
            index = 0
            while True:
                thunk = self.unpack("<Q", (lookup or iat) + index * 8)[0]
                if not thunk:
                    break
                if iat + index * 8 == target:
                    self.bytes(target, 8)
                    require(not thunk & (1 << 63), "target IAT slot is imported by ordinal")
                    return dll, self.cstring(thunk + 2)
                index += 1
        raise ValueError(f"RVA 0x{target:x} is not an import address table slot")


# Exact unqualified RTTI class names. Namespace decoration is retained in output.
# Interface identities are checked through the RTTI hierarchy for multiple-
# inheritance tables; the COL offset must select the intended interface subobject.
TABLES = {
    "lobbyIdleVtable": ("ZLobbyIdle", 0, False),
    "localHostVtable": ("ZLobbyCreateLocalHost", 0, False),
    "connectedVtable": ("ZLobbyConnected", 0, False),
    "lobbyConnectedVtable": ("ZLobbyConnected", 0, False),
    "lobbyJoinVtable": ("ZLobbyJoin", 0, False),
    "multiplayerIdleVtable": ("ZMultiplayerIdle", 0, False),
    "networkConnectingVtable": ("ZNetworkState_Connecting", 0, False),
    "networkConnectedVtable": ("ZNetworkState_Connected", 0, False),
    "rakPeerVtable": ("RakPeer", 0, False),
    "rakNetSocketVtable": ("RNS2_Windows", 0, False),
    # Observed live in 3.290.1 (3.300.0 still clears +0x80 in the inline RNS2_Windows
    # constructor): RNS2_Windows +0x80 holds the primary (COL offset 0) pointer.
    "epicSocketOverrideVtable": ("SocketLayerOverride", 0, True),
    "replicaManagerVtable": ("ReplicaManager3", 0, True),
    "steamLobbyManagerVtable": ("ZGameLobbyManagerSteam", 0, False),
}
# ZConfigInt values patched as data (loader-initial contents may be zero-fill).
CONFIG_INT_FIELDS = {"repositoryCheck", "skipDynamicResources"}
# Data fields with a check of their own below.
SPECIAL = {"steamApiRunCallbacksImport"}
# Layout members (src/backend/backend_layouts.h), checked by the backend,
# online and menu cache checks below rather than by kind.
LAYOUTS = {"BackendLayout": "backend", "OnlineLayout": "online", "CacheLayout": "menuCache"}


def check_table(pe, name, rva):
    require(name in TABLES, f"no RTTI identity rule for {name}")
    expected, offset, inherited = TABLES[name]
    actual, displacement, bases = pe.rtti(rva)
    candidates = bases if inherited else [actual]
    require(any(re.match(r"\.\?A[UV]" + re.escape(expected) + r"@", candidate)
                for candidate in candidates),
            f"expected {'base ' if inherited else ''}{expected}; got {actual}, bases={bases}")
    require(displacement == offset, f"{actual}: expected COL offset {offset}, got {displacement}")
    return f"{actual}, COL offset {displacement}" + (f", base {expected}" if inherited else "")


# Reviewed Epic 3.300.1 leaves, deliberately independent of game_build.h: a new
# supported hash must not silently inherit exceptions reviewed for this image.
# 3.290.1 Idle/LocalHost pseudocode is retained in build/game-update-3.290.1/epic-evidence.json
# (ev_264073a5..., ev_c5a33334...). The 3.300.1 leaves were re-reviewed from
# disassembly: Idle's slot 10 still switches on request 2/3/4 and returns the
# same transition type hashes (0x44f8c95, 0xd82d158, 0x97e2a2f); LocalHost's
# slot 10 still leaves on request 1 (hash 0xce0ccde); ZLobbyConnected's slot 10
# is the generic "no transition" leaf. These checks establish hash-bound,
# RTTI-identified vtable entry boundaries; they do not infer complete bodies
# from padding or assert execution of the functions.
REVIEWED_EPIC_SHA256 = "d5faf22ce8128d8cc9b849ec2598fd70172012c320b9bcf81aa784df4a093fe8"
REVIEWED_EPIC_VTABLE_LEAVES = {
    "lobbyIdleUpdate": (0x100e8a0, "lobbyIdleVtable", 10),
    "localHostUpdate": (0x101b220, "localHostVtable", 10),
    "connectedUpdate": (0x113e10, "connectedVtable", 10),
}
# NAT body extent [0xc57af0, 0xc57b43): the 3.290.1 body (pseudocode
# ev_b0cc5cd2...) found again in 3.300.1 by its unique masked shape below; only
# the RIP-relative displacements differ, so the exact digest was re-taken.
# The full 83-byte shape masks ONLY the five RIP-relative data displacements.
# All instructions, short branches and both returns are fixed. The complete body
# also has an exact digest, so even a masked operand change fails verification.
NAT_BODY_SHA256 = "5db738624596f036a276015a6138250b5f7d7019ad200a41dabad631b218db39"
NAT_BODY_SHAPE = (
    "48 8b 0d ?? ?? ?? ?? 4c 8b 05 ?? ?? ?? ?? 48 8b c1 48 c1 e8 3e a8 01 "
    "74 1d 0f b6 c1 48 8d 15 ?? ?? ?? ?? 48 8d 0c c2 48 2b ca 48 c1 f9 03 "
    "41 3b 48 60 0f 93 c0 c3 48 8b 0d ?? ?? ?? ?? 48 8b 15 ?? ?? ?? ?? "
    "48 2b ca 48 c1 f9 03 41 3b 48 60 0f 93 c0 c3"
)


def check_nat_body(pe, rva):
    require(rva == 0xc57af0, "NAT leaf RVA differs from reviewed boundary 0xc57af0")
    body = pe.bytes(rva, 83)
    require(hashlib.sha256(body).hexdigest() == NAT_BODY_SHA256,
            "NAT leaf complete 83-byte body digest mismatch")
    require(pe.bytes(rva + 83, 13) == b"\xcc" * 13, "NAT leaf trailing padding mismatch")
    pattern = b"".join(b"." if token == "??" else re.escape(bytes.fromhex(token))
                       for token in NAT_BODY_SHAPE.split())
    matches = []
    for section, flags in zip(pe.sections, pe.flags):
        if flags & 0x20000000:
            _, virtual, start, raw_size, _ = section
            data = pe.bytes(start, min(virtual, raw_size))
            matches.extend(start + match.start() for match in re.finditer(b"(?=" + pattern + b")", data, re.S))
    require(matches == [rva], f"NAT masked body must uniquely match reviewed RVA; got {matches}")
    return "reviewed 83-byte leaf; exact body SHA256 and unique masked instruction shape"


# RakPeer::Startup opens with `if (IsActive()) return RAKNET_ALREADY_STARTED;`:
# a virtual IsActive call (vtable +0x78), then `mov eax,1` on the taken branch.
# 3.290.1 moved Startup from slot 6 to slot 1; a slot-only check cannot see that.
RAKPEER_STARTUP_SHAPE = re.compile(rb"\xff\x50\x78\x84\xc0\x74.\xb8\x01\x00\x00\x00", re.S)


def check_rakpeer_startup(pe, rva):
    boundary = pe.code_start(rva)
    require(RAKPEER_STARTUP_SHAPE.search(pe.bytes(rva, 0x40)),
            "missing RakPeer::Startup IsActive/RAKNET_ALREADY_STARTED prologue")
    return f"{boundary}; RakPeer::Startup IsActive prologue"


def check_code(pe, store, name, addresses, digest):
    rva = addresses[name]
    if name == "rakPeerStartup":
        return check_rakpeer_startup(pe, rva)
    if store != "epic" or name not in {*REVIEWED_EPIC_VTABLE_LEAVES, "hostNatCheck"}:
        return pe.code_start(rva)
    require(digest == REVIEWED_EPIC_SHA256, "reviewed leaf requires the reviewed Epic 3.300.1 image SHA256")
    pe.code_boundary(rva)  # Still reject non-code, .pdata interiors and unpadded leaves.
    if name == "hostNatCheck":
        return check_nat_body(pe, rva)
    reviewed_rva, table, slot = REVIEWED_EPIC_VTABLE_LEAVES[name]
    require(rva == reviewed_rva, f"leaf RVA differs from reviewed boundary 0x{reviewed_rva:x}")
    check_table(pe, table, addresses[table])
    actual = pe.unpack("<Q", addresses[table] + slot * 8)[0] - pe.base
    require(actual == rva, f"reviewed leaf must be {table}[{slot}], got RVA 0x{actual:x}")
    return f"reviewed hash-bound leaf entry via RTTI-verified {table}[{slot}]"


def check_backend_site(pe, field, rva, expected):
    if expected == "config-int-initializer":
        return expected  # checked by check_config_int_initializer
    if expected is None:
        section = pe.section(rva, 256)
        require(not pe.executable(rva), "backend domain lies in code")
        return f"256-byte buffer in {section[0]}; initialization is runtime-only"
    for alternative in expected:
        if field in CONFIG_INT_FIELDS:
            actual, zero_fill = pe.initial_data(rva, len(alternative))
        else:
            actual, zero_fill = pe.bytes(rva, len(alternative)), False
        if actual == alternative:
            detail = alternative.hex(" ")
            if zero_fill:
                detail += " (loader-initial zero-fill; not observed runtime value)"
            return detail
    choices = " or ".join(value.hex(" ") for value in expected)
    raise ValueError(f"expected {choices}, got {actual.hex(' ')}")


def split_arguments(text):
    result, start, depth, quoted, escaped = [], 0, 0, False, False
    for i, char in enumerate(text):
        if quoted:
            if escaped:
                escaped = False
            elif char == "\\":
                escaped = True
            elif char == '"':
                quoted = False
        elif char == '"':
            quoted = True
        elif char in "({[":
            depth += 1
        elif char in ")}]":
            depth -= 1
        elif char == "," and depth == 0:
            result.append(text[start:i].strip())
            start = i + 1
    require(not quoted and depth == 0, "unbalanced C++ initializer")
    result.append(text[start:].strip())
    return result


def layout(layouts_text, struct_name, addresses):
    """Field -> (entry field name, RVA) of one backend_layouts.h struct in a
    kKnownBuilds entry, such as backend.domain for BackendLayout::domain."""
    fields_match = re.search(r"struct\s+" + struct_name + r"\s*\{(.*?)\};", layouts_text, re.S)
    require(fields_match, f"missing {struct_name}")
    fields = re.findall(r"uintptr_t\s+(\w+)\s*;", fields_match[1])
    require(fields, f"{struct_name} has no fields")
    prefix = LAYOUTS[struct_name]
    missing = [field for field in fields if f"{prefix}.{field}" not in addresses]
    require(not missing, f"kKnownBuilds entry lacks {', '.join(prefix + '.' + field for field in missing)}")
    return {field: (f"{prefix}.{field}", addresses[f"{prefix}.{field}"]) for field in fields}


# Backend fields verified without a byte signature of their own.
BACKEND_UNSIGNED = {"skipDynamicResourcesInit": "config-int-initializer"}


def backend_plan(text, layouts_text, addresses):
    layout_fields = layout(layouts_text, "BackendLayout", addresses)
    fields = list(layout_fields)
    layout_rvas = {field: rva for field, (_, rva) in layout_fields.items()}
    # Mirror the accepted byte alternatives from the patcher. SHA256 separately
    # enforces exact installed-image identity (including absence of disk patches).
    variables = {}
    for name, literal in re.findall(r'Bytes\s+(\w+)\s*=\s*CString\(("(?:\\.|[^"\\])*")\)\s*;', text):
        value = ast.literal_eval(literal).encode("ascii") + b"\0"
        resize = re.search(r"\b" + re.escape(name) + r"\.resize\((\d+)\)\s*;", text)
        if resize:
            size = number(resize[1])
            value = value[:size].ljust(size, b"\0")
        variables[name] = value
    calls = re.findall(r"\badd\(layout\.(\w+)\s*,(.*?)\);", text, re.S)
    require(len(calls) + len(BACKEND_UNSIGNED) == len(fields), "backend patch calls do not cover layout exactly")
    result = {field: (layout_rvas[field], kind) for field, kind in BACKEND_UNSIGNED.items()}
    for field, arguments in calls:
        args = split_arguments(arguments)
        require(len(args) == 2 and args[1].startswith("{") and args[1].endswith("}"),
                f"unsupported accepted bytes for backend {field}")
        accepted = args[1][1:-1].strip()
        if not accepted:
            require(field == "domain", f"backend {field} has no signature")
            result[field] = (layout_rvas[field], None)
            continue
        expected = []
        for expression in split_arguments(accepted):
            if expression.startswith("{") and expression.endswith("}"):
                value = bytes(number(value) for value in expression[1:-1].split(","))
            elif expression in variables:
                value = variables[expression]
            else:
                string = re.fullmatch(r'CString\(("(?:\\.|[^"\\])*")\)', expression)
                require(string, f"unsupported backend {field} byte expression: {expression}")
                value = ast.literal_eval(string[1]).encode("ascii") + b"\0"
            expected.append(value)
        require(field not in result, f"duplicate backend patch {field}")
        result[field] = (layout_rvas[field], expected)
    require(set(result) == set(fields), "backend layout/signature mismatch")
    return result


def rel32_target(pe, rva, rel_offset, end):
    return rva + end + struct.unpack("<i", pe.bytes(rva + rel_offset, 4))[0]


# The ZConfigInt static initializer registers name hash `hash` and stores its
# default into the value: sub rsp, 0x28; mov edx, hash; ... mov dword [rip+rel32], imm32
# (the same shape backend_patch.cpp's IsConfigInt accepts at runtime).
SKIP_DYNAMIC_RESOURCES_HASH = 0xf1232e50


def check_config_int_initializer(pe, init, value):
    boundary = pe.code_start(init)
    code = pe.bytes(init, 0x26)
    require(code[4] == 0xba and struct.unpack_from("<I", code, 5)[0] == SKIP_DYNAMIC_RESOURCES_HASH,
            "initializer does not register the skip-dynamic-resources name hash")
    require(code[0x1c:0x1e] == b"\xc7\x05", "initializer does not store a default with mov dword [rip+rel32]")
    target = rel32_target(pe, init, 0x1e, 0x26)
    require(target == value, f"initializer stores to 0x{target:x}, not backend.skipDynamicResources 0x{value:x}")
    return f"{boundary}; registers 0x{SKIP_DYNAMIC_RESOURCES_HASH:x} and initializes 0x{value:x}"


def online_checks(text, layouts_text, addresses):
    """Instruction checks of online_session.cpp's Verify, read from the C++."""
    fields = layout(layouts_text, "OnlineLayout", addresses)
    calls = re.findall(r"EncodesTarget\(l\.(\w+),\s*(\d+),\s*\{([^}]*)\},\s*(\d+),\s*(\d+),\s*l\.(\w+)\)", text)
    require(calls, "no EncodesTarget checks in online_session.cpp")
    checks = []
    for site, start, opcode, rel_offset, end, target in calls:
        require(site in fields and target in fields, f"unknown OnlineLayout field in check {site}/{target}")
        checks.append((fields[site][0], fields[site][1], int(start), bytes(number(v) for v in opcode.split(",")),
                       int(rel_offset), int(end), fields[target][0], fields[target][1]))
    return fields, checks


def check_encodes(pe, rva, start, opcode, rel_offset, end, target):
    require(pe.executable(rva), f"site 0x{rva:x} is not executable")
    actual = pe.bytes(rva + start, len(opcode))
    require(actual == opcode, f"expected {opcode.hex(' ')} at +{start}, got {actual.hex(' ')}")
    pointed = rel32_target(pe, rva, rel_offset, end)
    require(pointed == target, f"instruction at +{start} points at 0x{pointed:x}, not 0x{target:x}")
    return f"+{start} {opcode.hex(' ')} -> 0x{target:x}"


def byte_array(text, name):
    match = re.search(r"constexpr\s+uint8_t\s+" + name + r"\[\]\s*=\s*\{([^}]*)\};", text)
    require(match, f"missing {name}")
    return bytes(number(value) for value in match[1].split(","))


def check_menu_cache(pe, text, fields):
    """menu_cache.cpp's Verify: ClearScene's `lea rcx, cache; call clear` site."""
    site, cache, clear = (fields[name][1] for name in ("clearSceneSite", "cache", "clear"))
    opcodes, prologue = byte_array(text, "kSiteOpcodes"), byte_array(text, "kClearPrologue")
    require(pe.bytes(site, len(opcodes)) == opcodes, "ClearScene site opcodes differ")
    require(pe.bytes(site + 14, 1) == b"\xe8", "ClearScene site has no call at +14")
    require(rel32_target(pe, site, 10, 14) == cache, "ClearScene site does not load menuCache.cache")
    require(rel32_target(pe, site, 15, 19) == clear, "ClearScene site does not call menuCache.clear")
    require(pe.bytes(clear, len(prologue)) == prologue, "ZPageTemplateCache::Clear prologue differs")
    require(not pe.executable(cache), "menuCache.cache lies in code")
    return f"lea rcx, 0x{cache:x}; call 0x{clear:x}"


# The game's own HostPublicKey code (ZNetworkState_Connected) asks the network
# key provider (rbx) HasKey, then GetKey, then loads the "HostPublicKey" string:
#   mov rax,[rbx]; mov rcx,rbx; call [rax+HasKey*8]; test al,al; je ...
#   mov rax,[rbx]; mov rcx,rbx; call [rax+GetKey*8]; lea rcx,"HostPublicKey"
# steam_plugin.cpp's PublishKeyFromProvider calls the same two slots.
HOST_KEY_CALLS = re.compile(
    rb"\x48\x8b\x03\x48\x8b\xcb\xff\x50(.)\x84\xc0(?:\x74.|\x0f\x84....)"
    rb"\x48\x8b\x03\x48\x8b\xcb\xff\x50(.)\x48\x8d\x0d(....)", re.S)


def slot_constants(text):
    return {name: number(value) for name, value in
            re.findall(r"constexpr\s+size_t\s+(k\w+Slot)\s*=\s*([^;]+);", text)}


def check_key_provider_slots(pe, addresses):
    has_key, get_key = addresses["keyProviderHasKeySlot"], addresses["keyProviderGetKeySlot"]
    strings = set()
    for section, flags in zip(pe.sections, pe.flags):
        if not flags & 0x20000000:
            _, virtual, start, raw_size, _ = section
            data = pe.bytes(start, min(virtual, raw_size))
            strings.update(start + match.start() + 1 for match in re.finditer(rb"\0HostPublicKey\0", data))
    require(strings, "no \"HostPublicKey\" string")
    found = set()
    for section, flags in zip(pe.sections, pe.flags):
        if flags & 0x20000000:
            _, virtual, start, raw_size, _ = section
            data = pe.bytes(start, min(virtual, raw_size))
            for match in HOST_KEY_CALLS.finditer(data):
                end = start + match.end()
                if end + struct.unpack("<i", match[3])[0] in strings:
                    found.add((match[1][0], match[2][0]))
    require(len(found) == 1, f"expected one HasKey/GetKey call pair before \"HostPublicKey\", got {sorted(found)}")
    has_disp, get_disp = next(iter(found))
    require((has_disp, get_disp) == (has_key * 8, get_key * 8),
            f"game calls HasKey slot {has_disp // 8} and GetKey slot {get_disp // 8}; "
            f"kKnownBuilds entry has {has_key} and {get_key}")
    return f"game calls HasKey slot {has_key}, GetKey slot {get_key}"


class Report:
    def __init__(self, store):
        self.store = store
        self.failed = 0
        self.passed = 0

    def check(self, label, operation):
        try:
            detail = operation()
        except (ValueError, KeyError, IndexError, struct.error, AssertionError, OSError) as error:
            self.failed += 1
            print(f"FAIL [{self.store}] {label}: {error or type(error).__name__}")
        else:
            self.passed += 1
            print(f"PASS [{self.store}] {label}: {detail or 'OK'}")


def verify(store, path):
    report = Report(store)
    print(f"\n[{store}] {path}")
    try:
        pe = Image(path)
        header = source(ROOT / f"src/{store}/{store}_offsets.h")
        builds = known_builds(header)
        kinds = field_kinds(header)
        digest = hashlib.sha256(pe.data).hexdigest()
        entry = next((build for build in builds if build[1] == digest), None)
        def identity():
            require(entry is not None, f"SHA256 {digest} is not in kKnownBuilds "
                    f"(listed: {', '.join(version for version, _, _ in builds)})")
            return f"{digest} = kKnownBuilds {entry[0]}"
        report.check("SHA256", identity)
        require(entry is not None, "no kKnownBuilds entry to verify")
        addresses = entry[2]
        def complete():
            missing, unknown = set(kinds) - set(addresses), set(addresses) - set(kinds)
            require(not missing and not unknown, f"missing {sorted(missing)}, not in ForEachField {sorted(unknown)}")
            return f"{len(addresses)} fields, as ForEachField lists them"
        report.check("entry fields", complete)

        slots = slot_constants(source(ROOT / "src/common/known_build.h")) | slot_constants(header)
        specs = hooks(source(ROOT / f"src/{store}/{store}_plugin.cpp"), slots)
        layouts_text = source(ROOT / "src/backend/backend_layouts.h")
        plan = backend_plan(source(ROOT / "src/backend/backend_patch.cpp"), layouts_text, addresses)
        online_fields, online = online_checks(source(ROOT / "src/backend/online_session.cpp"), layouts_text,
                                              addresses)
        menu_text = source(ROOT / "src/backend/menu_cache.cpp")
        menu_fields = layout(layouts_text, "CacheLayout", addresses)

        for hook, table, slot, expected in specs:
            def hook_slot(table=table, slot=slot, expected=expected):
                actual = pe.unpack("<Q", addresses[table] + slot * 8)[0] - pe.base
                require(actual == addresses[expected],
                        f"{table}[{slot}]: expected {expected}=0x{addresses[expected]:x}, got RVA 0x{actual:x}")
                return f"{table}[{slot}] -> {expected} (0x{actual:x})"
            report.check(f"hook {hook}", hook_slot)

        for name, rva in addresses.items():
            # Layout members get their own checks below; ZPageTemplateCache::Clear
            # is also checked as a function start.
            if name.split(".")[0] in LAYOUTS.values() and name != "menuCache.clear":
                continue
            kind = kinds.get(name)
            if kind == "Vtable":
                report.check(f"RTTI {name} 0x{rva:x}", lambda n=name, r=rva: check_table(pe, n, r))
            elif kind == "Data" and name not in SPECIAL:
                def data_address(rva=rva):
                    section = pe.section(rva, 8)
                    require(not pe.executable(rva), "data pointer is in executable section")
                    return f"mapped data in {section[0]} (runtime contents not checked)"
                report.check(f"data {name} 0x{rva:x}", data_address)
            elif kind == "Field":
                print(f"INFO [{store}] {name}=0x{rva:x}: runtime object field; no offline identity check")
            elif kind == "Code":
                report.check(f"code {name} 0x{rva:x}",
                             lambda n=name: check_code(pe, store, n, addresses, digest))

        if store == "steam":
            def steam_import():
                dll, symbol = pe.import_at(addresses["steamApiRunCallbacksImport"])
                require(dll.lower() == "steam_api64.dll" and symbol == "SteamAPI_RunCallbacks",
                        f"expected steam_api64.dll!SteamAPI_RunCallbacks, got {dll}!{symbol}")
                return f"{dll}!{symbol}"
            report.check("Steam callback IAT", steam_import)
            report.check("Steam code bounds",
                         lambda: pe.code_range(addresses["codeStart"], addresses["codeEnd"]))
            report.check("Steam key provider slots", lambda: check_key_provider_slots(pe, addresses))

        for field, (rva, expected) in plan.items():
            report.check(f"backend {field} 0x{rva:x}",
                         lambda f=field, r=rva, e=expected: check_backend_site(pe, f, r, e))
        report.check("backend skipDynamicResources initializer",
                     lambda: check_config_int_initializer(pe, addresses["backend.skipDynamicResourcesInit"],
                                                          addresses["backend.skipDynamicResources"]))
        for site_name, site, start, opcode, rel_offset, end, target_name, target in online:
            report.check(f"online {site_name} -> {target_name}",
                         lambda s=site, a=start, o=opcode, r=rel_offset, e=end, t=target:
                         check_encodes(pe, s, a, o, r, e, t))
        report.check("menu cache ClearScene site", lambda: check_menu_cache(pe, menu_text, menu_fields))
    except (ValueError, KeyError, IndexError, struct.error, AssertionError, OSError) as error:
        report.failed += 1
        print(f"FAIL [{store}] input/source parsing: {error or type(error).__name__}")
    print(f"[{store}] {report.passed} passed, {report.failed} failed")
    return report.failed == 0


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--epic", type=Path, help="explicit installed Epic HITMAN3.exe path")
    parser.add_argument("--steam", type=Path, help="explicit installed Steam HITMAN3.exe path")
    args = parser.parse_args(argv)
    if args.epic is None and args.steam is None:
        parser.error("supply at least one of --epic or --steam")
    results = [verify(store, path) for store, path in vars(args).items() if path is not None]
    print("\nOffline structural verification " + ("PASSED" if all(results) else "FAILED"))
    print("Unhooked helper semantics and runtime object layouts are outside this check.")
    return 0 if all(results) else 1


if __name__ == "__main__":
    sys.exit(main())
