"""Generic build-time hook manifest reader for the C2.01 Port.

This module knows nothing about any feature.  A plugin ships a ``hooks.json``
next to its ``plugin.json``; the packaging script passes the list through the
``FENESTRA_Z63_HOOK_MANIFESTS`` environment variable (``;`` separated).  Every
row is validated against the unmodified firmware image here and again by the
Port installer at boot (preimage word check before any code write), so a
manifest that does not match the running firmware is refused twice.

Manifest format (``m6ga.hooks/v1``)::

    {"schema": "m6ga.hooks/v1", "owner": "<plugin id>",
     "routes": [{"site": "0x4116d294", "before": "0x14000092",
                 "target": "0x4116d4dc", "kind": "tail",
                 "handler": "fx_z63_blacklevel_gain"}]}

``site``/``before``/``target`` accept ``0x`` strings or integers.  ``kind`` is
one of the frozen gate kinds.  ``handler`` names a Port-side thin hook that is
already linked into the Port; the manifest never carries code, and a handler
that the link step cannot resolve fails the build.
"""
import json
import struct

MANIFEST_VERSION = "m6ga.hooks/v1"
HOOK_ABI_VERSION = 1

# Frozen gate kinds.  Only append; never renumber or change semantics.
#   call: the site is a BL; the handler has the stock signature, calls the
#         stock function itself and returns its own value in x0.
#   tail: the site is a tail B; the handler has the stock signature and
#         returns to the site's caller (the veneer leaves x30 untouched).
KINDS = ("call", "tail")


class HookConflict(ValueError):
    """A second plugin tried to own a site that is already taken."""


class ManifestError(ValueError):
    """The manifest is malformed or does not match the firmware image."""


def _number(value, label):
    if isinstance(value, bool) or not isinstance(value, (int, str)):
        raise ManifestError(f"{label} must be an integer or a 0x string")
    try:
        return value if isinstance(value, int) else int(value, 0)
    except ValueError as error:
        raise ManifestError(f"{label} is not a number: {value!r}") from error


def _symbol(value, label):
    if not isinstance(value, str) or not value or len(value) > 48:
        raise ManifestError(f"{label} must be a non-empty symbol (<=48 chars)")
    if not (value[0].isalpha() or value[0] == "_"):
        raise ManifestError(f"{label} must start with a letter or underscore")
    if not all(ch.isalnum() or ch == "_" for ch in value):
        raise ManifestError(f"{label} has invalid characters: {value!r}")
    return value


def branch_target(word, site):
    immediate = word & 0x03FFFFFF
    if immediate & 0x02000000:
        immediate -= 0x04000000
    return site + (immediate << 2)


def is_branch(word, link):
    return word >> 26 == (0x25 if link else 0x05)


def load_manifest(text, source):
    """Parse and shape-check one manifest; returns (owner, rows, stock_flags)."""
    try:
        document = json.loads(text)
    except ValueError as error:
        raise ManifestError(f"{source}: invalid JSON: {error}") from error
    if not isinstance(document, dict) or document.get("schema") != MANIFEST_VERSION:
        raise ManifestError(f"{source}: schema must be {MANIFEST_VERSION}")
    owner = document.get("owner")
    after = document.get("after")
    if after is not None and (not isinstance(after, str) or not after):
        raise ManifestError(f"{source}: after must be a section name or null")
    if not isinstance(owner, str) or not owner:
        raise ManifestError(f"{source}: owner is required")
    routes = document.get("routes", [])
    stock = document.get("stock", {})
    if not isinstance(routes, list) or not isinstance(stock, dict) or not (routes or stock):
        raise ManifestError(
            f"{source}: routes and stock must be objects, one of them non-empty")
    rows = []
    for index, route in enumerate(routes):
        label = f"{source}: routes[{index}]"
        if not isinstance(route, dict):
            raise ManifestError(f"{label} must be an object")
        kind = route.get("kind", "call")
        if kind not in KINDS:
            raise ManifestError(f"{label}: unknown kind {kind!r} (frozen: {KINDS})")
        rows.append({
            "site": _number(route.get("site"), f"{label}.site"),
            "before": _number(route.get("before"), f"{label}.before"),
            "target": _number(route.get("target"), f"{label}.target"),
            "kind": kind,
            "handler": _symbol(route.get("handler"), f"{label}.handler"),
        })
    stock_flags = tuple(
        f"--defsym={_symbol(symbol, f'{source}: stock key')}="
        f"{_number(address, f'{source}: stock[{symbol}]'):#x}"
        for symbol, address in sorted(stock.items()))
    return owner, rows, stock_flags, after


