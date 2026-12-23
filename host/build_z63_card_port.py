"""Link the C2.01 Port against the unmodified shared Fenestra Core."""
import json
import struct
import zlib
import os
from pathlib import Path

from build_card_fenestra import (
    HEADER,
    IMPORTS,
    PIE_MAX_BYTES,
    PORT_ABI,
    PORT_MAGIC,
    PROFILES,
    build_port_iat_source,
    compile_pie_sources,
    link_pie,
    new_output,
    read_core,
)
from build_card_loader import LOADER, native_inputs
from file_io import sha
from inspect_nvm_guard import inspect_nvm_guard
from inspect_nor_access import verify_nor_access
from inspect_nor_layout import decode_layout
from inspect_nor_resource import verify_nor_resource
from platform_profiles import BASE, ROOT, firmware_tag, port_target_tag
from z63_loader_profile import TARGET, load
from z63_ptp_profile import (
    HOOKS as PTP_HOOKS,
    PTP_CAPACITY_ADDRESS,
    PTP_INCOMING_ADDRESS,
    PTP_OPERATIONS_ADDRESS,
    PTP_OPERATIONS_CAPACITY,
    PTP_PAYLOAD_ADDRESS,
    PTP_RESPONSE_ADDRESS,
    PTP_SEND_ADDRESS,
    PTP_SESSION_ADDRESS,
    RUNTIME_WORDS as PTP_RUNTIME_WORDS,
    verify as verify_ptp,
)
from z63_item51_preimages import SITES as ITEM51_SITES
from z63_item51_preimages import assembly_rows as item51_assembly_rows
from z63_item51_preimages import validate as validate_item51
from z63_debug_preimages import (
    RUNTIME_CHECKS as DEBUG_RUNTIME_CHECKS,
    rows as debug_preimage_rows,
    verify as verify_debug_preimages,
)
from z63_raw_precapture_preimages import ENTRY_SITES as PC_ENTRY_SITES
from z63_raw_precapture_preimages import SITES as PC_SITES
from z63_raw_precapture_preimages import assembly_rows as pc_assembly_rows
from z63_raw_precapture_preimages import validate as validate_raw_precapture
from z63_wav_shutter_preimages import SITES as WAV_SITES
from z63_wav_shutter_preimages import assembly_rows as wav_assembly_rows
from z63_wav_shutter_preimages import validate as validate_wav_shutter
import z63_safe_format_preimages as safe_format_preimages
import z63_c6_preimages as c6_preimages_mod
import z63_c24_preimages as c24_preimages_mod
import z63_dehaze_preimages as dehaze_preimages_mod
import z63_fn3_layout


MENU_ROUTES = (
    ('page', 0x403edb18, 52, '00bc14103c5f91003185846a0eaaafa473b32de86fe2948b4707f8b833532204'),
    ('text', 0x40339f30, 108, '366c1a304e32e745c6f2641d084d2c334960f26e895eb9b35d98a02f863af2ce'),
    ('font', 0x40339f9c, 200, '0c1592ce35acd62495eb0db2855bdbc463db8e173f39c63e71f55a7a570ec5e9'),
    ('navigate', 0x403c0464, 16, 'f6cefc70ffdb159bac2c5e629dd86637f8fb701a59dc51f827ffd429a3ba3d31'),
)

NOR_SITES = (
    0x40d71868, 0x40d7189c, 0x40d718a8,
    0x40ca86fc, 0x401701cc, 0x40170194, 0x40170138,
)

# C2.01 directory wrappers from the previous Z63 port's serialized read path.
DIRECTORY_CALLS = {'open': 0x402e695c, 'next': 0x402e6a0c, 'close': 0x402e6a5c}
JOURNAL_CALLS = (
    ('open', 0x402e3674, 96, 'a06921944206e714eec637b7e697852e152841aceab1e39b476bc123db37b407'),
    ('write', 0x402e37e0, 108, 'e8e49a316f3abbed4a947956b84e085a1b2e1509a9fbe8dca0484204b8e77d13'),
    ('remove', 0x402e673c, 72, '26cd8246cea1c8210cf8cf032804c52086f088f946a0f5f7e75492cbd3753beb'),
)
CARD_FS_CALLS = (
    ('fx_z63_pixel_card_rename', 0x402e66ec, 80, '86b493d0628fd8bd3ba8d5849828408fd30595d5eda7bf5babc774630032ce56'),
    ('fx_z63_card_mkdir', 0x402e68cc, 72, 'b448e77f4f4da4a5b3b5ef58d40d87897a81c13fd61fe439fa3538a585778828'),
    ('fx_z63_card_seek64', 0x402e38bc, 112, '560b6277f021162c9d7e403f5e965a8669b9c0fdc8cd9ad29d4dcb6d33446f78'),
    ('directory_open', 0x402e695c, 80, 'c90d4e109d475c9a51ae5247599d96fab8a105b448b7a07726df4744ec72722c'),
    ('directory_next', 0x402e6a0c, 80, '201f324f80a8ab463984db55c5fea5a0c0224070124917fa85a012a39d848d15'),
    ('directory_close', 0x402e6a5c, 72, 'dc2d6f82e165d89e8ea2c5249058c7ed9fa04b7d1a1e28586d7611ba9d5e511c'),
)
RAW_CALLS = (
    ('setting_get', 0x403ffcd0, 4, '46ddad87c3894407756c6f2563431fa6563d5a8dad4e12ec7dce2b0c04c308a8'),
    ('index_get', 0x40505ac0, 268, '057774775ba5745c7c77639e95325be38d120b87e448ed56b824de112557f1c6'),
    ('index_set', 0x404fc5b8, 332, '85bc8d554fc44489c0d94be6cd55a2734c3948a4a3966047997c4c8ce1b9a5a7'),
    (None, 0x403ffce8, 8, '5e4289e16254b4bb1aa35f4e59f8b363714a650a6c2a6dd81b26c04d4d5fb6b7'),
    (None, 0x42bb5e9a, 13, '304a9d6bbab711eb0f4ed17966632925eb8c15cde686316254154f8f0898e401'),
)
WORKER_ENTRY_POINTS = ('fx_z63_worker_start', 'fx_z63_worker_request_stop',
                       'fx_z63_worker_phase', 'fx_z63_worker_ui_receipts')
COLOR_READ_LEAF = 0x41006700
COLOR_WRITE_LEAF = 0x403ffcd4
COLOR_WINDOWS = (
    (COLOR_READ_LEAF, 0xe8, 'c755965e4e4d48e574ae1a0b7b17b231ad7cba6c7429fa8642110d7f6c78c790'),
    (0x41007760, 28, '78b71edcee72599955198253e47da2d6f9fc4412d397b7e1629500c85d20a311'),
    (0x41003D6C, 24, 'b12bbc51b1565b62f22ab26ff47a846ffb3d8e3d50e71ce950cd2598b0b95c2a'),
    (0x410A236C, 16, 'ef4945e7c4022c3dae585bea96efc502415a4d264ea4819ad6b2b26eed60938d'),
    (0x410A2544, 20, 'c2b87aa96acb8aa728fa0fb9aaf0cccace63b82e4b6045a5db8b90712259b518'),
    (0x410A55EC, 40, '50765d81e336138014fcbe998139b8671836f8cb12579772c6afa6bc268cf4bb'),
    (0x441D4AF8, 36, '1423980428226cc1fbd42142d49c0e5a670d37d9af907202a2b5825a6d477c58'),
    (0x40608864, 52, '447ea43303eb2b8a1beb0f9360221eba4e8a63206d9c7546d78ca8ade0cf8030'),
    (0x4061A254, 64, 'c92564a9f4b63250f40fd06e6d00cf950414f4d2ef706cd3ebc92c7c5702ab82'),
)

VIDEO_CALLS = (
    ('get', 0x41006700, 232, 'c755965e4e4d48e574ae1a0b7b17b231ad7cba6c7429fa8642110d7f6c78c790'),
    ('set', 0x403ffcd4, 4, 'd0550cd0859c0d7954b373bebe773846df3ed118679a5f808dfe3845e0425df7'),
    ('monitor', 0x403ff684, 40, '530343a0877ed5c700f33415f54c93d1694df9fe490dd30fa4942df8c83783c1'),
    (None, 0x410df3d0, 180, 'eded3cc5b8f148762ec9ca7422ca12df3c2b40a5a321f650787e77f5a2465aed'),
    (None, 0x40e45a00, 148, '71486127cb04be1dd64388bd728e95686b3a45ca813ed84b1a7b78fd8e3b8b36'),
    (None, 0x4059d1b4, 48, '61951778c4e2bf076afc998200b417d08fb24a11a50fe798b973385a139406ae'),
)

LOG_DISPLAY_ROUTES = (
    (0x402f844c, 0x9400033d, 1, 'fx_log_value1'),
    (0x402f87dc, 0x940002c7, 1, 'fx_log_value2'),
    (0x40329cb4, 0x94003f6b, 1, 'fx_log_index'),
    (0x40336db4, 0x94000b2b, 1, 'fx_log_index'),
    (0x40336f3c, 0x94000ac9, 1, 'fx_log_index'),
    (0x4034eaec, 0x97ffabdd, 1, 'fx_log_index'),
    (0x4059037c, 0x97f9d8d3, 1, 'fx_log_label'),
    (0x4059043c, 0x97f9d8a3, 1, 'fx_log_label'),
    (0x404310a8, 0x14000040, 0, 'fx_log_lv'),
)
LOG_DISPLAY_FLAGS = (
    '--defsym=fx_log_stock_label=0x404066c8',
    '--defsym=fx_log_stock_lv=0x404311a8',
    '--defsym=fx_log_stock_index=0x40339a60',
    '--defsym=fx_log_stock_value1=0x402f9140',
    '--defsym=fx_log_stock_value2=0x402f92f8',
)
PHOTO_ENHANCE_ROUTES = (
    (0x403ffcd4, 0x14337dbf, 0, 'fx_z63_photo_exposure_gate'),
    (0x406294a8, 0x34000080, 0, 'fx_z63_photo_lenr_gate'),
)
PHOTO_ENHANCE_FLAGS = (
    '--defsym=fx_z63_photo_stock_set=0x410df3d0',
    '--defsym=fx_z63_photo_stock_lenr_run=0x406294ac',
    '--defsym=fx_z63_photo_stock_lenr_skip=0x406294b8',
)

RECORD_ROUTES = (
    (0x40e705bc, 0x9407592c, 1, 'fx_z63_record_resv_gate'),
    (0x40e709f0, 0x9407586c, 1, 'fx_z63_record_release_gate'),
    (0x40e7eb10, 0x94076ef7, 1, 'fx_z63_record_pair_gate'),
    (0x4104452c, 0x94005870, 1, 'fx_z63_record_pair_gate'),
    (0x41058bcc, 0x940006c8, 1, 'fx_z63_record_pair_gate'),
    (0x41058e20, 0x94000633, 1, 'fx_z63_record_pair_gate'),
    (0x4105a338, 0x940000ed, 1, 'fx_z63_record_pair_gate'),
    (0x4105ee5c, 0x97ffee24, 1, 'fx_z63_record_pair_gate'),
    (0x4105f1e4, 0x97ffed42, 1, 'fx_z63_record_pair_gate'),
    (0x40412770, 0x14311fdf, 0, 'fx_z63_record_pair_gate'),
    (0x40cc56a0, 0x97feb1f2, 1, 'fx_z63_record_reg_gate'),
    (0x40cc4e60, 0x97feb402, 1, 'fx_z63_record_bld_gate'),
    (0x40e5ad54, 0x97f9a6fa, 1, 'fx_z63_record_stop_gate'),
    (0x41054498, 0x9400298e, 1, 'fx_z63_record_ead0_gate'),
    (0x41054e68, 0x9400271a, 1, 'fx_z63_record_ead0_gate'),
    (0x41054f50, 0x940026e0, 1, 'fx_z63_record_ead0_gate'),
    (0x41055374, 0x940025d7, 1, 'fx_z63_record_ead0_gate'),
    (0x410555f8, 0x94002536, 1, 'fx_z63_record_ead0_gate'),
    (0x41054d38, 0x94002777, 1, 'fx_z63_record_eb14_gate'),
    (0x41054e20, 0x9400273d, 1, 'fx_z63_record_eb14_gate'),
    (0x402fcd78, 0x97fffc3b, 1, 'fx_z63_record_rate_gate'),
    (0x402fd5ac, 0x97fffa2e, 1, 'fx_z63_record_rate_gate'),
    (0x402ffe0c, 0x97fff016, 1, 'fx_z63_record_rate_gate'),
    (0x402fb934, 0x1400014c, 0, 'fx_z63_record_rate_gate'),
    (0x4105d738, 0x1400016a, 0, 'fx_z63_record_geom_d738'),
    (0x4105dcf0, 0x14000126, 0, 'fx_z63_record_geom_dcf0'),
    (0x4105df5c, 0x14000085, 0, 'fx_z63_record_geom_df5c'),
)

NRAW_ROUTES = (
    (0x40e678c4, 0x94000112, 1, 'fx_z63_nraw_budget_gate'),
    (0x40e67a4c, 0x940000b0, 1, 'fx_z63_nraw_budget_gate'),
    (0x40d2225c, 0xf9000a68, 0, 'fx_z63_nraw_row_store_gate'),
)
NRAW_FLAGS = (
    '--defsym=fx_z63_r3d_row_epilog=0x40d22260',
)

PHOTO_ENTRY_ROUTES = (
    ('nef45', 0x4071D868, 0xD10103FF, 'fx_z63_photo_nef45_hook'),
    ('nef0b', 0x4071B0C0, 0xD10103FF, 'fx_z63_photo_nef0b_hook'),
    ('nefxmp', 0x40718C3C, 0xF81D0FFE, 'fx_z63_photo_nefxmp_hook'),
)

# Write the effective SDR HEIF mode after the stock snapshot -> ctx copy.
# The site is the BL immediately following the ctx+0x2FC mode store.
PHOTO_SDR_ROUTES = (
    (0x41051CDC, 0x940000F5, 1, 'fx_z63_photo_sdr_ctx_gate'),
)
PHOTO_SDR_FLAGS = (
    '--defsym=fx_z63_photo_sdr_stock_ctx=0x410520B0',
)

