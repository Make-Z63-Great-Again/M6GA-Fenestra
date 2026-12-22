"""Run-time stock checks must not demand a word that this Port itself replaces.

A service that wants the stock instruction at a site in the Port's own route
table can never start. Such a check has to go through fx_z63_route_site_ok()
(route_site.h) or fx_card_port_site_intact(), which also accept the branch this
Port wrote.
"""
import re

# (file, site): reads that look for the Port's own branch, not the stock word.
EXPECTS_ROUTE = frozenset({
    ('photo_tools.c', 0x41051cdc),
    ('gyro_bridge.c', 0x41025464),
})
READ = re.compile(r'(READ_WORD|read32|read_word|\b(?:stock_)?word\(|volatile\s+(?:const\s+)?uint32_t\s*\*)', re.I)
NAMED = re.compile(r'#define\s+(\w+)\s+(?:UINT64_C\()?(0x4[0-9a-f]{7})\b', re.I)
ADDRESS = re.compile(r'0x4[0-9a-f]{7}\b', re.I)


def offenders(files, sites):
    """files: {name: text} of C sources and headers; sites: patched addresses."""
    sites = set(sites)
    names = {m[1]: int(m[2], 16) for text in files.values() for m in NAMED.finditer(text)}
    names = {name: site for name, site in names.items() if site in sites}
    found = []
    for name, text in files.items():
        before = ''
        for number, line in enumerate(text.splitlines(), 1):
            call, before = before + line, line
            if line.lstrip().startswith('#define') or not READ.search(line) or 'fx_z63_route_site_ok(' in call:
                continue
            used = {int(a, 16) for a in ADDRESS.findall(line)}
            used |= {names[word] for word in re.findall(r'\w+', line) if word in names}
            found += [f'{name}:{number} {site:#x}' for site in sorted(used & sites)
                      if (name.rsplit('/', 1)[-1], site) not in EXPECTS_ROUTE]
    return found


def validate(source_dir, sites):
    files = {path.relative_to(source_dir).as_posix(): path.read_text(encoding='utf-8')
             for path in sorted(source_dir.rglob('*.[ch]'))}
    found = offenders(files, sites)
    if found:
        raise ValueError('a run-time check wants the stock word at a site this Port patches; '
                         'use fx_z63_route_site_ok(): ' + ', '.join(found))