def validate_row(row, original, base):
    """Check one row against the unmodified firmware image (refuse on drift)."""
    site, before = row["site"], row["before"]
    if site % 4 or not base <= site < base + len(original) - 4:
        raise ManifestError(f"site {site:#x} is unaligned or outside the image")
    actual = struct.unpack_from("<I", original, site - base)[0]
    if actual != before:
        raise ManifestError(
            f"firmware differs at {site:#x}: image has {actual:#010x}, "
            f"manifest expects {before:#010x}")
    link = 1 if row["kind"] == "call" else 0
    if not is_branch(actual, link):
        raise ManifestError(
            f"site {site:#x} is not a stock {'BL' if link else 'B'} instruction")
    if branch_target(actual, site) != row["target"]:
        raise ManifestError(
            f"site {site:#x} branches to {branch_target(actual, site):#x}, "
            f"manifest declares target {row['target']:#x}")
    return link


def read_manifests(paths, original, base):
    """Read every manifest in ``paths`` and merge the routes and stock stubs.

    Returns ``(sections, owners, names, flags)`` where ``sections`` is a list
    of ``(after, rows)`` in manifest order (``after`` is the Port route
    section the rows must follow, ``None`` for the Port's own manifest),
    ``owners`` maps each site to the owning plugin, ``names`` lists the
    owners in first-seen order and ``flags`` are the ``--defsym`` stubs for
    every stock symbol the manifests name.  The first owner of a site wins;
    a later manifest that names the same site is refused with
    :class:`HookConflict`; so is a stock symbol given two addresses.
    """
    owners = {}
    names = []
    sections = []
    flags = []
    for source in paths:
        with open(source, "r", encoding="utf-8") as handle:
            owner, rows, stock_flags, after = load_manifest(handle.read(), source)
        if owner not in names:
            names.append(owner)
        section = []
        for row in rows:
            link = validate_row(row, original, base)
            site = row["site"]
            if site in owners:
                raise HookConflict(
                    f"hook site {site:#x} is already owned by {owners[site]}; "
                    f"{owner} is refused")
            owners[site] = owner
            # checked=False: the build wraps the handler in the standard
            # pop-(x16,x17) veneer stub, exactly like every other route.
            section.append((site, row["before"], link, row["handler"], False))
        if rows:
            sections.append((after, section))
        for flag in stock_flags:
            known = [f for f in flags
                     if f[len("--defsym="):].partition("=")[0]
                     == flag[len("--defsym="):].partition("=")[0]]
            if known and known[0] != flag:
                raise HookConflict(
                    f"stock symbol is declared twice: {known[0]} and {flag}")
            if not known:
                flags.append(flag)
    return sections, owners, names, flags


def check_sections_placed(sections, placed):
    """Refuse a manifest whose after= names no Port route section.

    ``placed`` lists the sections ``build()`` actually emitted.  Without this
    check such a manifest would silently lose every route it declares.
    """
    if len(placed) != len(sections):
        raise ManifestError(
            "hooks.json after= must name a Port route section: "
            + ", ".join(sorted({str(after) for after, _rows in sections})))


def owner_rows(names):
    """Assembly rows for ``fx_card_port_hook_owners``: NUL-padded 16-byte
    owner names.  ``names[0]`` is "port" (the Port's own manifest), so index
    0 is the Port itself and routes no manifest owns carry owner 0."""
    rows = [".section .rodata.z63_hook_owners,\"a\",%progbits", ".p2align 4",
            ".global fx_card_port_hook_owners", "fx_card_port_hook_owners:"]
    for name in names:
        rows.extend((f'.asciz "{name}"', ".balign 16"))
    rows.append(".size fx_card_port_hook_owners, .-fx_card_port_hook_owners")
    return rows


def manifest_paths(variable):
    """Split the ``;`` separated manifest list, dropping empty entries."""
    return [part.strip() for part in variable.split(";") if part.strip()]