PHOTO_LOG_ROUTES = (
    (0x41121670, 0x940016F8, 1, 'fx_z63_photo_log_curve'),
    (0x41125890, 0x94000670, 1, 'fx_z63_photo_log_curve'),
)
PHOTO_LOG_FLAGS = (
    '--defsym=fx_z63_photo_log_stock_curve=0x41127250',
)

# Card-slot task op-8 arm: the one BL 0x402E6474 every recorded byte goes
# through. The gate only counts when the Fenestra master switch is On.
# e-VR msg10 gyro hook. Keep the route gated until the Port is admitted.
GYRO_ROUTES = (
    (0x41025464, 0x14000009, 0, "fx_z63_gyro_evr_gate"),
)

MOVIE_TRACE_ROUTES = (
    (0x402e2704, 0x94000f5c, 1, 'fx_z63_movie_write_trace_gate'),
    # exFAT open/create thunks: track only .MOV/.NEV handles opened while recording.
    (0x40905b48, 0x2a1f03e3, 0, 'fx_z63_movie_open_trace_gate'),
    (0x40905de0, 0x52800023, 0, 'fx_z63_movie_create_trace_gate'),
    # Card-slot close wrapper: flush tracked movie handles before Safe Stop closes them.
    (0x402e6240, 0xf81e0ffe, 0, 'fx_z63_movie_close_trace_gate'),
    # Periodic temperature sampler and over-temperature event dispatch.
    (0x4042892c, 0x97ffa694, 1, 'fx_z63_thermal_sample_trace_gate'),
    (0x40f5c764, 0x94001c58, 1, 'fx_z63_thermal_event_trace_gate'),
)
MOVIE_TRACE_FLAGS = (
    '--defsym=fx_z63_movie_stock_write=0x402e6474',
    '--defsym=fx_z63_thermal_stock_sample=0x4041237c',
    '--defsym=fx_z63_thermal_stock_event=0x40f638c4',
    '--defsym=fx_z63_movie_stock_stop=0x40f8e518',
    '--defsym=fx_z63_movie_stock_flush=0x402e6318',
)

# In-camera Safe Format: the A:/SD storage class dispatches its format through
# the single BL 0x40328388 -> 0x402e428c (file-service opcode 0x1e). Slot 1
# (B:/XQD, opcode 0x18 at 0x403284f4) is never routed and stays stock.
SAFE_FORMAT_GATE = 'fx_z63_safe_format_gate_thunk'
SAFE_FORMAT_SYMBOLS = {'rmdir': 'fx_z63_safe_format_rmdir',
                       'setattr': 'fx_z63_safe_format_setattr'}

def safe_format_routes(original):
    sites = safe_format_preimages.validate(original)
    # Only the slot-0 site is routed; format.slot1 stays stock by design.
    _name, site, _target, word, _function, _digest = sites[0]
    routes = [(site, word, 1, SAFE_FORMAT_GATE, False)]
    flags = []
    table = safe_format_preimages.SLOT_CONTEXT_TABLE
    stride = safe_format_preimages.SLOT_CONTEXT_STRIDE
    route_source = (ROOT / 'src/platform/z63_c201/safe_format_routes.S').read_text(encoding='ascii')
    if f'.quad {table:#x}, {table + stride:#x}' not in route_source:
        raise ValueError('safe_format_routes.S slot rows drifted from the pinned getter')
    for name, address, size, digest in safe_format_preimages.FS_CALLS:
        if sha(original[address - BASE:address - BASE + size]) != digest:
            raise ValueError(f'Z6III C2.01 safe-format {name} preimage differs')
        symbol = SAFE_FORMAT_SYMBOLS.get(name)
        if symbol:
            flags.append(f'--defsym={symbol}={address:#x}')
    return routes, flags

# CardService media-removal paths in C2.01. The remount call is observed before
# the shared error translator, whose eight callers all receive the same
# transparent wrapper. No stock return value or argument is changed.
MEDIA_GUARD_ROUTES = (
    (0x402e40f8, 0x94000876, 1, 'fx_z63_media_remount_trace_gate'),
    (0x402e2df0, 0x94000765, 1, 'fx_z63_media_suspend_trace_gate'),
    (0x402e2fec, 0x940006e6, 1, 'fx_z63_media_suspend_trace_gate'),
    (0x402e3120, 0x94000699, 1, 'fx_z63_media_suspend_trace_gate'),
    (0x402e4168, 0x94000287, 1, 'fx_z63_media_suspend_trace_gate'),
    (0x402e44dc, 0x940001aa, 1, 'fx_z63_media_suspend_trace_gate'),
    (0x402e466c, 0x94000146, 1, 'fx_z63_media_suspend_trace_gate'),
    (0x402e487c, 0x940000c2, 1, 'fx_z63_media_suspend_trace_gate'),
    (0x402e4b40, 0x94000011, 1, 'fx_z63_media_suspend_trace_gate'),
)
MEDIA_GUARD_FLAGS = (
    '--defsym=fx_z63_media_stock_xlate=0x402e4b84',
    '--defsym=fx_z63_media_stock_remount=0x402e62d0',
)

H265_SITES = (
    (0x402fbfcc, 0x4163b5c0, 0, 'fx_z63_h265_selector_gate'),
    (0x402ff284, 0x402ffa48, 1, 'fx_z63_h265_rate_gate'),
)
PC_TARGETS = {
    'pc.mark': 'fx_z63_pc_mark',
    'pc.keep': 'fx_z63_pc_keep_gate',
    'pc.restore': 'fx_z63_pc_restore_gate',
    'pc.fill': 'fx_z63_pc_fill',
    'pc.qmenu_icon_read': 'fx_z63_pc_quality_read',
    'pc.view_q_read_a': 'fx_z63_pc_quality_read',
    'pc.view_q_read_b': 'fx_z63_pc_quality_read',
    'pc.ui_batch_get': 'fx_z63_pc_quality_batch',
}
PC_FLAGS = (
    '--defsym=fx_z63_pc_stock_mark=0x40f703d4',
    '--defsym=fx_z63_pc_stock_free=0x41045c14',
    '--defsym=fx_z63_pc_stock_now=0x40c7a5f0',
    '--defsym=fx_z63_pc_stock_fill=0x40e91e44',
    '--defsym=fx_z63_pc_stock_setting_get=0x403ffcd0',
    '--defsym=fx_z63_pc_stock_batch_get=0x406d9b90',
)
PC_ENTRY_GATES = {
    'pc.hsfc_entry': ('pc_hsfc', 'fx_z63_pc_hsfc'),
    'pc.star': ('pc_star', 'fx_z63_pc_star_gate'),
    'pc.tier': ('pc_tier', 'fx_z63_pc_tier_gate'),
}

DESQ_TARGETS = {
    'desq.window.view': 'fx_z63_desq_window',
    'desq.window.frame': 'fx_z63_desq_window',
    'desq.stop.event': 'fx_z63_desq_stop_event',
    'desq.mask.a': 'fx_z63_desq_mask_gate',
    'desq.mask.b': 'fx_z63_desq_mask_gate',
    'desq.af.0': 'fx_z63_desq_af',
    'desq.af.1': 'fx_z63_desq_af',
    'desq.af.2': 'fx_z63_desq_af',
    'desq.af.3': 'fx_z63_desq_af',
    'desq.touch.0': 'fx_z63_desq_touch',
    'desq.touch.1': 'fx_z63_desq_touch',
    'desq.touch.2': 'fx_z63_desq_touch',
    'desq.touch.3': 'fx_z63_desq_touch',
    'desq.touch.4': 'fx_z63_desq_touch',
    'desq.lit': 'fx_z63_desq_lit',
    'desq.pb.0': 'fx_z63_desq_pb_fit',
    'desq.pb.1': 'fx_z63_desq_pb_fit',
    'desq.pb.2': 'fx_z63_desq_pb_fit',
    'desq.pb.3': 'fx_z63_desq_pb_fit',
    'desq.pb.4': 'fx_z63_desq_pb_fit',
    'desq.pb.5': 'fx_z63_desq_pb_fit',
    'desq.pb.6': 'fx_z63_desq_pb_fit',
    'desq.pb.7': 'fx_z63_desq_pb_fit',
}
DESQ_FLAGS = (
    '--defsym=fx_z63_desq_stock_window=0x411894d8',
    '--defsym=fx_z63_desq_stock_af=0x40394e88',
    '--defsym=fx_z63_desq_stock_touch=0x4045c1fc',
    '--defsym=fx_z63_desq_stock_lit=0x403ff1b0',
    '--defsym=fx_z63_desq_stock_pb_fit=0x4074aa30',
    '--defsym=fx_z63_desq_stock_memcmp=0x4163b3c0',
    '--defsym=fx_z63_desq_stock_mode=0x40f62768',
)
ITEM51_RUNTIME_TARGETS = {
    'nlog.nr.r115': ('fx_z63_nlog_nr_r115', 1),
    'nlog.nr.frame': ('fx_z63_nlog_nr_frame', 1),
    'viewassist.matrix': ('fx_z63_view_assist_matrix', 0),
    'viewassist.curve': ('fx_z63_view_assist_curves', 0),
}
ITEM51_RUNTIME_FLAGS = (
    '--defsym=fx_z63_nlog_nr_stock_r115=0x403ffcd0',
    '--defsym=fx_z63_nlog_nr_stock_level=0x40f0c1d8',
    '--defsym=fx_z63_nlog_nr_stock_frame=0x40f1d988',
    '--defsym=fx_z63_view_assist_matrix_resume=0x402d8ee8',
    '--defsym=fx_z63_view_assist_curve_resume=0x402d907c',
)
BL_TARGETS = {
    'bl.gain': ('fx_z63_blacklevel_gain', False),
    'bl.publish': ('fx_z63_blacklevel_publish', True),
    'bl.pass': ('fx_z63_blacklevel_pass', True),
    'bl.start.a': ('fx_z63_blacklevel_start', True),
    'bl.start.b': ('fx_z63_blacklevel_start', True),
    'bl.capture': ('fx_z63_blacklevel_capture', True),
    'bl.menu.row_show': ('fx_z63_bl_menu_row_show', True),
    'bl.menu.row_value': ('fx_z63_bl_menu_row_value', True),
    'bl.menu.offset': ('fx_z63_bl_menu_offset', True),
    'bl.menu.addable.a': ('fx_z63_bl_menu_addable', True),
    'bl.menu.addable.b': ('fx_z63_bl_menu_addable', True),
}
BL_FLAGS = (
    '--defsym=fx_z63_bl_stock_gain=0x4116d4dc',
    '--defsym=fx_z63_bl_stock_send=0x4116d570',
    '--defsym=fx_z63_bl_stock_publish=0x41169ac0',
    '--defsym=fx_z63_bl_stock_pass=0x4116a4e0',
    '--defsym=fx_z63_bl_stock_dispatch=0x4116d0b8',
    '--defsym=fx_z63_bl_stock_row_state=0x403c2f78',
    '--defsym=fx_z63_bl_stock_row_value=0x4052c900',
    '--defsym=fx_z63_bl_stock_cs_offset=0x4052e988',
    '--defsym=fx_z63_bl_stock_addable=0x405a81d8',
)
AF_OVERLAY_TARGETS = {
    'af.gate.photo': ('fx_z63_af_overlay_gate_context', True),
    'af.gate.video': ('fx_z63_af_overlay_gate_context', True),
}
AF_OVERLAY_FLAGS = (
    '--defsym=fx_z63_af_overlay_stock_context=0x40509bdc',
    '--defsym=fx_z63_af_overlay_stock_setting_get=0x403ffcd0',
)
H265_FLAGS = (
    '--defsym=fx_z63_h265_stock_copy=0x4163b5c0',
    '--defsym=fx_z63_h265_stock_rate=0x402ffa48',
)
WAV_FLAGS = (
    '--defsym=fx_z63_wav_stock_play=0x40e40b2c',
)

