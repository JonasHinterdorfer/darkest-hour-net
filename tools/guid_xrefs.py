"""For each known GUID in the PE, find code locations that reference its virtual address (imm32 operands)."""
import sys, uuid, pefile, importlib.util, pathlib
spec = importlib.util.spec_from_file_location("fg", pathlib.Path(__file__).with_name("find_guids.py"))
src = open(spec.origin).read(); KNOWN = {}
exec(src.split("data =")[0], {"uuid": uuid}, ns := {}); KNOWN = ns["KNOWN"]
pe = pefile.PE(sys.argv[1]); data = pe.__data__; base = pe.OPTIONAL_HEADER.ImageBase
text = next(s for s in pe.sections if s.Characteristics & 0x20)
tdata = text.get_data(); tva = base + text.VirtualAddress
for name, g in KNOWN.items():
    off = data.find(uuid.UUID(g).bytes_le)
    if off < 0: continue
    va = base + pe.get_rva_from_offset(off)
    needle = va.to_bytes(4, "little"); refs = []; i = tdata.find(needle)
    while i >= 0: refs.append(hex(tva + i)); i = tdata.find(needle, i + 1)
    print(f"{name:32} va={va:#x} refs={refs[:8]}")
