"""Stock Z6III C2.01 inputs for the card loader."""
import os

from file_io import sha
from locate_profile import locate_sysc_dispatch
from platform_profiles import BASE, read_stock_application

TARGET = 'z63-c201'
ZPLUGIN_NAME = 'z63-fenestra-c201-loader-candidate.zplugin'
PROFILE = dict(
    bytes=88830365,
    sha256='0000000000000000000000000000000000000000000000000000000000000000',
    zplugin=dict(
        vendor='Nikon', model='Z6III', firmware=(2 << 16) | 1,
        region='nor-eg', region_id=1, base=0x160000, unit_bytes=0x20000,
        name='z63-fenestra-c201.zplugin',
        loader_name=ZPLUGIN_NAME,
    ),
    functions={
        'rtos.task.delay': 0x4018ddc8,
        'rtos.task.create': 0x4018afb8,
        'rtos.task.resume': 0x4018b53c,
        'rtos.memory.allocate': 0x40d32d00,
        'rtos.memory.release': 0x40d32d40,
        'camera.card.open': 0x402e3674,
        'camera.card.read': 0x402e3774,
        'camera.card.close': 0x402e36d4,
        'rtos.mmu.map': 0x40170194,
        'rtos.mmu.unmap': 0x401701c8,
        'rtos.mmu.attributes': 0x401706ac,
        'rtos.mmu.invalidate-all': 0x401707c8,
    },
    tables={'rtos.mmu.context': (0xa04edb048,)},
    boot_non_blocking=True,
)
DRIVE_CALLS = (0x40908e94, 0x4090cbb4, 0x4090cb54)
DISPATCH = 0x40d66ef0
DISPATCH_SHA256 = '305e1a78a035b8a30156b6c821947e2f9f11b2b92e205cce9dbe6f7998840714'
ZPLUGIN_NAME = 'z63-fenestra-c201-loader-candidate.zplugin'


def load(firmware):
    original = read_stock_application(PROFILE, firmware)
    digest = sha(original)
    expected = os.environ.get('FENESTRA_C201_IMAGE_SHA256', '').strip().lower()
    if expected and digest != expected:
        raise ValueError('expected exact Nikon Z6III C2.01 stock application')
    PROFILE['sha256'] = digest
    offset = DISPATCH - BASE
    events = locate_sysc_dispatch(original)
    if (events['system_dispatch'] != DISPATCH or
        sha(original[offset:offset + 16]) != DISPATCH_SHA256):
        raise ValueError('Z6III C2.01 startup dispatcher differs')
    port = events['port_events']
    port['EVT_SHUTDOWN'] = port['EVT_BS_SHUTDOWN']
    return dict(PROFILE, port=port), original