OPENGATE_ROUTES = (
    ('frame.cursor', 'fx_z63_frame_cursor'),
    ('frame.mark', 'fx_z63_frame_mark'),
    ('frame.select', 'fx_z63_frame_select'),
    ('frame.row.50k6', 'fx_z63_frame_row_state'),
    ('frame.row.30k6', 'fx_z63_frame_row_state'),
    ('frame.row.25k6', 'fx_z63_frame_row_state'),
    ('frame.row.24k6', 'fx_z63_frame_row_state'),
    ('frame.row.504k', 'fx_z63_frame_row_state'),
    ('frame.row.304k', 'fx_z63_frame_row_state'),
    ('frame.row.254k', 'fx_z63_frame_row_state'),
    ('frame.row.244k', 'fx_z63_frame_row_state'),
    ('frame.row.h8.30', 'fx_z63_frame_row_state'),
    ('frame.row.h8.25', 'fx_z63_frame_row_state'),
    ('frame.row.h8.24', 'fx_z63_frame_row_state'),
    ('frame.row.h10.30', 'fx_z63_frame_row_state'),
    ('frame.row.h10.25', 'fx_z63_frame_row_state'),
    ('frame.row.h10.24', 'fx_z63_frame_row_state'),
    ('geom.plan.bl', 'fx_z63_opengate_plan'),
    ('geom.plan.tail', 'fx_z63_opengate_plan'),
    ('nraw.header.0', 'fx_z63_opengate_nraw_header'),
    ('nraw.header.1', 'fx_z63_opengate_nraw_header'),
    ('geom.replan', 'fx_z63_opengate_replan'),
    ('geom.sens_copy', 'fx_z63_opengate_sens'),
    ('geom.dims.0', 'fx_z63_opengate_dims'),
    ('geom.dims.1', 'fx_z63_opengate_dims'),
    ('geom.dims.2', 'fx_z63_opengate_dims'),
    ('geom.dims.3', 'fx_z63_opengate_dims'),
    ('geom.dims.4', 'fx_z63_opengate_dims'),
    ('geom.tail.d78c', 'fx_z63_og_tail_d78c'),
    ('geom.tail.d804', 'fx_z63_og_tail_d804'),
    ('geom.tail.da18', 'fx_z63_og_tail_da18'),
    ('geom.eb40.0', 'fx_z63_opengate_leaf_eb40'),
    ('geom.eb40.1', 'fx_z63_opengate_leaf_eb40'),
    ('geom.eb40.2', 'fx_z63_opengate_leaf_eb40'),
    ('geom.eb40.3', 'fx_z63_opengate_leaf_eb40'),
    ('geom.eb40.4', 'fx_z63_opengate_leaf_eb40'),
    ('geom.ebc0.0', 'fx_z63_opengate_leaf_ebc0'),
    ('geom.ebc0.1', 'fx_z63_opengate_leaf_ebc0'),
    ('geom.ec38.0', 'fx_z63_opengate_leaf_ec38'),
    ('geom.ec38.1', 'fx_z63_opengate_leaf_ec38'),
    ('geom.ec38.2', 'fx_z63_opengate_leaf_ec38'),
    ('geom.ee00.0', 'fx_z63_opengate_leaf_ee00'),
    ('geom.ee00.1', 'fx_z63_opengate_leaf_ee00'),
    ('geom.ee00.2', 'fx_z63_opengate_leaf_ee00'),
    ('geom.ee00.3', 'fx_z63_opengate_leaf_ee00'),
    ('geom.ee00.4', 'fx_z63_opengate_leaf_ee00'),
    ('geom.ee00.5', 'fx_z63_opengate_leaf_ee00'),
    ('geom.ee00.6', 'fx_z63_opengate_leaf_ee00'),
    ('geom.ee00.7', 'fx_z63_opengate_leaf_ee00'),
    ('geom.ee00.8', 'fx_z63_opengate_leaf_ee00'),
    ('geom.ee00t.0', 'fx_z63_opengate_leaf_ee00'),
    ('geom.ee00t.1', 'fx_z63_opengate_leaf_ee00'),
    ('geom.ee00t.2', 'fx_z63_opengate_leaf_ee00'),
    ('geom.cls.0', 'fx_z63_opengate_classify'),
    ('geom.cls.1', 'fx_z63_opengate_classify'),
    ('geom.cls.2', 'fx_z63_opengate_classify'),
    ('geom.cls.3', 'fx_z63_opengate_classify'),
    ('geom.cls.4', 'fx_z63_opengate_classify'),
    ('geom.cls.5', 'fx_z63_opengate_classify'),
    ('geom.cls.6', 'fx_z63_opengate_classify'),
    ('geom.cls.7', 'fx_z63_opengate_classify'),
    ('geom.cls.8', 'fx_z63_opengate_classify'),
    ('geom.cls.9', 'fx_z63_opengate_classify'),
    ('geom.cls.10', 'fx_z63_opengate_classify'),
    ('geom.cls.11', 'fx_z63_opengate_classify'),
    ('geom.cls.12', 'fx_z63_opengate_classify'),
    ('geom.cls.13', 'fx_z63_opengate_classify'),
    ('geom.cls.14', 'fx_z63_opengate_classify'),
    ('geom.cls.15', 'fx_z63_opengate_classify'),
    ('geom.cls.16', 'fx_z63_opengate_classify'),
    ('imenu.strip', 'fx_z63_imenu_strip'),
    ('imenu.labels', 'fx_z63_imenu_labels'),
    ('imenu.title0', 'fx_z63_imenu_bind0'),
    ('imenu.title1', 'fx_z63_imenu_bind1'),
    ('imenu.cur', 'fx_z63_imenu_dial_cur_gate'),
    ('imenu.prev', 'fx_z63_imenu_prev'),
    ('imenu.next', 'fx_z63_imenu_next'),
    ('imenu.apply', 'fx_z63_imenu_apply'),
    ('imenu.match', 'fx_z63_imenu_match'),
    ('af.family.0', 'fx_z63_af_family'),
    ('af.family.1', 'fx_z63_af_family'),
    ('af.family.2', 'fx_z63_af_family'),
    ('af.family.3', 'fx_z63_af_family'),
    ('af.family.4', 'fx_z63_af_family'),
    ('af.family.5', 'fx_z63_af_family'),
    ('af.family.6', 'fx_z63_af_family'),
    ('af.area.get', 'fx_z63_af_area'),
    ('af.grid.0', 'fx_z63_af_grid'),
    ('af.grid.1', 'fx_z63_af_grid'),
    ('af.grid.2', 'fx_z63_af_grid'),
    ('af.grid.3', 'fx_z63_af_grid'),
    ('af.grid.4', 'fx_z63_af_grid'),
    ('af.grid.5', 'fx_z63_af_grid'),
    ('af.grid.6', 'fx_z63_af_grid'),
    ('af.grid.7', 'fx_z63_af_grid'),
    ('af.grid.8', 'fx_z63_af_grid'),
    ('af.grid.9', 'fx_z63_af_grid'),
    ('af.grid.10', 'fx_z63_af_grid'),
    ('af.grid.11', 'fx_z63_af_grid'),
    ('af.grid.12', 'fx_z63_af_grid'),
    ('af.zoom.0', 'fx_z63_af_zoom'),
    ('af.zoom.1', 'fx_z63_af_zoom'),
    ('af.zoom.2', 'fx_z63_af_zoom'),
    ('af.zoom.3', 'fx_z63_af_zoom'),
    ('af.zoom.4', 'fx_z63_af_zoom'),
    ('af.bounds.0', 'fx_z63_af_bounds'),
    ('af.bounds.1', 'fx_z63_af_bounds'),
    ('af.display', 'fx_z63_af_disp'),
    ('af.lit', 'fx_z63_af_lit'),
)
OPENGATE_FLAGS = (
    '--defsym=fx_z63_af_stock_family=0x4105d31c',
    '--defsym=fx_z63_af_stock_prop=0x40f0c0b0',
    '--defsym=fx_z63_af_stock_grid=0x40f286ac',
    '--defsym=fx_z63_af_stock_zoom_get=0x403ffcd0',
    '--defsym=fx_z63_af_stock_bounds=0x403973a4',
    '--defsym=fx_z63_af_stock_disp=0x4105aa10',
    '--defsym=fx_z63_af_stock_lit=0x40f1605c',
    '--defsym=fx_z63_og_stock_row_state=0x403c2f78',
    '--defsym=fx_z63_og_stock_cursor=0x403c0f8c',
    '--defsym=fx_z63_og_stock_mark=0x403c0ffc',
    '--defsym=fx_z63_og_stock_lookup=0x403fefe0',
    '--defsym=fx_z63_og_stock_plan=0x4105d07c',
    '--defsym=fx_z63_og_stock_nraw_header=0x4109e61c',
    '--defsym=fx_z63_og_stock_applier=0x40f6f014',
    '--defsym=fx_z63_og_stock_dims=0x4105b32c',
    '--defsym=fx_z63_og_stock_memcpy=0x4163b5c0',
    '--defsym=fx_z63_og_stock_leaf_eb40=0x4105eb40',
    '--defsym=fx_z63_og_stock_leaf_ebc0=0x4105ebc0',
    '--defsym=fx_z63_og_stock_leaf_ec38=0x4105ec38',
    '--defsym=fx_z63_og_stock_leaf_ee00=0x4105ee00',
    '--defsym=fx_z63_og_stock_classify=0x41175e5c',
    '--defsym=fx_z63_og_stock_sz_dd44=0x4105dd44',
    '--defsym=fx_z63_og_stock_sz_e078=0x4105e078',
    '--defsym=fx_z63_og_stock_sz_e184=0x4105e184',
    '--defsym=fx_z63_im_stock_strip=0x404c5e28',
    '--defsym=fx_z63_im_stock_labels=0x404793e4',
    '--defsym=fx_z63_im_stock_match=0x40506010',
    '--defsym=fx_z63_im_stock_prev=0x40504c14',
    '--defsym=fx_z63_im_stock_next=0x40504c88',
    '--defsym=fx_z63_im_stock_apply=0x403ffcec',
    '--defsym=fx_z63_im_stock_bind=0x404054fc',
    '--defsym=fx_z63_im_stock_clear=0x40405598',
    '--defsym=fx_z63_im_stock_set=0x40409f44',
    '--defsym=fx_z63_im_stock_text_store=0x404066c8',
)

RECORD_FLAGS = (
    '--defsym=fx_z63_record_stock_reserve=0x41046a6c',
    '--defsym=fx_z63_record_stock_pair=0x4105a6ec',
    '--defsym=fx_z63_record_stock_writer=0x40c71e68',
    '--defsym=fx_z63_record_stock_stop=0x40cc493c',
    '--defsym=fx_z63_record_stock_ead0=0x4105ead0',
    '--defsym=fx_z63_record_stock_eb14=0x4105eb14',
    '--defsym=fx_z63_record_stock_rate=0x402fbe64',
    '--defsym=fx_z63_record_stock_nctg=0x40707244',
    '--defsym=fx_z63_record_stock_release=0x41046ba0',
    '--defsym=fx_z63_record_geom_dce0=0x4105dce0',
    '--defsym=fx_z63_record_geom_e188=0x4105e188',
    '--defsym=fx_z63_record_geom_e184=0x4105e184',
    '--defsym=fx_z63_record_geom_e170=0x4105e170',
)

PRO_RES_SITES = (
    (0x40d22b7c, 0x40d220d4, 'fx_z63_prores_type_gate'),
    (0x40cefd38, 0x40ce5c60, 'fx_z63_prores_template_gate'),
)
PRO_RES_FLAGS = (
    '--defsym=fx_z63_prores_stock_type=0x40d220d4',
    '--defsym=fx_z63_prores_stock_template=0x40ce5c60',
    '--defsym=fx_z63_prores_stock_fourcc=0x40ce5e04',
    '--defsym=fx_z63_prores_stock_nctg=0x40707038',
)
PRORES_ROW_ROUTES = (
    (0x40d223f0, 0xf9000a68, 0, 'fx_z63_prores_row_store_gate'),
)
PRORES_ROW_FLAGS = (
    '--defsym=fx_z63_prores_row_epilog=0x40d223f4',
)

# Route B (2.39:1 / 65:24 still crop). The code ships in every package so the
# default-off `photo_tools` catalog feature has something to arm; setting
# FENESTRA_Z63_ROUTE_B=0 compiles it out. Only the four verified private
# consumption BL sites are listed; the shared getters, S+0x390/C+0x26C and
# P+0x30 are never patched in place.
ROUTE_B_SITES = (
    (0x40e8f278, 0x40e60064, 'fx_z63_photo_routeb_jpeg_gate'),
    (0x40e8f764, 0x40e5fd64, 'fx_z63_photo_routeb_heif_gate'),
    (0x40e7a570, 0x41058664, 'fx_z63_photo_routeb_lv_gate'),
    (0x40fdd540, 0x41050128, 'fx_z63_photo_routeb_af_gate'),
)
ROUTE_B_FLAGS = (
    '--defsym=fx_z63_photo_routeb_stock_jpeg=0x40e60064',
    '--defsym=fx_z63_photo_routeb_stock_heif=0x40e5fd64',
    '--defsym=fx_z63_photo_routeb_stock_lv=0x41058664',
    '--defsym=fx_z63_photo_routeb_stock_af=0x41050128',
    '--defsym=fx_z63_photo_routeb_alloc=0x40d32d00',
    '--defsym=fx_z63_photo_routeb_release=0x40d32d40',
)


# R3D NE is applied/restored at runtime (extension gate), never as a route-table
# entry.  These 26 sites and the 0x400-byte W2 cave must stay disjoint from
# every link-time route (record/OpenGate, N-RAW, H.265, ProRes, Desqueeze, PTP).
R3D_NE_SITES = (
    0x40519a20, 0x40519a28, 0x40519a30, 0x40519a38, 0x40519a44,
    0x403b3d0c, 0x406ddc14, 0x406ddc38, 0x40e99364, 0x40761cd0,
    0x40761d14, 0x407618ec, 0x40761944, 0x40762658, 0x40762674,
    0x40d1b764, 0x40cf003c, 0x40cf007c, 0x40cf0080, 0x40cf0084,
    0x40cf0088, 0x4035268c, 0x403526a8, 0x408bc518, 0x40ceb32c,
    0x408bc4b0,
)
R3D_NE_CAVE = (0x416f0000, 0x400)

def r3d_ne_conflict_check(routes):
    cave_lo, cave_size = R3D_NE_CAVE
    if len(set(R3D_NE_SITES)) != len(R3D_NE_SITES):
        raise ValueError('duplicate R3D NE site')
    for site in R3D_NE_SITES:
        if cave_lo <= site < cave_lo + cave_size:
            raise ValueError(f'R3D NE site {site:#x} lies inside the W2 cave')
    for row in routes:
        site = row[0]
        if site in R3D_NE_SITES:
            raise ValueError(f'route {site:#x} collides with a runtime R3D NE site')
        if cave_lo <= site < cave_lo + cave_size:
            raise ValueError(f'route {site:#x} collides with the R3D NE cave')
    if not (cave_lo + cave_size <= 0x416f1000 or cave_lo >= 0x416f1800):
        raise ValueError('R3D NE cave overlaps the Log3G10 cave')


def video_flags(original):
    flags = []
    for name, address, size, digest in VIDEO_CALLS:
        if sha(original[address-BASE:address-BASE+size]) != digest:
            raise ValueError(f'Z6III C2.01 video preimage differs at {address:#x}')
        if name:
            flags.append(f'--defsym=fx_z63_video_native_{name}={address:#x}')
    return flags


def abs_stub(name, address):
    return (
        '.p2align 3', f'.global {name}', f'{name}:',
        'ldr x16,1f', 'br x16', f'1: .quad {address:#x}',
    )


def defsym_stubs(flags):
    code, rest = [], []
    for flag in flags:
        if flag.startswith('--defsym='):
            sym, val = flag[9:].split('=', 1)
            code.extend(abs_stub(sym, int(val, 0)))
        else:
            rest.append(flag)
    return code, rest


