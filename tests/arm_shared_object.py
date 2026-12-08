"""Load the built screen.so into a unicorn ARM64 CPU above the vendor image.

Built-ARM tests run screen.so code that returns to, or calls, fixed vendor
client addresses (0x4xxxxx-0x5xxxxx). Loading the shared object at 0 would put
it over those addresses once it grows past them, so it is loaded at a base
above the vendor image and its R_AARCH64_RELATIVE relocations are applied for
that base, as the device loader does.
"""
import struct

BASE = 0x10000000
R_AARCH64_RELATIVE = 1027


class SharedObject:
    def __init__(self, cpu, artifact, base=BASE):
        from elftools.elf.elffile import ELFFile
        self.base = base
        with open(artifact, 'rb') as stream:
            image = ELFFile(stream)
            segments = [s for s in image.iter_segments() if s['p_type'] == 'PT_LOAD']
            self.end = base + max(s['p_vaddr'] + s['p_memsz'] for s in segments)
            cpu.mem_map(base, (self.end - base + 4095) & ~4095)
            for segment in segments:
                cpu.mem_write(base + segment['p_vaddr'], segment.data())
            for relocation in image.get_section_by_name('.rela.dyn').iter_relocations():
                if relocation['r_info_type'] == R_AARCH64_RELATIVE:
                    cpu.mem_write(base + relocation['r_offset'], struct.pack('<Q', base + relocation['r_addend']))
            self._symbols = {s.name: s['st_value'] for s in image.get_section_by_name('.symtab').iter_symbols() if s.name}
            relocations = image.get_section_by_name('.rela.plt')
            dynamic = image.get_section(relocations['sh_link'])
            plt = base + image.get_section_by_name('.plt')['sh_addr']
            self.imports = {plt + 32 + i * 16: dynamic.get_symbol(r['r_info_sym']).name
                            for i, r in enumerate(relocations.iter_relocations())}

    def symbol(self, name):
        return self.base + self._symbols[name]

    def symbol_ending(self, suffix):
        return self.base + next(v for n, v in self._symbols.items() if n.endswith(suffix))

    def clear_of(self, *addresses):
        """True when none of the addresses falls inside the loaded image."""
        return all(not (self.base <= a < self.end) for a in addresses)
