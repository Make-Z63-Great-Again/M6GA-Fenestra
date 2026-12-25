"""Shared firmware reservation, branch encoding, and profile header helpers for card-port builds."""
import struct

from card_payload import ADDRESS, CAPACITY
from displaced import SITES
from platform_profiles import BASE, PROFILES, boot_filename, firmware_tag, port_target_tag
from z63_profile import DISPATCH as Z63_DISPATCH, DRIVE_CALLS as Z63_DRIVE_CALLS, TARGET as Z63_TARGET

LOADER = ADDRESS + CAPACITY
CONTROL = 0x401ff000
RESERVATION_END = 0x40200000
# Derived from PROFILES[target]['card_boot_hooks'] (drive query call, lookup, readiness).
BOOT_DRIVE = {name: cfg['card_boot_hooks'] for name, cfg in PROFILES.items() if 'card_boot_hooks' in cfg}
NATIVE = {
    'DELAY': 'rtos.task.delay',
    'TASK_CREATE': 'rtos.task.create',
    'TASK_RESUME': 'rtos.task.resume',
    'ALLOCATE': 'rtos.memory.allocate',
    'FREE': 'rtos.memory.release',
    'OPEN': 'camera.card.open',
    'READ': 'camera.card.read',
    'CLOSE': 'camera.card.close',
    'MAP': 'rtos.mmu.map',
    'UNMAP': 'rtos.mmu.unmap',
    'ATTRIBUTES': 'rtos.mmu.attributes',
    'CTX_MAP': 'rtos.mmu.context.map',
    'CTX_UNMAP': 'rtos.mmu.context.unmap',
    'CTX_PROTECT': 'rtos.mmu.context.protect',
    'CTX_ATTRIBUTES': 'rtos.mmu.context.attributes',
    'INVALIDATE_ALL': 'rtos.mmu.invalidate-all',
}