def gate(name, target, fallback):
    return (
        '.p2align 2', f'z63_{name}_gate:',
        'adrp x16,fx_card_port_phase', 'add x16,x16,:lo12:fx_card_port_phase',
        'ldar w17,[x16]', 'cbz w17,1f', 'ldp x16,x17,[sp],#16', f'b {target}',
        '1:', 'ldp x16,x17,[sp],#16', f'b {fallback}',
    )


# C2.01 stock pages extended by existing WLM services. The Setup descriptor
# is published once by the attach worker and needs no page callback.
MENU_STOCK_EXTENSIONS = (43, 44, 45, 0x92, 0x10a, 0x116, 0x117, 0x118,
                         0x169, 0x16a, 0x193, 0x266, 0x2ef, 0x33b)


def menu_filter(name, target, fallback):
    """Use only the two scratch registers saved by the existing veneer."""
    code = ['.p2align 2', f'z63_{name}_gate:',
            'adrp x16,fx_z63_ui_routes', 'add x16,x16,:lo12:fx_z63_ui_routes',
            'ldar w17,[x16]', 'cbz w17,1f']
    if name in ('text', 'font'):
        code += ['cmp w1,#3285', 'b.lt 1f']  # FENESTRA_TEXT
    elif name == 'page':
        code += ['cmp w0,#2', 'b.ne 1f', 'uxth w16,w1',
                 'cmp w16,#7,lsl #12', 'b.hs 2f', 'tbz w17,#1,1f']
        for page in MENU_STOCK_EXTENSIONS:
            code += [f'cmp w16,#{page}', 'b.eq 2f']
        code += ['b 1f']
    elif name == 'navigate':
        code += ['cmp w0,#7,lsl #12', 'b.lo 1f']
    else:
        raise ValueError(name)
    return (*code, '2:', 'ldp x16,x17,[sp],#16', f'b {target}',
            '1:', 'ldp x16,x17,[sp],#16', f'b {fallback}')


def menu_routes(original):
    code, routes, flags = [], [], []
    for name, address, length, digest in MENU_ROUTES:
        offset = address - BASE
        window = original[offset:offset + length]
        if sha(window) != digest:
            raise ValueError(f'Z6III C2.01 menu {name} preimage differs')
        # The first instruction of all four verified windows is PC independent.
        first = int.from_bytes(window[:4], 'little')
        fallback = f'fx_z63_{name}_original'
        resume = f'fx_z63_{name}_resume'
        # All diagnostic modes retain the four entry sites.
        mode = os.environ.get('FX_Z63_MENU_PASS', '')
        active = {'1': (), '3': ('page', 'navigate'), '4': ('text', 'font'),
                  '5': ('page',), '6': ('navigate',),
                  '7': ('text', 'font', 'navigate')}
        passthrough = mode in active and name not in active[mode]
        target = fallback if passthrough else f'fx_z63_menu_{name}'
        dispatch_gate = gate if mode else menu_filter
        code.extend((*dispatch_gate(name, target, fallback),
                     f'.global {fallback}', f'{fallback}:', f'.inst {first:#x}', f'b {resume}',
                     *abs_stub(resume, address + 4)))
        routes.append((address, first, 0, f'z63_{name}_gate', True))
    return code, routes, flags


def ptp_routes(original, out):
    report = verify_ptp(original)
    code, routes, flags = [], [], []
    for name, address, length, digest in PTP_HOOKS:
        window = original[address - BASE:address - BASE + length]
        first = int.from_bytes(window[:4], "little")
        fallback = f"fx_z63_ptp_original_{name}"
        wrapper = f"fx_z63_ptp_{name}"
        code.extend(gate("ptp_" + name, wrapper, fallback))
        routes.append((address, first, 0, f"z63_ptp_{name}_gate", True))
        (out / f"fx_z63_ptp_original_{name}.inc").write_text(
            ".byte " + ",".join(str(b) for b in window[:4]) + "\n", encoding="ascii")
    flags.extend((
        f"--defsym=FX_Z63_PTP_LOOKUP_RESUME={PTP_HOOKS[0][1] + 4:#x}",
        f"--defsym=FX_Z63_PTP_SESSION_RESUME={PTP_HOOKS[1][1] + 4:#x}",
        f"--defsym=FX_Z63_PTP_OPERATIONS_RESUME={PTP_HOOKS[2][1] + 4:#x}",
    ))
    header = [
        "#ifndef FX_Z63_PTP_PROFILE_H",
        "#define FX_Z63_PTP_PROFILE_H",
        f"#define FX_Z63_PTP_SESSION_ADDRESS {PTP_SESSION_ADDRESS:#x}ULL",
        f"#define FX_Z63_PTP_OPERATIONS_ADDRESS {PTP_OPERATIONS_ADDRESS:#x}ULL",
        f"#define FX_Z63_PTP_OPERATIONS_CAPACITY {PTP_OPERATIONS_CAPACITY:#x}u",
        f"#define FX_Z63_PTP_PAYLOAD_ADDRESS {PTP_PAYLOAD_ADDRESS:#x}ULL",
        f"#define FX_Z63_PTP_CAPACITY_ADDRESS {PTP_CAPACITY_ADDRESS:#x}ULL",
        f"#define FX_Z63_PTP_INCOMING_ADDRESS {PTP_INCOMING_ADDRESS:#x}ULL",
        f"#define FX_Z63_PTP_RESPONSE_ADDRESS {PTP_RESPONSE_ADDRESS:#x}ULL",
        f"#define FX_Z63_PTP_SEND_ADDRESS {PTP_SEND_ADDRESS:#x}ULL",
        f"#define FX_Z63_PTP_RUNTIME_WORD_COUNT {len(PTP_RUNTIME_WORDS)}u",
        "#define FX_Z63_PTP_RUNTIME_CHECKS(X) \\",
    ]
    for index, (address, word) in enumerate(PTP_RUNTIME_WORDS):
        suffix = "\\" if index + 1 < len(PTP_RUNTIME_WORDS) else ""
        header.append(
            f"    X({address:#x}ULL, {word:#x}U); {suffix}")
    header.append("#endif")
    (out / "z63_ptp_profile.h").write_text("\n".join(header) + "\n", encoding="ascii")
    return code, routes, flags, report


def debug_profile(out):
    header = [
        "#ifndef FX_Z63_DEBUG_PROFILE_H",
        "#define FX_Z63_DEBUG_PROFILE_H",
        "#define FX_Z63_DEBUG_EVENT_GROUP_FN 0x403eddf0ULL",
        "#define FX_Z63_DEBUG_EVENT_SET_FN 0x403edebcULL",
        f"#define FX_Z63_DEBUG_RUNTIME_WORD_COUNT {len(DEBUG_RUNTIME_CHECKS)}u",
        "#define FX_Z63_DEBUG_RUNTIME_CHECKS(X) \\",
    ]
    for index, (address, word) in enumerate(DEBUG_RUNTIME_CHECKS):
        suffix = "\\" if index + 1 < len(DEBUG_RUNTIME_CHECKS) else ""
        header.append(f"    X({address:#x}ULL, {word:#x}U); {suffix}")
    header.append("#endif")
    (out / "z63_debug_profile.h").write_text("\n".join(header) + "\n", encoding="ascii")


def nvm_routes(original, out, profile):
    spec = inspect_nvm_guard(TARGET, original)
    code, routes, flags = [], [], []
    for name in ('write_schema', 'write_block', 'erase_block'):
        site = spec[f'{name}_site']
        first = int.from_bytes(bytes.fromhex(spec[f'{name}_before']), 'little')
        entry, tail = f'z63_nvm_{name}', f'z63_nvm_{name}_tail'
        handler = {'write_schema': 'fx_z63_nvm_write_schema', 'write_block': 'fx_z63_nvm_write_block',
                   'erase_block': 'fx_z63_nvm_erase_block'}[name]
        code.extend(('.p2align 2', f'{entry}:', 'stp x29,x30,[sp,#-80]!',
                     'stp x0,x1,[sp,#16]', 'stp x2,x3,[sp,#32]', 'stp x4,x5,[sp,#48]', 'stp x6,x7,[sp,#64]',
                     'bl fx_z63_nvm_should_block', 'cbz w0,1f',
                     'ldp x0,x1,[sp,#16]', 'ldp x2,x3,[sp,#32]',
                     f'bl {handler}', 'ldp x29,x30,[sp],#80', 'ret',
                     '1:', 'ldp x0,x1,[sp,#16]', 'ldp x2,x3,[sp,#32]', 'ldp x4,x5,[sp,#48]', 'ldp x6,x7,[sp,#64]',
                     'ldp x29,x30,[sp],#80', f'.inst {first:#x}', f'b {tail}',
                     *abs_stub(tail, site + 4)))
        routes.append((site, first, 0, entry, False))
    ram_lo, ram_hi = 0xa00000000, 0xa80000000
    replay_rows = ',\n    '.join(
        f'{{{bid:#x}u, {sz:#x}u, (uintptr_t)UINT64_C({ram:#x})}}'
        for bid, ram, sz in spec['replay_blocks']
    )
    app_sha_bytes = ', '.join(str(b) for b in bytes.fromhex(profile['sha256']))
    tag6 = firmware_tag(profile['sha256'])
    (out / 'z63_nvm_virtual_port.c').write_text(
        '#include "fenestra_nvm_guard.h"\n'
        '#include "fenestra_nvm_virtual.h"\n'
        '#include "native_translation_impl.h"\n'
        'int fx_z63_data_service_guard_active(void);\n'
        'int fx_z63_nvm_should_block(uint32_t block_id);\n'
        'static FxNvmVirtualStore fx_z63_nvm_store;\n'
        'static _Atomic uint32_t fx_z63_nvm_armed, fx_z63_nvm_attempted;\n'
        'static _Atomic uint32_t fx_z63_nvm_write_hits, fx_z63_nvm_erase_hits;\n'
        'static uint64_t fx_z63_nvm_now_ms(void) {\n'
        '    uint64_t ticks = 0u, freq = 0u;\n'
        '    __asm__ volatile("isb; mrs %0, cntpct_el0; mrs %1, cntfrq_el0" : "=&r"(ticks), "=r"(freq));\n'
        '    if (!freq || freq > UINT64_MAX / 1000u) return 0u;\n'
        '    return (ticks / freq) * 1000u + ((ticks % freq) * 1000u) / freq;\n'
        '}\n'
        'static int fx_z63_nvm_ram_writable(uintptr_t addr, uint32_t bytes) {\n'
        '    if (!addr || !bytes || addr > UINTPTR_MAX - bytes) return 0;\n'
        '    for (uint64_t at = (uint64_t)addr; at < (uint64_t)addr + bytes; ) {\n'
        '        uint64_t par = fx_translation_probe((uintptr_t)at, FX_TRANSLATE_EL1_WRITE);\n'
        '        uint64_t pa = par & UINT64_C(0x0000fffffffff000);\n'
        f'        if ((par & 1u) || pa < UINT64_C({ram_lo:#x}) || pa >= UINT64_C({ram_hi:#x})) return 0;\n'
        '        uint64_t step = 4096u - (at & 4095u);\n'
        '        if (step > ((uint64_t)addr + bytes) - at) step = ((uint64_t)addr + bytes) - at;\n'
        '        at += step;\n'
        '    }\n'
        '    return 1;\n'
        '}\n'
        'static const FxNvmReplaySpec fx_z63_nvm_replay[] = {\n'
        f'    {replay_rows}\n'
        '};\n'
        'static const FxNvmVirtualIO fx_z63_nvm_io = {\n'
        '    .allocate = (void *(*)(uint32_t, uint32_t))(uintptr_t)UINT64_C(0x40d32d00),\n'
        '    .release = (void (*)(void *))(uintptr_t)UINT64_C(0x40d32d40),\n'
        '    .open = (int32_t (*)(const char *, uint32_t, uint32_t))(uintptr_t)UINT64_C(0x402e3674),\n'
        '    .read = (uint32_t (*)(int32_t, void *, uint32_t, uint32_t *))(uintptr_t)UINT64_C(0x402e3774),\n'
        '    .write = (uint32_t (*)(int32_t, const void *, uint32_t, uint32_t *, void *))(uintptr_t)UINT64_C(0x402e37e0),\n'
        '    .close = (uint32_t (*)(int32_t))(uintptr_t)UINT64_C(0x402e36d4),\n'
        '    .unlink = (uint32_t (*)(const char *))(uintptr_t)UINT64_C(0x402e673c),\n'
        '    .mkdir = (uint32_t (*)(const char *))(uintptr_t)UINT64_C(0x402e68cc),\n'
        '    .now_ms = fx_z63_nvm_now_ms,\n'
        '    .ram_writable = fx_z63_nvm_ram_writable,\n'
        '    .drive = \'A\',\n'
        f'    .tag6 = "{tag6}",\n'
        f'    .target_sha256 = {{{app_sha_bytes}}},\n'
        '};\n'
        'int fx_z63_nvm_write_schema(uint32_t block_id, const void *desc) {\n'
        '    if (!fx_z63_nvm_should_block(block_id)) return 0;\n'
        '    (void)atomic_fetch_add_explicit(&fx_z63_nvm_write_hits, 1u, memory_order_relaxed);\n'
        '    if (desc) {\n'
        '        const void *buf = *(const void *const *)desc;\n'
        '        uint32_t bytes = *(const uint32_t *)((const uint8_t *)desc + 8u);\n'
        '        (void)fx_nvm_virtual_write(&fx_z63_nvm_store, block_id, buf, bytes);\n'
        '    }\n'
        '    return 1;\n'
        '}\n'
        'int fx_z63_nvm_write_block(uint32_t block_id, const void *buf, uint32_t bytes) {\n'
        '    if (!fx_z63_nvm_should_block(block_id)) return 0;\n'
        '    (void)atomic_fetch_add_explicit(&fx_z63_nvm_write_hits, 1u, memory_order_relaxed);\n'
        '    (void)fx_nvm_virtual_write(&fx_z63_nvm_store, block_id, buf, bytes);\n'
        '    return 1;\n'
        '}\n'
        'int fx_z63_nvm_erase_block(uint32_t block_id) {\n'
        '    if (!fx_z63_nvm_should_block(block_id)) return 0;\n'
        '    (void)atomic_fetch_add_explicit(&fx_z63_nvm_erase_hits, 1u, memory_order_relaxed);\n'
        '    (void)fx_nvm_virtual_erase(&fx_z63_nvm_store, block_id);\n'
        '    return 1;\n'
        '}\n'
        'void fx_z63_nvm_on_latch(void) {\n'
        '    atomic_store_explicit(&fx_z63_nvm_armed, 1u, memory_order_release);\n'
        '}\n'
        'void fx_z63_nvm_on_app_ready(void) {\n'
        '    if (!atomic_load_explicit(&fx_z63_nvm_armed, memory_order_acquire)) return;\n'
        '    uint32_t zero = 0u;\n'
        '    if (!atomic_compare_exchange_strong_explicit(&fx_z63_nvm_attempted, &zero, 1u,\n'
        '            memory_order_acq_rel, memory_order_acquire)) return;\n'
        '    (void)fx_nvm_virtual_activate(&fx_z63_nvm_store, &fx_z63_nvm_io,\n'
        '        fx_z63_nvm_replay, (uint32_t)(sizeof(fx_z63_nvm_replay) / sizeof(fx_z63_nvm_replay[0])));\n'
        '}\n'
        'void fx_z63_nvm_poll(uint64_t now_ms, int force_all) {\n'
        '    if (!atomic_load_explicit(&fx_z63_nvm_attempted, memory_order_acquire)) return;\n'
        '    (void)fx_nvm_virtual_poll_flush(&fx_z63_nvm_store, now_ms ? now_ms : fx_z63_nvm_now_ms(), force_all);\n'
        '}\n'
        'void fx_z63_nvm_shutdown(void) {\n'
        '    if (!atomic_load_explicit(&fx_z63_nvm_attempted, memory_order_acquire)) return;\n'
        '    (void)fx_nvm_virtual_poll_flush(&fx_z63_nvm_store, fx_z63_nvm_now_ms(), 1);\n'
        '}\n'
        'void fx_z63_nvm_clear(void) {\n'
        '    if (!atomic_load_explicit(&fx_z63_nvm_attempted, memory_order_acquire)) return;\n'
        '    (void)fx_nvm_virtual_clear(&fx_z63_nvm_store, fx_z63_nvm_replay,\n'
        '        (uint32_t)(sizeof(fx_z63_nvm_replay) / sizeof(fx_z63_nvm_replay[0])));\n'
        '}\n'
        'uint32_t fx_z63_nvm_status(int clearing) {\n'
        '    return fx_nvm_virtual_status(&fx_z63_nvm_store, fx_z63_data_service_guard_active(), clearing);\n'
        '}\n'
        'uint32_t fx_z63_nvm_metric(uint32_t which) {\n'
        '    switch (which) {\n'
        '    case 0u: return atomic_load_explicit(&fx_z63_nvm_armed, memory_order_acquire);\n'
        '    case 1u: return atomic_load_explicit(&fx_z63_nvm_store.active, memory_order_acquire);\n'
        '    case 2u: return atomic_load_explicit(&fx_z63_nvm_store.card_healthy, memory_order_acquire);\n'
        '    case 3u: return atomic_load_explicit(&fx_z63_nvm_store.dirty_count, memory_order_acquire);\n'
        '    case 4u: return atomic_load_explicit(&fx_z63_nvm_store.write_errors, memory_order_acquire);\n'
        '    case 5u: return atomic_load_explicit(&fx_z63_nvm_store.flush_count, memory_order_acquire);\n'
        '    case 6u: return atomic_load_explicit(&fx_z63_nvm_write_hits, memory_order_acquire);\n'
        '    case 7u: return atomic_load_explicit(&fx_z63_nvm_erase_hits, memory_order_acquire);\n'
        '    default: return 0u;\n'
        '    }\n'
        '}\n',
        encoding='ascii')
    (out/'z63_nvm_profile.h').write_text(
        f'#define FX_Z63_NVM_LO UINT64_C({spec["mask_lo"]:#x})\n'
        f'#define FX_Z63_NVM_HI UINT64_C({spec["mask_hi"]:#x})\n', encoding='ascii')
    return code, routes, flags


def nor_routes(original, out):
    """C2.01 FNOR v1/v2 SOLID/SNOR_USER/Live-DDR routes (all default off)."""
    from inspect_nor_cpu import merge_byte_ranges, verify_nor_cpu

    access = verify_nor_access(TARGET, original)
    resource = verify_nor_resource(TARGET, original)
    cpu = verify_nor_cpu(TARGET, original)
    layout = decode_layout(original, 0x5464268, BASE)
    solid_end = next(row['mapped_end'] for row in layout if row['name'] == 'SOLID')
    sites = (resource['site'], resource['site2'], resource['site3'],
             cpu['callback_wrapper'], cpu['mmu_unmap'], cpu['mmu_map'], cpu['mmu_protect'])
    befores = (resource['before'], resource['before2'], resource['before3'],
               cpu['callback_wrapper_before'], cpu['mmu_unmap_before'],
               cpu['mmu_map_before'], cpu['mmu_protect_before'])
    routes = [(site, int.from_bytes(bytes.fromhex(before), 'little'), 0, f'z63_nor_gate_{i}', False)
              for i, (site, before) in enumerate(zip(sites, befores))]
    code = []
    for i, target in enumerate(('fx_card_nor_0_redirect', 'fx_card_nor_1_redirect',
                                'fx_card_nor_rom_redirect')):
        before_word = int.from_bytes(bytes.fromhex(befores[i]), 'little')
        if (before_word & 0xfc000000) == 0x14000000:
            imm26 = before_word & 0x03ffffff
            if imm26 & 0x02000000:
                imm26 -= 0x04000000
            fallback_target = sites[i] + (imm26 << 2)
            fallback_seq = ('1:', 'ldr x16,2f', 'br x16', '.balign 8', f'2: .quad {fallback_target:#x}')
        else:
            fallback_seq = ('1:', f'.inst {before_word:#x}', 'ldr x16,2f', 'br x16', '.balign 8', f'2: .quad {sites[i] + 4:#x}')
        code.extend((
            '.p2align 2', f'z63_nor_gate_{i}:',
            'adrp x16,fx_card_port_phase', 'add x16,x16,:lo12:fx_card_port_phase',
            'ldar w17,[x16]', 'cbz w17,1f', f'b {target}',
            *fallback_seq,
        ))
    for gate in ('fx_card_nor_0_redirect', 'fx_card_nor_1_redirect'):
        inner = resource['inner']
        code.extend((
            '.p2align 2', f'.global {gate}', f'{gate}:',
            'stp x19,x30,[sp,#-16]!', 'mov w19,w0',
            'ldr x16,1f', 'blr x16',
            'sub sp,sp,#160',
        ))
        for reg in range(1, 19, 2):
            code.append(f'stp x{reg},x{reg + 1},[sp,#{(reg - 1) * 8}]')
        code.extend((
            'mrs x16,nzcv', 'str x16,[sp,#144]',
            'mov x1,x0', 'mov w0,w19', 'bl fx_native_nor_redirect_pointer',
            'ldr x16,[sp,#144]', 'msr nzcv,x16',
        ))
        for reg in range(1, 19, 2):
            code.append(f'ldp x{reg},x{reg + 1},[sp,#{(reg - 1) * 8}]')
        code.extend(('add sp,sp,#160', 'ldp x19,x30,[sp],#16', 'ret',
                     '.balign 8', f'1: .quad {inner:#x}'))
    rom_reader = resource['getter2_rom']
    code.extend((
        '.p2align 2', '.global fx_card_nor_rom_redirect', 'fx_card_nor_rom_redirect:',
        'stp x19,x30,[sp,#-16]!', 'mov w19,w0',
        'ldr x16,1f', 'blr x16',
        'sub sp,sp,#160',
    ))
    for reg in range(1, 19, 2):
        code.append(f'stp x{reg},x{reg + 1},[sp,#{(reg - 1) * 8}]')
    code.extend((
        'mrs x16,nzcv', 'str x16,[sp,#144]',
        'mov x1,x0', 'mov w0,w19', 'bl fx_native_nor_redirect_pointer',
        'ldr x16,[sp,#144]', 'msr nzcv,x16',
    ))
    for reg in range(1, 19, 2):
        code.append(f'ldp x{reg},x{reg + 1},[sp,#{(reg - 1) * 8}]')
    code.extend(('add sp,sp,#160', 'ldp x19,x30,[sp],#16', 'ret',
                 '.balign 8', f'1: .quad {rom_reader:#x}'))
    code.extend((
        '.p2align 2', 'z63_nor_callback_redirect:',
        'adrp x1,fx_z63_nor_cpu_profile', 'add x1,x1,:lo12:fx_z63_nor_cpu_profile',
        'b fx_native_nor_callback_wrapper',
        '.p2align 2', 'z63_nor_gate_3:',
        'adrp x16,fx_card_port_phase', 'add x16,x16,:lo12:fx_card_port_phase',
        'ldar w17,[x16]', 'cbz w17,1f', 'b z63_nor_callback_redirect',
        '1:', f'.inst {int.from_bytes(bytes.fromhex(cpu["callback_wrapper_before"]), "little"):#x}',
        'ldr x16,2f', 'br x16', '.balign 8', f'2: .quad {cpu["callback_wrapper"] + 4:#x}',
    ))
    for kind, site, before in (
        ('unmap', cpu['mmu_unmap'], cpu['mmu_unmap_before']),
        ('map', cpu['mmu_map'], cpu['mmu_map_before']),
        ('protect', cpu['mmu_protect'], cpu['mmu_protect_before']),
    ):
        index = {'unmap': 4, 'map': 5, 'protect': 6}[kind]
        gate, orig = f'z63_nor_gate_{index}', f'z63_nor_mmu_{kind}_orig'
        code.extend((
            '.p2align 2', f'{gate}:',
            'adrp x16,fx_card_port_phase', 'add x16,x16,:lo12:fx_card_port_phase',
            'ldar w17,[x16]', 'cbz w17,2f', f'b {gate}_on',
            '2:',
            f'.inst {int.from_bytes(bytes.fromhex(before), "little"):#x}',
            'ldr x16,1f', 'br x16', '.balign 8', f'1: .quad {site + 4:#x}',
            f'{gate}_on:',
            'stp x29,x30,[sp,#-112]!', 'stp x19,x20,[sp,#16]',
            'stp x0,x1,[sp,#32]', 'stp x2,x3,[sp,#48]', 'stp x4,x5,[sp,#64]', 'stp x6,x7,[sp,#80]',
            'stp x8,x9,[sp,#96]',
            'mov x1,xzr', 'adrp x0,fx_z63_nor_cpu_profile', 'add x0,x0,:lo12:fx_z63_nor_cpu_profile',
            'bl fx_native_nor_mmu_enter', 'mov x19,x0',
            f'tbnz x19,#63,{gate}_fail',
            'ldp x0,x1,[sp,#32]', 'ldp x2,x3,[sp,#48]', 'ldp x4,x5,[sp,#64]', 'ldp x6,x7,[sp,#80]',
            'ldp x8,x9,[sp,#96]',
            f'bl {orig}', 'mov x20,x0',
            'mov x0,x19', 'adrp x1,fx_z63_nor_cpu_profile', 'add x1,x1,:lo12:fx_z63_nor_cpu_profile',
            'mov x2,xzr', 'bl fx_native_nor_mmu_leave',
            'cmp x0,#0', 'csel x0,x20,x0,eq',
            'ldp x19,x20,[sp,#16]', 'ldp x29,x30,[sp],#112', 'ret',
            f'{gate}_fail:', 'mov x0,x19', 'ldp x19,x20,[sp,#16]', 'ldp x29,x30,[sp],#112', 'ret',
            '.p2align 2', f'.global {orig}', f'{orig}:',
            f'.inst {int.from_bytes(bytes.fromhex(before), "little"):#x}',
            'ldr x16,1f', 'br x16', '.balign 8', f'1: .quad {site + 4:#x}',
        ))
    resource_ranges = [
        (resource['getter'], resource['getter'] + 20),
        (resource['getter2'], resource['getter2'] + 0x44),
        (resource['inner'], resource['inner'] + 40),
        (resource['describe'], resource['describe'] + 128),
        (resource['describe_inner'], resource['describe_inner'] + 236),
        (resource['descriptor'], resource['descriptor'] + 56),
        (resource['group'], resource['group'] + 64),
        (resource['bank_select'], resource['bank_select'] + 128),
    ]
    protected = merge_byte_ranges([
        *cpu['protected_ranges'], *resource_ranges,
        *[(site, site + 4) for site in sites],
    ])
    def _decode_b_target(pc):
        w = int.from_bytes(original[pc - BASE:pc - BASE + 4], 'little')
        if (w & 0xfc000000) != 0x14000000:
            return None
        imm26 = w & 0x03ffffff
        if imm26 & 0x02000000:
            imm26 -= 0x04000000
        return pc + (imm26 << 2)

    def _decode_mov64_near(start_va, span=0x40):
        regs = {}
        for off in range(0, span, 4):
            w = int.from_bytes(original[start_va - BASE + off:start_va - BASE + off + 4], 'little')
            rd = w & 0x1f
            if (w & 0xff800000) == 0xd2800000:  # movz xN, #imm, lsl #(hw*16)
                hw = (w >> 21) & 3
                imm16 = (w >> 5) & 0xffff
                regs[rd] = (imm16 << (hw * 16), 1 << hw)
            elif (w & 0xff800000) == 0xf2800000 and rd in regs:  # movk xN, #imm, lsl #(hw*16)
                hw = (w >> 21) & 3
                imm16 = (w >> 5) & 0xffff
                val, mask = regs[rd]
                val = (val & ~(0xffff << (hw * 16))) | (imm16 << (hw * 16))
                regs[rd] = (val, mask | (1 << hw))
        for val, mask in regs.values():
            if (mask & 0x7) == 0x7 and 0xa00000000 <= val < 0xa80000000:
                return val
        raise ValueError(f'failed to decode MMU context table address near {start_va:#x}')

    ctx = _decode_mov64_near(cpu['mmu_map'])
    mmu_map_inner = _decode_b_target(cpu['mmu_map'] + 0x30)
    mmu_unmap_inner = _decode_b_target(cpu['mmu_unmap'] + 0x20)
    if not mmu_map_inner or not mmu_unmap_inner:
        raise ValueError(f'failed to decode inner MMU map/unmap targets from wrappers {cpu["mmu_map"]:#x}/{cpu["mmu_unmap"]:#x}')
    cpu_ptrs = (
        f'{ctx:#x}', f'{cpu["mmu_translate"]:#x}', f'{cpu["mmu_attributes"]:#x}',
        f'{mmu_map_inner:#x}', f'{mmu_unmap_inner:#x}', f'{cpu["mmu_invalidate"]:#x}',
        f'{cpu["spin_init"]:#x}', f'{cpu["spin_try"]:#x}', f'{cpu["spin_unlock"]:#x}',
        f'{cpu["mutex"]:#x}', f'{cpu["event"]:#x}', f'{cpu["callback"]:#x}',
        f'{cpu["mutex_lock"]:#x}', f'{cpu["mutex_try_lock"]:#x}', f'{cpu["mutex_unlock"]:#x}',
        f'{cpu["post"]:#x}', f'{cpu["clear"]:#x}', f'{cpu["event_wait"]:#x}',
    )
    code.extend((
        '.section .rodata.z63_nor_protected,"a",%progbits', '.p2align 3',
        'fx_z63_nor_protected:',
        *(f'.quad {begin:#x},{end:#x}' for begin, end in protected),
        '.section .data.rel.ro.z63_nor_cpu,"aw",%progbits', '.p2align 3',
        '.global fx_z63_nor_cpu_profile', 'fx_z63_nor_cpu_profile:',
        '.quad ' + ','.join(cpu_ptrs),
        f'.quad {cpu["ram_range"][0]:#x},{cpu["ram_range"][1]:#x},{cpu["code_begin"]:#x},{solid_end:#x}',
        '.quad fx_z63_nor_protected',
        f'.word {len(protected)},0',
        '.section .text.card_port_routes,"ax",%progbits',
    ))
    return code, routes, access, resource, cpu