def branch(site, destination, link=False):
    delta = destination - site
    if delta % 4 or not -(1 << 27) <= delta < (1 << 27):
        raise ValueError('out-of-range AArch64 branch')
    return struct.pack('<I', (0x94000000 if link else 0x14000000) | ((delta // 4) & 0x3ffffff))


def _is_pc_independent_sp_stp(word: int) -> bool:
    """Match 64-bit pre-indexed `stp Xt1, Xt2, [sp, #-imm]!` prologues (Xt1/Xt2 != xzr/sp)."""
    return (
        (word & 0xffc003e0) == 0xa98003e0
        and (word & 0x00200000) != 0
        and (word & 0x1f) != 31
        and ((word >> 10) & 0x1f) != 31
    )


def native_inputs(target, profile, original, out):
    if target == Z63_TARGET:
        probe, lookup, status = Z63_DRIVE_CALLS
        site = Z63_DISPATCH
    else:
        probe, lookup, status = profile.get('card_boot_hooks') or BOOT_DRIVE[target]
        [site] = [address for symbol, address in SITES[target].items() if symbol.endswith('_system_original')]
    port_cfg = profile['port']
    create_2nd, init_2nd = port_cfg['EVT_CREATE_2ND'], port_cfg['EVT_INIT_2ND']
    all_ready, ready_sync, ready = port_cfg['EVT_ALL_APP_READY'], port_cfg['EVT_APP_READY_SYNC'], port_cfg['EVT_APP_READY']
    shutdown, card_mount = port_cfg['EVT_SHUTDOWN'], port_cfg['EVT_CARD_MOUNT']
    first, = struct.unpack_from('<I', original, site - BASE)
    if (any(original[ADDRESS - BASE:RESERVATION_END - BASE]) or not _is_pc_independent_sp_stp(first)
        or original[probe - BASE:probe - BASE + 4] != branch(probe, lookup, True)
        or original[probe + 16 - BASE:probe + 20 - BASE] != branch(probe + 16, status, True)):
        raise ValueError('original application startup or reservation differs')
    if 'boot_drives' in profile:
        raise ValueError('multi-drive boot_drives is unsupported; Fenestra boots exclusively from slot 0 (boot_drive)')
    boot_drive = profile.get('boot_drive', 'A')
    if not isinstance(boot_drive, str) or len(boot_drive) != 1 or not ('A' <= boot_drive <= 'Z'):
        raise ValueError(f'unsupported slot 0 boot_drive {boot_drive!r}; expected a single uppercase drive letter A..Z')
    fields = {key: profile['functions'][name] for key, name in NATIVE.items() if name in profile['functions']}
    fields.update(CREATE_2ND=create_2nd, INIT_2ND=init_2nd, ALL_APP_READY=all_ready,
                  APP_READY_SYNC=ready_sync, APP_READY=ready, SHUTDOWN=shutdown, CARD_MOUNT=card_mount,
                  DRIVE_INDEX=lookup, DRIVE_STATUS=status,
                  MMU_CONTEXT=profile['tables']['rtos.mmu.context'][0])
    ddr_macros = ''
    if 'ddr_range' in profile:
        ddr_min, ddr_max = profile['ddr_range']
        if not (isinstance(ddr_min, int) and isinstance(ddr_max, int) and
                0 < ddr_min < ddr_max <= 0x1000000000000 and
                (ddr_min & 0xfff) == 0 and (ddr_max & 0xfff) == 0):
            raise ValueError(f'invalid ddr_range {profile["ddr_range"]!r}')
        ddr_macros = (f'#define FX_BOOT_DDR_MIN UINT64_C({ddr_min:#x})\n'
                      f'#define FX_BOOT_DDR_MAX UINT64_C({ddr_max:#x})\n')
    if 'boot_max_drive_index' in profile:
        max_idx = profile['boot_max_drive_index']
        if not isinstance(max_idx, int) or max_idx < 0 or max_idx > 15:
            raise ValueError(f'invalid boot_max_drive_index {max_idx!r}')
        ddr_macros += f'#define FX_BOOT_MAX_DRIVE_INDEX {max_idx}u\n'
    if 'boot_alias_address' in profile:
        alias_va = profile['boot_alias_address']
        if not isinstance(alias_va, int) or alias_va <= 0 or (alias_va & 0xfff) != 0:
            raise ValueError(f'invalid boot_alias_address {alias_va!r}')
        ddr_macros += f'#define FX_BOOT_ALIAS_ADDRESS UINT64_C({alias_va:#x})\n'
    if 'boot_drive_state_address' in profile:
        state_va = profile['boot_drive_state_address']
        if not isinstance(state_va, int) or state_va <= 0:
            raise ValueError(f'invalid boot_drive_state_address {state_va!r}')
        ddr_macros += f'#define FX_BOOT_DRIVE_STATE_ADDRESS UINT64_C({state_va:#x})\n'
    if profile.get('boot_non_blocking', False):
        ddr_macros += '#define FX_BOOT_NON_BLOCKING_BOOT 1\n'
    identity = ','.join(str(byte) for byte in bytes.fromhex(profile['sha256']))
    boot_name = boot_filename(profile['sha256'])
    port_tag = port_target_tag(target, profile['sha256'])
    macros = ''.join(f'#define FX_BOOT_{name} {value:#x}\n' for name, value in fields.items())
    if target == Z63_TARGET:
        macros += f'#define FX_BOOT_Z63 1\n#define FX_BOOT_FIRMWARE_TAG "{firmware_tag(profile["sha256"])}"\n'
    (out / 'card_boot_profile.h').write_text(
        '#include <stdint.h>\n' + macros + ddr_macros + f"#define FX_BOOT_DRIVE '{boot_drive}'\n"
        f'#define FX_BOOT_TARGET "{port_tag}"\n'
        f'#define FX_BOOT_PAYLOAD_PATH "{boot_drive}:\\\\FENESTRA\\\\{boot_name}"\n'
        f'#define FX_BOOT_APPLICATION_SHA {{{identity}}}\n'
        'static const uint8_t fx_boot_application_sha[32]=FX_BOOT_APPLICATION_SHA;\n', encoding='ascii')
    trampoline = out / 'boot_trampoline.S'
    trampoline.write_text(
        '.section .text.card_boot_entry,"ax",%progbits\n.global fx_card_boot_entry\n'
        'fx_card_boot_entry:\nb fx_card_boot_dispatch\n'
        '.text\n.global fx_card_boot_original\nfx_card_boot_original:\n'
        f'.inst {first:#x}\nb fx_card_boot_continue\n', encoding='ascii')
    return site, trampoline