def record_routes(original):
    routes = []
    for site, before, link, gate in RECORD_ROUTES + LOG_DISPLAY_ROUTES:
        if int.from_bytes(original[site-BASE:site-BASE+4], 'little') != before:
            raise ValueError(f'Z6III C2.01 recording preimage differs at {site:#x}')
        routes.append((site, before, link, gate, False))
    return routes

def photo_enhance_routes(original):
    routes = []
    for site, before, link, gate in PHOTO_ENHANCE_ROUTES:
        if int.from_bytes(original[site-BASE:site-BASE+4], 'little') != before:
            raise ValueError(f'Z6III C2.01 photo-enhance preimage differs at {site:#x}')
        routes.append((site, before, link, gate, False))
    return routes


def nraw_routes(original):
    routes = []
    for site, before, link, gate in NRAW_ROUTES:
        if int.from_bytes(original[site-BASE:site-BASE+4], 'little') != before:
            raise ValueError(f'Z6III C2.01 N-RAW preimage differs at {site:#x}')
        routes.append((site, before, link, gate, False))
    return routes


def photo_routes(original):
    routes = []
    code = []
    for name, site, before, target in PHOTO_ENTRY_ROUTES:
        if int.from_bytes(original[site-BASE:site-BASE+4], 'little') != before:
            raise ValueError(f'Z6III C2.01 photo writer preimage differs at {site:#x}')
        fallback = f'fx_z63_photo_{name}_original'
        resume = f'fx_z63_photo_{name}_resume'
        code.extend((*gate('photo_' + name, target, fallback),
                     f'.global {fallback}', f'{fallback}:',
                     f'.inst {before:#x}', f'b {resume}',
                     *abs_stub(resume, site + 4)))
        routes.append((site, before, 0, f'z63_photo_{name}_gate', True))
    return code, routes

def photo_sdr_routes(original):
    code, routes = [], []
    for site, before, link, target in PHOTO_SDR_ROUTES:
        if int.from_bytes(original[site-BASE:site-BASE+4], 'little') != before:
            raise ValueError(f'Z6III C2.01 SDR HEIF preimage differs at {site:#x}')
        routes.append((site, before, link, target, False))
    code.extend((
        '.p2align 2',
        '.global fx_z63_photo_sdr_ctx_gate',
        '.type fx_z63_photo_sdr_ctx_gate,%function',
        'fx_z63_photo_sdr_ctx_gate:',
        'stp x29,x30,[sp,#-32]!',
        'stp x0,x1,[sp,#16]',
        'mov x0,x19',
        'bl fx_z63_photo_tools_sdr_apply_ctx',
        'ldp x0,x1,[sp,#16]',
        'ldp x29,x30,[sp],#32',
        'b fx_z63_photo_sdr_stock_ctx',
        '.size fx_z63_photo_sdr_ctx_gate,.-fx_z63_photo_sdr_ctx_gate',
    ))
    return code, routes


def photo_log_routes(original):
    routes = []
    for site, before, link, target in PHOTO_LOG_ROUTES:
        if int.from_bytes(original[site-BASE:site-BASE+4], 'little') != before:
            raise ValueError(f'Z6III C2.01 photo Log preimage differs at {site:#x}')
        routes.append((site, before, link, target, False))
    return routes


def gyro_routes(original):
    code, routes = [], []
    for site, before, _link, gate_name in GYRO_ROUTES:
        if int.from_bytes(original[site-BASE:site-BASE+4], "little") != before:
            raise ValueError(f"Z6III C2.01 e-VR msg10 preimage differs at {site:#x}")
        code.extend((
            ".p2align 2", f".global {gate_name}", f".type {gate_name},%function",
            f"{gate_name}:",
            "adrp x16,fx_z63_gyro_hook_armed",
            "add x16,x16,:lo12:fx_z63_gyro_hook_armed",
            "ldar w17,[x16]",
            "cbz w17,1f",
            "str x30,[sp,#-16]!",
            "mov x0,x19",
            "bl fx_z63_gyro_evr_hook",
            "ldr x30,[sp],#16",
            "br x0",
            "1:",
            "movz x16,#0x5488",
            "movk x16,#0x4102,lsl #16",
            "br x16",
            f".size {gate_name},.-{gate_name}",
        ))
        # The boot veneer makes the PIE gate reachable; phase 0 and the hook's
        # APP_READY/enabled checks keep pre-admission execution byte-identical.
        routes.append((site, before, 0, gate_name, False))
    return code, routes


def movie_trace_routes(original):
    routes = []
    for site, before, link, gate in MOVIE_TRACE_ROUTES:
        if int.from_bytes(original[site-BASE:site-BASE+4], 'little') != before:
            raise ValueError(f'Z6III C2.01 card-slot write preimage differs at {site:#x}')
        routes.append((site, before, link, gate, False))
    return routes


def media_guard_routes(original):
    routes = []
    for site, before, link, gate in MEDIA_GUARD_ROUTES:
        if int.from_bytes(original[site-BASE:site-BASE+4], 'little') != before:
            raise ValueError(f'Z6III C2.01 media guard preimage differs at {site:#x}')
        routes.append((site, before, link, gate, False))
    return routes


def validate_route_and_defsym_uniqueness(routes, flags):
    seen_sites = {}
    for row in routes:
        site = row[0]
        if site in seen_sites:
            raise ValueError(f'duplicate Port route site {site:#x}: {seen_sites[site]} and {row[3]}')
        seen_sites[site] = row[3]
    seen_symbols = {}
    for flag in flags:
        if not flag.startswith('--defsym='):
            continue
        assignment = flag[len('--defsym='):]
        name = assignment.split('=', 1)[0]
        if name in seen_symbols:
            raise ValueError(f'duplicate Port defsym {name}: {seen_symbols[name]} and {flag}')
        seen_symbols[name] = flag


def desqueeze_routes():
    words = {name: (site, before, link) for name, site, before, _target, link in ITEM51_SITES}
    routes = []
    seen = set()
    for name, target in DESQ_TARGETS.items():
        site, before, link = words[name]
        if not link:
            raise ValueError(f'{name} is not a BL site')
        if site in seen:
            raise ValueError(f'{name} duplicates Desqueeze route {site:#x}')
        seen.add(site)
        routes.append((site, before, 1, target, False))
    return routes


def raw_precapture_routes(original):
    routes = []
    for name, site, before, _stock_target, link in PC_SITES:
        if int.from_bytes(original[site-BASE:site-BASE+4], 'little') != before:
            raise ValueError(f'Z6III C2.01 RAW pre-capture preimage differs at {site:#x}')
        routes.append((site, before, 1 if link else 0, PC_TARGETS[name], False))
    code = []
    for name, site, first, resume in PC_ENTRY_SITES:
        if int.from_bytes(original[site-BASE:site-BASE+4], 'little') != first:
            raise ValueError(f'Z6III C2.01 RAW pre-capture entry differs at {site:#x}')
        gate_name, target = PC_ENTRY_GATES[name]
        original_name = f'fx_z63_{gate_name}_original'
        resume_name = f'fx_z63_{gate_name}_resume'
        code.extend((
            *gate(gate_name, target, original_name),
            f'.global {original_name}', f'{original_name}:',
            f'.inst {first:#x}', f'b {resume_name}',
            *abs_stub(resume_name, resume),
        ))
        routes.append((site, first, 0, f'z63_{gate_name}_gate', True))
    return code, routes


def wav_shutter_routes(original):
    routes = []
    for name, site, before, target, link in WAV_SITES:
        word = int.from_bytes(original[site-BASE:site-BASE+4], 'little')
        if word != before or word >> 26 != (0x25 if link else 0x05) or \
                bl_word_target(word, site) != target:
            raise ValueError(f'Z6III C2.01 WAV shutter preimage differs at {site:#x}: {name}')
        routes.append((site, word, 1 if link else 0, 'fx_z63_wav_shutter_play', False))
    return routes


def item51_runtime_routes():
    words = {name: (site, before, link) for name, site, before, _target, link in ITEM51_SITES}
    routes = []
    for name, (target, link) in ITEM51_RUNTIME_TARGETS.items():
        site, before, expected = words[name]
        if expected != link:
            raise ValueError(f'{name} link mode differs')
        routes.append((site, before, link, target, False))
    return routes


def blacklevel_routes():
    words = {name: (site, before, link) for name, site, before, _target, link in ITEM51_SITES}
    routes = []
    for name, (target, link) in BL_TARGETS.items():
        site, before, actual_link = words[name]
        if bool(actual_link) != link:
            raise ValueError(f'{name} link flag differs')
        routes.append((site, before, 1 if link else 0, target, False))
    return routes


def af_overlay_routes():
    words = {name: (site, before, link)
             for name, site, before, _target, link in ITEM51_SITES}
    routes = []
    for name, (target, link) in AF_OVERLAY_TARGETS.items():
        site, before, actual_link = words[name]
        if bool(actual_link) != link:
            raise ValueError(f'{name} link flag differs')
        routes.append((site, before, 1 if link else 0, target, False))
    return routes


def opengate_routes(original):
    by_name = {name: (site, word, link)
               for name, site, word, _target, link in ITEM51_SITES}
    routes = []
    for name, target in OPENGATE_ROUTES:
        site, word, link = by_name[name]
        if int.from_bytes(original[site-BASE:site-BASE+4], 'little') != word:
            raise ValueError(f'Z6III C2.01 Open Gate preimage differs at {site:#x}')
        # The size-function tail adapters pop the veneer themselves and leave
        # by a branch to the stock target, so they must not get the pop wrapper.
        checked = target.startswith('fx_z63_og_tail_')
        routes.append((site, word, 1 if link else 0, target, checked))
    return routes


def bl_word_target(word, site):
    immediate = word & 0x03ffffff
    if immediate & 0x02000000:
        immediate -= 0x04000000
    return (site + (immediate << 2)) & 0xffffffffffffffff


def prores_routes(original):
    routes = []
    for site, target, gate in PRO_RES_SITES:
        word = int.from_bytes(original[site-BASE:site-BASE+4], 'little')
        if word >> 26 != 0x25 or bl_word_target(word, site) != target:
            raise ValueError(f'Z6III C2.01 ProRes writer preimage differs at {site:#x}')
        routes.append((site, word, 1, gate, False))
    return routes


def prores_row_routes(original):
    routes = []
    for site, before, link, gate in PRORES_ROW_ROUTES:
        if int.from_bytes(original[site-BASE:site-BASE+4], 'little') != before:
            raise ValueError(f'Z6III C2.01 ProRes row preimage differs at {site:#x}')
        routes.append((site, before, link, gate, False))
    return routes


def routeb_enabled():
    return os.environ.get('FENESTRA_Z63_ROUTE_B', '1') != '0'


def routeb_routes(original):
    routes = []
    for site, target, gate in ROUTE_B_SITES:
        word = int.from_bytes(original[site-BASE:site-BASE+4], 'little')
        if word >> 26 != 0x25 or bl_word_target(word, site) != target:
            raise ValueError(f'Z6III C2.01 Route B preimage differs at {site:#x}')
        routes.append((site, word, 1, gate, False))
    return routes


def h265_routes(original):
    routes = []
    for site, target, link, gate in H265_SITES:
        word = int.from_bytes(original[site-BASE:site-BASE+4], 'little')
        if word >> 26 not in (0x05, 0x25) or bl_word_target(word, site) != target:
            raise ValueError(f'Z6III C2.01 H.265 preimage differs at {site:#x}')
        routes.append((site, word, link, gate, False))
    return routes


def build(firmware, core_dir, destination, *, prores_writer=None, h265_quality=None,
          overwrite=False, timeout=180):
    if prores_writer is None:
        prores_writer = os.environ.get('FENESTRA_Z63_PRO_RES_WRITER') != '0'
    # Item 51 makes the five H.265 tiers part of the C2.01 video menu.  The
    # Fenestra master switch, which defaults Off, still keeps stock active.
    h265_quality = True
    firmware = Path(firmware).resolve(strict=True)
    core_dir = Path(core_dir).resolve(strict=True)
    profile, original = load(firmware)
    item51_preimages = validate_item51(original)
    debug_report = verify_debug_preimages(original)
    debug_preimages = debug_preimage_rows(original)
    pc_preimages = validate_raw_precapture(original)
    wav_preimages = validate_wav_shutter(original)
    c6_preimages = c6_preimages_mod.validate(original)
    c24_preimages = c24_preimages_mod.validate(original)
    dehaze_preimages = dehaze_preimages_mod.validate(original)
    for address, size, digest in COLOR_WINDOWS:
        if sha(original[address-BASE:address-BASE+size]) != digest:
            raise ValueError(f'Z6III C2.01 photo color preimage differs at {address:#x}')
    core, payload = read_core(core_dir)
    out = new_output(destination, overwrite=overwrite)
    # Fn3: every redirected stock word is carried with its preimage; the
    # generator refuses any EG whose bytes differ from the pinned C2.01 image.
    z63_fn3_layout.write_header(out / 'fn3_layout.h', original,
                                z63_fn3_layout.build_candidate(original))
    site, _ = native_inputs(TARGET, profile, original, out)
    dispatch = 'fx_z63_card_port_dispatch'
    entries = ('fx_card_port_install', 'fx_card_port_attach', dispatch, *IMPORTS)
    ident = bytes.fromhex(profile['sha256'] + core['core_abi_sha256'])
    menu_code, routes, flags = menu_routes(original)
    # A zero mask is framework infrastructure. The NVM guard is mandatory
    # whenever any module can start, regardless of its declared capabilities.
    owners = ['0'] * len(routes)

    def add_routes(rows, features):
        mask = 'UINT64_MAX' if features == '*' else ' | '.join(
            f'(UINT64_C(1) << (Z63_FEATURE_{name} - 1))' for name in features.split())
        for row in rows:
            routes.append(row)
            owners.append(mask)

    pc_code, pc_route_words = raw_precapture_routes(original)
    debug_profile(out)
    ptp_code, ptp_route_words, ptp_flags, ptp_report = ptp_routes(original, out)
    nvm_code, nvm_route_words, nvm_flags = nvm_routes(original, out, profile)
    nor_code, nor_route_words, nor_access, nor_resource, nor_cpu = nor_routes(original, out)
    add_routes(ptp_route_words, 'DEBUG_BRIDGE')
    flags.extend(ptp_flags)
    add_routes(nvm_route_words, '*')
    flags.extend(nvm_flags)
    add_routes(nor_route_words, '*')
    add_routes(record_routes(original), 'H265_QUALITY NRAW_TIER PRO_RES_CTRL GYRO_GCSV R3D_NE')
    flags.extend(RECORD_FLAGS)
    flags.extend(LOG_DISPLAY_FLAGS)
    add_routes(movie_trace_routes(original), 'GYRO_GCSV THERMAL_STOP')
    flags.extend(MOVIE_TRACE_FLAGS)
    safe_format_route_words, safe_format_flag_words = safe_format_routes(original)
    add_routes(safe_format_route_words, 'SAFE_FORMAT')
    flags.extend(safe_format_flag_words)
    add_routes(media_guard_routes(original), 'CARD_WRITE SAFE_FORMAT')
    flags.extend(MEDIA_GUARD_FLAGS)
    gyro_code, gyro_route_words = gyro_routes(original)
    add_routes(gyro_route_words, 'GYRO_GCSV')
    add_routes(nraw_routes(original), 'NRAW_TIER')
    flags.extend(NRAW_FLAGS)
    add_routes(photo_enhance_routes(original), 'PHOTO_ENHANCE')
    flags.extend(PHOTO_ENHANCE_FLAGS)
    photo_code, photo_route_words = photo_routes(original)
    add_routes(photo_route_words, 'PHOTO_TOOLS PHOTO_PRESETS RAW_QUALITY PIXEL_SHIFT')
    sdr_code, sdr_route_words = photo_sdr_routes(original)
    add_routes(sdr_route_words, 'PHOTO_PRESETS')
    flags.extend(PHOTO_SDR_FLAGS)
    add_routes(photo_log_routes(original), 'PHOTO_PRESETS')
    flags.extend(PHOTO_LOG_FLAGS)
    if h265_quality:
        add_routes(h265_routes(original), 'H265_QUALITY')
        flags.extend(H265_FLAGS)
    add_routes(desqueeze_routes(), 'DESQUEEZE')
    flags.extend(DESQ_FLAGS)
    add_routes(pc_route_words, 'RAW_PRECAPTURE')
    flags.extend(PC_FLAGS)
    add_routes(wav_shutter_routes(original), 'WAV_SHUTTER')
    flags.extend(WAV_FLAGS)
    add_routes(item51_runtime_routes(), 'NLOG_NR LOG_TYPE VIEW_ASSIST 3D_LUT VIDEO_COLOR_LUT')
    flags.extend(ITEM51_RUNTIME_FLAGS)
    add_routes(blacklevel_routes(), 'BLACKLEVEL')
    flags.extend(BL_FLAGS)
    add_routes(af_overlay_routes(), 'AF_SUBJECT_OVERLAY')
    flags.extend(AF_OVERLAY_FLAGS)
    opengate = opengate_routes(original)
    existing = {row[0] for row in routes}
    overlap = existing & {row[0] for row in opengate}
    if overlap:
        raise ValueError(f'Open Gate route overlaps another adapter at {min(overlap):#x}')
    add_routes(opengate, 'NRAW_OPENGATE')
    flags.extend(OPENGATE_FLAGS)
    if prores_writer:
        add_routes(prores_routes(original), 'PRO_RES_CTRL')
        flags.extend(PRO_RES_FLAGS)
        add_routes(prores_row_routes(original), 'PRO_RES_CTRL')
        flags.extend(PRORES_ROW_FLAGS)
    if routeb_enabled():
        add_routes(routeb_routes(original), 'PHOTO_ENHANCE')
        flags.extend(ROUTE_B_FLAGS)
    # Sysc stays owned by Ultra Loader, including during shutdown. The
    # dispatch entry remains in the ABI, but never install a route to it.
    if any(row[0] == site for row in routes):
        raise ValueError('C2.01 Port must not replace the Loader Sysc route')
    route_sites = [row[0] for row in routes]
    if len(set(route_sites)) != len(route_sites):
        duplicates = sorted({s for s in route_sites if route_sites.count(s) > 1})
        raise ValueError(f'adapter routes overlap at {duplicates[0]:#x}')
    r3d_ne_conflict_check(routes)
    validate_route_and_defsym_uniqueness(routes, flags)
    route_rows, wrappers = [], []
    for index, (site_address, before, link, target, checked) in enumerate(routes):
        route_target = target
        if not checked:
            wrapper = f'z63_route_wrap_{index}'
            wrappers.extend(('.p2align 2', f'{wrapper}:', 'ldp x16,x17,[sp],#16', f'b {target}'))
            route_target = wrapper
        route_rows.extend((f'.quad {route_target}',
                           f'.word {site_address:#x},{before:#x},{link},0'))
    source = out/'z63_port.S'
    directory_flags = tuple(f'--defsym=fx_z63_stock_directory_{name}={addr:#x}'
                            for name, addr in DIRECTORY_CALLS.items())
    journal_flags = []
    for name, addr, size, digest in JOURNAL_CALLS:
        if sha(original[addr-BASE:addr-BASE+size]) != digest:
            raise ValueError(f'Z6III C2.01 journal {name} preimage differs')
        journal_flags.append(f'--defsym=fx_z63_stock_journal_native_{name}={addr:#x}')
    card_fs_flags = []
    for symbol, addr, size, digest in CARD_FS_CALLS:
        if sha(original[addr-BASE:addr-BASE+size]) != digest:
            raise ValueError(f'Z6III C2.01 card fs {symbol} preimage differs')
        if symbol not in ('fx_z63_directory_open', 'fx_z63_directory_next',
                          'fx_z63_directory_close'):
            card_fs_flags.append(f'--defsym=fx_z63_stock_{symbol[7:]}={addr:#x}')
    raw_flags = []
    for name, addr, size, digest in RAW_CALLS:
        if sha(original[addr-BASE:addr-BASE+size]) != digest:
            raise ValueError(f'Z6III C2.01 RAW quality preimage differs at {addr:#x}')
        if name:
            raw_flags.append(f'--defsym=fx_z63_raw_{name}={addr:#x}')
    worker_flags = tuple(f'--undefined={name}' for name in WORKER_ENTRY_POINTS)
    task_flags = tuple(f'--defsym=fx_z63_native_task_{op}={profile["functions"]["rtos.task."+op]:#x}'
                       for op in ('create', 'resume'))
    abs_flags = (
        f'--defsym=fx_z63_bootstrap_dispatch={LOADER:#x}',
        *flags, *directory_flags,
        f'--defsym=fx_z63_color_read_setting={COLOR_READ_LEAF:#x}',
        f'--defsym=fx_z63_color_write_setting={COLOR_WRITE_LEAF:#x}',
        '--defsym=fx_z63_photo_setting_get=0x403ffcd0',
        '--defsym=fx_z63_photo_setting_set=0x403ffcd4',
        '--defsym=fx_z63_photo_ui_find=0x403c07b8',
        '--defsym=fx_z63_photo_ui_select=0x403c2f78',
        '--defsym=fx_z63_photo_ui_state=0x403bf168',
        '--defsym=fx_z63_photo_ui_item=0x403c0f8c',
        '--defsym=fx_z63_photo_ui_focus=0x403c0ffc',
        '--defsym=fx_z63_photo_ui_stock_enter=0x406087a0',
        '--defsym=fx_z63_nraw_stock_budget=0x40e67d0c',
        *task_flags, *journal_flags, *card_fs_flags, *raw_flags, *video_flags(original),
    )
    validate_route_and_defsym_uniqueness(routes, abs_flags)
    stub_code, link_flags = defsym_stubs(abs_flags)
    source.write_text('\n'.join((
        '.section .fx_card_header,"aw",%progbits', '.p2align 3',
        f'.word {PORT_MAGIC:#x},{PORT_ABI},{HEADER.size},0',
        '.byte '+','.join(map(str, ident)), '.word 0,0,0,0,0,0,0,0',
        '.quad '+','.join(entries),
        '.section .data.fx_card_port_phase,"aw",%progbits', '.p2align 2',
        '.global fx_card_port_phase', 'fx_card_port_phase:', '.word 0',
        '.section .data.fx_z63_gyro_hook_armed,"aw",%progbits', '.p2align 2',
        '.global fx_z63_gyro_hook_armed', '.hidden fx_z63_gyro_hook_armed',
        'fx_z63_gyro_hook_armed:', '.word 0',
        '.section .rodata.z63_item51_preimages,"a",%progbits',
        *item51_assembly_rows(item51_preimages + debug_preimages),
        '.section .rodata.z63_raw_precapture_preimages,"a",%progbits',
        *pc_assembly_rows(pc_preimages),
        '.section .rodata.z63_wav_shutter_preimages,"a",%progbits',
        *wav_assembly_rows(wav_preimages),
        '.section .rodata.z63_c6_preimages,"a",%progbits',
        *c6_preimages_mod.assembly_rows(c6_preimages),
        '.section .rodata.z63_c24_preimages,"a",%progbits',
        *c24_preimages_mod.assembly_rows(c24_preimages),
        '.section .rodata.z63_dehaze_preimages,"a",%progbits',
        *dehaze_preimages_mod.assembly_rows(dehaze_preimages),
        *stub_code, *menu_code, *ptp_code, *nvm_code, *nor_code, *photo_code, *sdr_code,
        *pc_code, *gyro_code, *wrappers,
        '.section .data.rel.ro.card_port_routes,"aw",%progbits', '.p2align 3',
        '.global fx_card_port_routes', 'fx_card_port_routes:',
        *route_rows, '',
    )), encoding='ascii')
    (out/'card_port_routes.h').write_text(
        f'extern const FxPortRoute fx_card_port_routes[{len(routes)}];\n'
        '#include "z63_feature_catalog.h"\n#define FX_C201_DEMAND_ROUTES 1\n'
        'static const uint64_t route_owners[] = {\n' + ',\n'.join(owners) + '\n};\n', encoding='ascii')
    no_alias = ('FX_Z63_NO_CODE_ALIAS=1',) if os.environ.get('FX_Z63_NO_CODE_ALIAS') else ()
    worker_sources = tuple('src/platform/z63_c201/'+name for name in (
        'module_worker.c', 'module_session.c', 'module_stage.c', 'address_space.c',
        'exec_context.c', 'private_call.S', 'user_call.S'))
    sources = (source, 'src/card_boot_native.c', 'src/platform/z63_c201/resident_memory.c',
        'src/card_port_install.c',
        'src/platform/z63_c201/port.c', 'src/platform/z63_c201/menu.c', 'src/platform/z63_c201/catalog.c',
        'src/platform/z63_c201/sdk.c', 'src/platform/z63_c201/video_controls.c',
        'src/ptp.c', 'src/ptp_device_info.c', 'src/native_ptp.c',
        'src/z63_debug_protocol.c', 'src/z63_debug_card_fs.c', 'src/platform/z63_c201/ptp.c',
        'src/platform/z63_c201/ptp_trampoline.S', 'src/platform/z63_c201/debug_bridge.c',
        'src/platform/z63_c201/record_session.c', 'src/platform/z63_c201/record_routes.S',
        'src/platform/z63_c201/movie_trace.c', 'src/platform/z63_c201/movie_trace_routes.S',
        'src/platform/z63_c201/safe_format.c', 'src/platform/z63_c201/safe_format_routes.S',
        'src/card_safe_format.c', 'src/memory.c',
        'src/platform/z63_c201/gyro_sidecar.c',
        'src/platform/z63_c201/write_watermark.c', 'src/platform/z63_c201/thermal_guard.c',
        'src/platform/z63_c201/nraw.c', 'src/platform/z63_c201/nraw_routes.S',
        'src/platform/z63_c201/item51.c', 'src/platform/z63_c201/menu_layout.c',
        'src/platform/z63_c201/raw_precapture.c',
        'src/platform/z63_c201/raw_precapture_routes.S',
        'src/platform/z63_c201/wav_shutter_core.c',
        'src/platform/z63_c201/wav_shutter.c',
        'src/platform/z63_c201/sound_layout.c',
        'src/platform/z63_c201/fn3.c', 'src/platform/z63_c201/fn3_report.S',
        'src/platform/z63_c201/item51_runtime.c',
        'src/platform/z63_c201/lut3d.c',
        'src/platform/z63_c201/nlog_nr_runtime.c', 'src/platform/z63_c201/nlog_nr_routes.S',
        'src/platform/z63_c201/view_assist_runtime.c', 'src/platform/z63_c201/view_assist_routes.S',
        'src/platform/z63_c201/ai_models.c', 'src/platform/z63_c201/ai_menu.c',
        'src/platform/z63_c201/nefx_merge_core.c',
        'src/platform/z63_c201/pixel_shift.c',
        'src/platform/z63_c201/pixel_shift_file.c',
        'src/platform/z63_c201/pixel_shift_menu.c',
        'src/platform/z63_c201/photo_tools.c', 'src/platform/z63_c201/photo_menu.c',
        'src/platform/z63_c201/photo_crop.c', 'src/platform/z63_c201/photo_raw.c',
        'src/platform/z63_c201/photo_nef_writer.c',
        'src/platform/z63_c201/xmp_meta_core.c',
        'src/platform/z63_c201/photo_enhance.c',
        'src/platform/z63_c201/photo_enhance_routes.S',
        'src/platform/z63_c201/photo_enhance_menu.c',
        'src/platform/z63_c201/photo_log.c', 'src/platform/z63_c201/photo_log_routes.S',
        'src/platform/z63_c201/photo_roi.c',
        *(('src/platform/z63_c201/photo_routeb_routes.S',)
          if routeb_enabled() else ()),
        'src/platform/z63_c201/opengate.c', 'src/platform/z63_c201/opengate_routes.S',
        'src/platform/z63_c201/opengate_af.c',
        'src/platform/z63_c201/imenu.c',
        'src/platform/z63_c201/desqueeze.c', 'src/platform/z63_c201/desqueeze_routes.S',
        'src/platform/z63_c201/blacklevel.c',
        'src/platform/z63_c201/af_codec_gate_core.c',
        'src/platform/z63_c201/af_overlay.c',
        'src/platform/z63_c201/af_overlay_menu.c',
        'src/platform/z63_c201/preimage.c',
        'src/platform/z63_c201/dehaze.c',
        'src/platform/z63_c201/dehaze_preimage.c',
        *(('src/platform/z63_c201/h265_quality.c',
           'src/platform/z63_c201/h265_quality_service.c',
           'src/platform/z63_c201/h265_routes.S') if h265_quality else ()),
        'src/platform/z63_c201/prores.c',
        'src/platform/z63_c201/prores_writer.c',
        'src/platform/z63_c201/prores_writer_routes.c',
        'src/platform/z63_c201/prores_writer_routes.S',
        'src/platform/z63_c201/prores_row_routes.S',
        'src/platform/z63_c201/r3d_ne.c',
        'src/platform/z63_c201/log_display.c',
        'src/platform/z63_c201/log_display_gate.S',
        'src/platform/z63_c201/photo_color.c',
        'src/platform/z63_c201/resources.c',
        'src/platform/z63_c201/assets/log_preload.c',
        'src/platform/z63_c201/assets/font_loader.c',
        'src/platform/z63_c201/assets/ipu_models.c',
        'src/platform/z63_c201/startup.c', 'src/platform/z63_c201/activation.c',
        'src/platform/z63_c201/boot_timing.c',
        'core/extension_gate/z63_extension_gate.c',
        'core/extension_gate/z63_feature_catalog.c',
        'adapters/fenestra/z63_fenestra_adapter.c',
        'src/platform/z63_c201/fenestra_gate.c',
        'src/nvm_guard.c', 'src/nvm_virtual.c',
        'src/platform/z63_c201/data_service.c', 'src/platform/z63_c201/z63_boot_read.c',
        out / 'z63_nvm_virtual_port.c',
        *worker_sources)
    port_objects = compile_pie_sources(
        out, 'port', sources,
        defines=('FX_CARD_PORT_INPUTS=1', 'FX_CARD_PORT_ATTACH=fx_z63_card_port_attach',
                 'FX_Z63_EMBEDDED=1', 'FX_PORT_HAS_PREIMAGE_CHECK=1', *no_alias,
                 *(('FX_Z63_QEMU_CARD_FS_TEST=1',)
                   if os.environ.get('FX_Z63_QEMU_CARD_FS_TEST') == '1' else ()),
                 # 1 stock, 2 all, 3 page/navigation, 4 text/font, 5 page, 6 navigation, 7 all except page.
                 # 8 repeats mode 2 with a Port-local menu owner. No menu publication.
                 *(('FX_Z63_MENU_PASS=' + os.environ['FX_Z63_MENU_PASS'],)
                   if os.environ.get('FX_Z63_MENU_PASS') in ('1', '2', '3', '4', '5', '6', '7', '8') else ()),
                 *(('FX_ROUTE_SKIP=' + os.environ['FX_ROUTE_SKIP'],)
                   if os.environ.get('FX_ROUTE_SKIP') else ()),
                 *(('FX_Z63_PRO_RES_WRITER=1',) if prores_writer else ()),
                 *(('FX_Z63_ROUTE_B_PRODUCTION=1',) if routeb_enabled() else ()),
                 *(('FX_Z63_OPEN_GATE_50P=1',)
                   if os.environ.get('FENESTRA_Z63_OPEN_GATE_50P') == '1' else ()),
                 *(('FX_Z63_H265_QUALITY=1',) if h265_quality else ())),
        include_dirs=(ROOT / 'core' / 'extension_gate', ROOT / 'adapters' / 'fenestra', out),
        timeout=timeout)
    nor_latched = ','.join(
        f'{{{row["resource"]}u,0u,(uintptr_t)UINT64_C({row["slot"]:#x})}}'
        for row in nor_resource['latched_slots'])
    nor_origin = 0x40000000
    nor_length = 0x48000000 - nor_origin
    (out / 'z63_nor_port.c').write_text(
        '#include "fenestra_hooks.h"\n'
        '#include "fenestra_nor_cpu_native.h"\n'
        '#include "fenestra_nor_redirect.h"\n'
        '#include "fenestra_nor_sdk.h"\n'
        'extern const FxNorCpuNativeProfile fx_z63_nor_cpu_profile;\n'
        'static const FxNorNative fx_z63_nor = {\n'
        f'    .window = {{.geometry = {{UINT64_C({nor_origin:#x}),UINT64_C({nor_origin:#x}),0u,UINT64_C({nor_length:#x})}}, '
        '.access = {(void *)&fx_z63_nor.guard, fx_nor_guarded_words}},\n'
        f'    .guard = {{(const volatile int32_t *)UINT64_C({nor_access["request_mutex"]}), '
        f'(int32_t (*)(int32_t))UINT64_C({nor_access["try_lock"]}), '
        f'(int32_t (*)(int32_t))UINT64_C({nor_access["unlock"]}), {{NULL, fx_native_nor_read_words}}}},\n'
        '};\n'
        f'static const FxNorLatchedSlot fx_z63_nor_latched[] = {{{nor_latched}}};\n'
        'static const FxNorRedirectPort fx_z63_nor_redirect = {\n'
        '    &fx_z63_nor.window,\n'
        f'    (uint32_t (*)(uint32_t, FxNorResourceInfo *))UINT64_C({nor_resource["describe"]:#x}),\n'
        f'    {nor_resource["limit"]}u,\n'
        '    fx_native_nor_cpu_make_port,\n'
        '    &fx_z63_nor_cpu_profile,\n'
        f'    UINT64_C({nor_cpu["code_begin"]:#x}), UINT64_C(0x45980000),\n'
        f'    fx_z63_nor_latched, {len(nor_resource["latched_slots"])}u,\n'
        '    fx_native_nor_bulk_read,\n'
        '    &fx_z63_nor,\n'
        '};\n'
        'FxResult fx_z63_nor_resource(void *context, uint32_t op, const FxNamedBinding *binding,\n'
        '    FxPlatformOwner *owner, uint64_t token, uint64_t *cookie,\n'
        '    const FxServiceRequest *q, FxServiceReply *a) {\n'
        '    (void)context;\n'
        '    return fx_native_nor_resource(&fx_z63_nor, op, binding, owner, token, cookie, q, a);\n'
        '}\n'
        'FxResult fx_z63_nor_redirect_resource(void *context, uint32_t op, const FxNamedBinding *binding,\n'
        '    FxPlatformOwner *owner, uint64_t token, uint64_t *cookie,\n'
        '    const FxServiceRequest *q, FxServiceReply *a) {\n'
        '    (void)context; (void)binding;\n'
        '    return fx_native_nor_redirect_resource(&fx_z63_nor_redirect, op, owner, token, cookie, q, a);\n'
        '}\n',
        encoding='ascii')
    nor_port_obj = compile_pie_sources(out, 'nor_port', (out / 'z63_nor_port.c',), timeout=timeout)
    port_objects.extend(nor_port_obj)
    iat_source, imported_core_syms = build_port_iat_source(out, core['exports'], port_objects)
    iat_objects = compile_pie_sources(out, 'iat', (iat_source,), timeout=timeout)
    elf, pie, table = link_pie(
        out, 'port', (*port_objects, *iat_objects), 'fx_card_port_install',
        flags=(*link_flags, *worker_flags, '--wrap=fx_card_boot_open', '--undefined=fx_z63_gyro_debug_snapshot',
               '--undefined=fx_core_import_hashes', '--undefined=fx_core_iat'),
        tail_rx='__fx_z63_exec_end = ALIGN(., 4096);', timeout=timeout)
    trampoline = table['fx_z63_user_return'][0]
    trampoline_end = table['fx_z63_user_return_end'][0]
    if (trampoline & 4095 or trampoline_end - trampoline != 4096 or
        not table['__fx_z63_exec_end'][0] <= pie['rx_bytes'] or
        not trampoline_end <= table['__fx_z63_exec_end'][0]):
        raise ValueError('C2.01 EL0 return page or executable region out of bounds')
    hashes_off = table['fx_core_import_hashes'][0] if imported_core_syms else 0
    iat_off = table['fx_core_iat'][0] if imported_core_syms else 0
    reloc_bytes = b''.join(struct.pack('<I', off) for off in pie['relocs'])
    patched = bytearray(pie['image']) + bytearray(reloc_bytes)
    struct.pack_into(
        '<8I', patched, 80,
        pie['rx_bytes'], pie['rw_file_bytes'], pie['rw_mem_bytes'],
        len(pie['image']), len(pie['relocs']),
        len(imported_core_syms), hashes_off, iat_off,
    )
    port_crc = zlib.crc32(patched[16:], zlib.crc32(patched[:12])) & 0xffffffff
    struct.pack_into('<I', patched, 12, port_crc)
    image = bytes(patched)
    pointers = tuple(table[name][0] for name in entries)
    expected = (PORT_MAGIC, PORT_ABI, HEADER.size, port_crc, ident[:32], ident[32:],
                pie['rx_bytes'], pie['rw_file_bytes'], pie['rw_mem_bytes'],
                len(pie['image']), len(pie['relocs']), len(imported_core_syms), hashes_off, iat_off,
                *pointers)
    if HEADER.unpack_from(image) != expected or any(
            pc % 4 or not HEADER.size <= pc <= pie['rx_bytes'] - 4 for pc in pointers):
        raise ValueError('invalid C2.01 Port entry table')
    for name in PROFILES:
        pc, size, kind = table[name]
        if kind.upper() not in ('R', 'D') or pc % 8 or not size or pc + size > pie['rx_bytes']:
            raise ValueError('invalid read-only Port profile '+name)
    card = out/'FENESTRA'
    port = card/'PORTS'/(port_target_tag(TARGET, profile['sha256'])+'.BIN')
    port.parent.mkdir(parents=True)
    (card/'BOOT.BIN').write_bytes(payload)
    port.write_bytes(image)
    result = dict(target=TARGET, status='setup-diagnostics-candidate',
                  firmware_tag=firmware_tag(profile['sha256']), port_abi=PORT_ABI, pie=True,
                  core_sha256=core['core_sha256'], core_abi_sha256=core['core_abi_sha256'],
                  boot_sha256=sha(payload), boot_file='FENESTRA/BOOT.BIN',
                  application_sha256=profile['sha256'],
                  port_sha256=sha(image), port_crc32=port_crc, port_bytes=len(image),
                  port_rx_bytes=pie['rx_bytes'], port_rw_file_bytes=pie['rw_file_bytes'],
                  port_rw_mem_bytes=pie['rw_mem_bytes'], port_total_mem_bytes=pie['total_mem_bytes'],
                  port_reloc_count=len(pie['relocs']), port_core_imports=len(imported_core_syms),
                  port_capacity=PIE_MAX_BYTES, port_file=port.relative_to(out).as_posix(),
                  routes=len(routes), veneer_island_bytes=len(routes) * 24,
                  ptp_hook_version=1, ptp_capabilities=515,
                  ptp_preimages=ptp_report,
                  safe_format_protection=True, nvm_persistence_guard=True,
                  nor_overlay_routes=True, nor_overlay_default_on=False,
                  nor_routes=[row[3] for row in nor_route_words],
                  nor_solid_end=0x45980000, nor_snor_user_end=0x48000000,
                  nvm_virtual_persistence=True, module_activation=False, runtime_verified=False)
    result["debug_preimages"] = debug_report
    (out/'build.json').write_text(json.dumps(result, indent=2)+'\n', encoding='ascii')
    return result
