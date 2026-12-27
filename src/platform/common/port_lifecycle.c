#include "port_state.h"
#include "port_bootpkg.h"
#include "fenestra_memory.h"
#include "fenestra_nvm_guard.h"
#include "fenestra_nvm_virtual.h"
#include "fenestra_native_scene.h"
#include "fenestra_resources.h"

#ifdef FX_CARD_PORT_INPUTS
extern int fx_card_port_boot_aborted(void);
extern int fx_card_port_card_mounted(void);
extern void fx_card_port_wait_boot(void);
extern void fx_card_port_notify_shutdown(void);
extern void fx_card_port_cancel_shutdown(void);
extern int fx_card_port_nvm_clear(void);
extern uint32_t fx_card_port_nvm_status(int clearing);
#endif
#ifdef FX_Z63_SHUTDOWN_CLEANUP
static void media_lost(FxPortState *s) {
    if (!fx_port_latch_loss(s ? fx_port_core_startup(s) : 0) || !s) return;
    FxWorkerWait *lw = fx_port_core_loader_wait(s);
    if (lw->initialized) fx_worker_wait_signal(lw);
}

extern void fx_card_port_quiesce(void);
extern int fx_z63_app_ready(void);
extern int fx_card_port_wait_attach_idle(uint32_t max_ms);
extern void fx_card_port_uninstall(int threads_idle);
extern void fx_z63_set_loader_exited(uint32_t v);
extern uint32_t fx_z63_loader_exited(void);
extern int fx_z63_wait_resume(void);
extern void fx_z63_record_roots(uintptr_t font_root, uintptr_t attr_root);
extern void fx_z63_take_roots(uintptr_t *font_out, uintptr_t *attr_out);
void fx_port_menu_record_roots(uintptr_t font_root, uintptr_t attr_root) {
    fx_z63_record_roots(font_root, attr_root);
}
static int shutdown_clean(FxStartupService *startup, uint32_t ep) {
    /* A failed stop also finishes the epoch. Never rearm a failed cleanup. */
    return fx_startup_service_shutdown_completed(startup, ep) &&
           atomic_load_explicit(&startup->error, memory_order_acquire) == FX_OK;
}
static int restore_root(uintptr_t addr, uintptr_t ours, uintptr_t stock) {
    return stock && (atomic_compare_exchange_strong_explicit((_Atomic uintptr_t *)addr,
        &ours, stock, memory_order_acq_rel, memory_order_acquire) || ours == stock);
}
int fx_port_menu_uninstall(FxPortState *s) {
    if (!atomic_load_explicit(&s->menu_attached, memory_order_acquire)) return !atomic_load(&s->menu_claiming);
    uint32_t free = 0u;
    if (!atomic_compare_exchange_strong(&s->text_lock, &free, 1u)) return 0;
    FxNativePage *p = fx_port_stock_page(2u, FX_PORT_SETUP_ID);
    FxNativeTextBank *bank = atomic_load_explicit(&s->text_bank, memory_order_acquire);
    if (!p || !bank || !restore_root((uintptr_t)&p->descriptor, (uintptr_t)s, FX_PORT_SETUP_DESCRIPTOR)) {
        atomic_store(&s->text_lock, 0u);
        return 0;
    }
    atomic_store_explicit(&s->menu_attached, 0u, memory_order_release);
    uintptr_t orig_font = 0u, orig_attr = 0u;
    fx_z63_take_roots(&orig_font, &orig_attr);
    int fonts = restore_root(FX_PORT_FONT_MAP_ROOT, (uintptr_t)bank->fonts, orig_font);
    int attrs = restore_root(FX_PORT_TEXT_ATTR_ROOT, (uintptr_t)bank->attributes, orig_attr);
    if (fonts && attrs) atomic_store_explicit(&s->menu_claiming, 0u, memory_order_release);
    atomic_store_explicit(&s->text_lock, 0u, memory_order_release);
    return fonts && attrs;
}
static inline void try_install_menu_if_alive(void) {
    if (!fx_card_port_boot_aborted()) fx_port_try_install_menu();
}
static int loader_aborted(FxStartupService *startup) {
    return fx_port_media_removed() || fx_startup_service_shutting_down(startup);
}
static int loader_drain(FxPortState *s, FxStartupService *startup, const FxPortHal *hal) {
    uint32_t ep = fx_startup_service_begin_shutdown(startup);
    if (fx_port_media_removed()) fx_card_port_quiesce();
    else if (hal->features && hal->features->on_shutdown_begin && fx_sd_cleanup_open(&startup->shutdown_epoch, ep))
        hal->features->on_shutdown_begin(s, ep);
    for (uint32_t step = 0u; step < 280u && fx_sd_cleanup_open(&startup->shutdown_epoch, ep); ++step) {
        fx_startup_service_tick(startup);
        if (fx_startup_service_shutdown_completed(startup, ep) ||
            !fx_sd_cleanup_open(&startup->shutdown_epoch, ep)) break;
        (void)fx_port_task_delay_ticks(5u);
    }
    /* A delayed STOP may finish after Sysc has closed the I/O window. */
    int clean = shutdown_clean(startup, ep);
    fx_startup_service_end_cleanup(startup, ep);
    if (hal->features && !s->workers_stopped && !fx_startup_service_shutdown_completed(startup, ep)) {
        for (uint32_t i = 0u; i < 1200u && fx_sd_same_active(&startup->shutdown_epoch, ep); ++i) {
            if (fx_port_task_delay_ticks(50u) != FX_OK ||
                startup->backend.stop(startup->backend.context, ep) != FX_BUSY) break;
        }
    }
    int idle = (clean || s->workers_stopped) && fx_card_port_wait_attach_idle(300u);
    if (idle) {
        for (uint32_t i = 0u; !(idle = fx_port_menu_uninstall(s)) && i < 3u; ++i)
            (void)fx_port_task_delay_ticks(5u);
    }
    fx_card_port_uninstall(idle);
    fx_z63_set_loader_exited(1u);
    return idle && clean && hal->features && !fx_port_media_removed() && fx_z63_wait_resume();
}
#else
static int loader_aborted(FxStartupService *startup) { (void)startup; return 0; }
void fx_port_menu_record_roots(uintptr_t font_root, uintptr_t attr_root) {
    (void)font_root; (void)attr_root;
}
static inline void try_install_menu_if_alive(void) { fx_port_try_install_menu(); }
#endif

void fx_port_seed_accounting(FxPortState *s) {
    FxSharedAccounts *acc = fx_port_core_accounts(s);
    if (atomic_load_explicit(&acc->ready, memory_order_acquire)) return;
    FxIndexMemory mem = {0, fx_port_map_allocate, fx_port_map_release};
    FxNativeUiDispatch *uid = fx_port_core_ui_dispatch(s);
    FxCapacityRegistry *cap = fx_port_core_capacity(s);
    FxWorkerWait *lw = fx_port_core_loader_wait(s);
    (void)fx_shared_accounts_init(acc, mem, (uint32_t)sizeof(*s), (uint32_t)sizeof(uid->tasks));
    fx_linux_account(fx_port_core_linux(s), fx_account_observer(fx_shared_account_row(&acc->state, "debug.linux")));
    fx_linux_account_packets(fx_port_core_linux(s), mem,
        fx_account_observer(fx_shared_account_row(&acc->state, "debug.linux.packets")),
        fx_account_observer(fx_shared_account_row(&acc->state, "debug.linux.metadata")));
    if (fx_port_ui_space_ready(s) == FX_OK)
        (void)fx_platform_capacity_init(cap, fx_port_core_capacity_domains(s), mem,
            fx_account_observer(fx_shared_account_row(&acc->state, "capacity.metadata")),
            fx_port_core_ui_space(s));
    if (!lw->initialized) {
        (void)fx_worker_wait_init(lw, fx_port_platform(), 10u);
        lw->event_capacity = fx_capacity_find(cap, "rtos.events");
    }
    fx_port_core_hooks(s)->page_observer = fx_account_observer(&acc->pages);
    fx_port_core_hooks(s)->owner_account = fx_account_hook_storage;
    uid->tasks.owner_account = fx_account_task_storage;
    for (const FxNativeTextBank *b = atomic_load_explicit(&s->text_bank, memory_order_seq_cst); b; b = b->previous)
        fx_retained_account(fx_shared_text_account(acc), (_Atomic uint32_t *)&b->accounted, b->bytes);
    fx_native_apps_account_retained(atomic_load_explicit(&s->apps, memory_order_seq_cst));
    FxNativeModules *m = atomic_load_explicit(&s->management, memory_order_seq_cst);
    if (m) {
        fx_retained_account(fx_shared_ui_account(acc), &s->management_accounted, (uint32_t)sizeof(*m));
        fx_native_ui_account_retained(&m->ui);
        (void)fx_module_manager_account(&m->manager, fx_account_observer(&acc->indexes),
                                        fx_account_observer(&acc->inspect));
    }
    if (atomic_load_explicit(&s->task_stack, memory_order_seq_cst))
        fx_retained_account(fx_shared_loader_account(acc), &s->stack_accounted, 65536u + 16u);
    atomic_fetch_or(&acc->state.flags, FX_ACCOUNT_SEEDED);
}

FxResult fx_port_alloc_module_slots(FxPortState *s, FxSharedAccounts *acc, uint32_t count) {
    if (s->workers) return count == s->capacity ? FX_OK : FX_STALE;
    if (count > FX_MODULE_OWNER_LIMIT) return FX_BUDGET;
    if (!count) return FX_OK;
    uint32_t bytes = count * 4u * (uint32_t)sizeof(uintptr_t);
    s->workers = fx_port_allocate(bytes);
    if (!s->workers) return FX_BUDGET;
    FxAllocationObserver observer = fx_account_observer(&acc->loader);
    fx_allocation_observe(observer, bytes, FX_ALLOC_REQUESTED);
    memset(s->workers, 0, bytes);
    s->services = (FxPortServices **)(s->workers + count);
    s->residents = (FxResident **)(s->services + count);
    s->owners = (_Atomic(FxPlatformOwner *) *)(s->residents + count);
    s->capacity = count;
    fx_allocation_observe(observer, bytes, FX_ALLOC_PUBLISHED);
    return FX_OK;
}

/* Directory order and BOOTPKG priority order need not match. Keep each parked
 * task's owner slot, including holes left by an interrupted first boot. */
FxResult fx_port_match_retained(FxPortState *s, FxBootPkg *pkg, FxDiscoveredModule *dir) {
    if (!s->warm_count) return FX_OK;
    for (uint32_t i = 0; i < s->capacity; ++i) {
        if (s->residents[i]) return FX_STALE;
        if (!s->workers[i]) continue;
        const char *id = fx_port_worker_identity(s->workers[i]);
        if (!id) return FX_STALE;
        uint32_t j = 0u;
        while (j < s->capacity && memcmp(id, pkg ? pkg->entries[j].stem : dir[j].id, FX_MODULE_ID_BYTES)) ++j;
        if (j == s->capacity) return FX_STALE;
        if (j == i) continue;
        if (pkg && pkg->static_gates) return FX_STALE; /* Owner indices also address the verified switch table. */
        if (pkg) {
            FxBootPkgEntry tmp = pkg->entries[i]; pkg->entries[i] = pkg->entries[j]; pkg->entries[j] = tmp;
        } else {
            FxDiscoveredModule tmp = dir[i]; dir[i] = dir[j]; dir[j] = tmp;
        }
    }
    return FX_OK;
}

static uint32_t current_nvm_status(FxPortState *s) {
#ifdef FX_CARD_PORT_INPUTS
    return fx_card_port_nvm_status((int)atomic_load_explicit(&s->clear_nvm_requested, memory_order_acquire));
#else
    (void)s;
    return (uint32_t)fx_port_nvm_guard_active();
#endif
}

static void loader_step_nvm_and_settle(FxPortState *s, FxStartupService *startup, int card_mounted) {
#ifdef FX_CARD_PORT_INPUTS
    int sd_now = fx_startup_service_shutting_down(startup);
    if (card_mounted && !sd_now && atomic_exchange_explicit(&s->clear_nvm_requested, 0u, memory_order_acq_rel)) {
        if (fx_card_port_nvm_clear() == FX_BUSY)
            atomic_store_explicit(&s->clear_nvm_requested, 1u, memory_order_release);
    }
    if (atomic_load_explicit(&s->nvm_guard_latched, memory_order_acquire) == 1u) {
        uint32_t sd_ep = atomic_load_explicit(&startup->shutdown_epoch, memory_order_acquire);
        if (!fx_sd_is_active_word(sd_ep) && card_mounted)
            (void)fx_card_port_nvm_poll(0u, 0);
    }
#endif
    if (!atomic_load_explicit(&s->boot_settled, memory_order_relaxed)) {
        uint32_t cur_phase = atomic_load_explicit(&startup->phase, memory_order_acquire);
        if (cur_phase == FX_STARTUP_READY || cur_phase == FX_STARTUP_RUNNING ||
            (cur_phase == FX_STARTUP_IO_ERROR &&
             (card_mounted || startup->journal.error != FX_IO || startup->inspect_attempts >= 100u))) {
            startup->automatic_attempted = 1u;
            atomic_store_explicit(&s->boot_settled, 1u, memory_order_release);
        }
    }
}

static int loader_step_modules(FxPortState *s, FxStartupService *startup) {
    uint32_t count = atomic_load_explicit(&s->modules, memory_order_acquire);
    uint64_t n_cnt = 0u, hz_cnt = 0u;
    __asm__ volatile("mrs %0,cntpct_el0; mrs %1,cntfrq_el0" : "=r"(n_cnt), "=r"(hz_cnt));
    uint64_t now_ms = hz_cnt ? (n_cnt / hz_cnt * 1000u + n_cnt % hz_cnt * 1000u / hz_cnt) : 0u;
    int shutting_now = fx_startup_service_shutting_down(startup);
    FxWorkerWait *lw = fx_port_core_loader_wait(s);
    uint32_t res_period = lw->period_ms ? lw->period_ms : 10u;
    int loop_yield = 0;
    for (uint32_t i = 0u; i < count; ++i)
        if (s->residents[i]) {
            if (fx_resident_step(s->residents[i], now_ms, res_period, shutting_now,
                                 hz_cnt ? fx_platform_pulse : 0, fx_native_scene_poll, fx_native_module_fault))
                loop_yield = 1;
        }
    for (uint32_t i = 0u; i < count; ++i)
        if (s->workers[i]) {
            if (shutting_now) fx_port_worker_shutdown(s->workers[i]);
            if (fx_port_worker_phase(s->workers[i]) == FX_PORT_WORKER_FAULT)
                fx_native_module_fault(&s->services[i]->platform, (FxResult)fx_port_worker_error(s->workers[i]));
        }
    return loop_yield;
}

static uint32_t loader_delay(FxPortState *s, uint32_t *last_ptp_exec, uint32_t *ptp_hot) {
    FxPtp *ptp = fx_port_core_ptp(s);
    if (fx_port_menu_ptp_active() && atomic_load_explicit(&ptp->enabled, memory_order_acquire)) {
        uint32_t execs = ptp->executions;
        if (execs != *last_ptp_exec) {
            *last_ptp_exec = execs;
            *ptp_hot = 200u;
        } else if (*ptp_hot) {
            --(*ptp_hot);
        }
        return *ptp_hot ? 1u : 10u;
    }
    *ptp_hot = 0u;
    return 10u;
}

static void loader(void *context) {
    FxPortState *s = context;
    FxStartupService *startup = fx_port_core_startup(s);
    FxWorkerWait *lw = fx_port_core_loader_wait(s);
    const FxPortHal *hal = fx_port_hal();
    uint32_t last_ptp_exec = 0u, ptp_hot = 0u, last_sd_ep = 0u;
    int card_mounted = 0;
    for (;;) {
#ifdef FX_Z63_SHUTDOWN_CLEANUP
        if (!s->boot_timing.loader_enter) s->boot_timing.loader_enter = fx_load_ticks_now();
        int first_mount = !card_mounted;
        card_mounted = fx_port_loader_ready(startup, card_mounted);
        if (!card_mounted) {
            if (!fx_port_media_removed() && !fx_startup_service_shutting_down(startup)) {
                (void)fx_port_task_delay_ticks(10u);
                continue;
            }
            if (!loader_drain(s, startup, hal)) return;
            continue;
        }
        if (!s->boot_timing.loader_card_ready) s->boot_timing.loader_card_ready = fx_load_ticks_now();
        if (first_mount && hal->features && hal->features->on_loader_ready) {
            hal->features->on_loader_ready(s);
            if (loader_aborted(startup)) continue;
        }
#elif defined(FX_CARD_PORT_INPUTS)
        card_mounted = fx_card_port_card_mounted();
#endif
        uint64_t loop_ticket = fx_worker_wait_ticket(lw);
        uint32_t old_phase = atomic_load(&startup->phase), old_desired = atomic_load(&startup->desired);
        uint32_t old_error = atomic_load(&startup->error), old_abnormal = atomic_load(&startup->abnormal_flag);
        uint32_t old_cfg_err = atomic_load(&startup->config_error), old_cmd = atomic_load(&startup->command);
        uint32_t old_mphase = atomic_load(&s->phase), old_nvm = current_nvm_status(s);
        fx_startup_service_tick(startup);
        if (loader_aborted(startup)) continue;
        loader_step_nvm_and_settle(s, startup, card_mounted);
        fx_port_ptp_poll();
        int loop_yield = loader_step_modules(s, startup);
        if (hal->features && hal->features->on_loader_tick)
            hal->features->on_loader_tick(s);
        uint32_t cur_sd_ep = atomic_load_explicit(&startup->shutdown_epoch, memory_order_acquire);
        if (!fx_startup_service_shutting_down(startup)) {
            if (cur_sd_ep != last_sd_ep) {
                /* R96-97: close any shutdown_stop-vs-cancel race on Module Manager. */
                FxNativeModules *m = atomic_load_explicit(&s->management, memory_order_acquire);
                if (m) fx_module_manager_resume(&m->manager);
            }
            if (cur_sd_ep != last_sd_ep || old_phase != atomic_load(&startup->phase) ||
                old_desired != atomic_load(&startup->desired) || old_error != atomic_load(&startup->error) ||
                old_abnormal != atomic_load(&startup->abnormal_flag) ||
                old_cfg_err != atomic_load(&startup->config_error) ||
                old_cmd != atomic_load(&startup->command) || old_mphase != atomic_load(&s->phase) ||
                old_nvm != current_nvm_status(s))
                fx_port_refresh_core(s);
            last_sd_ep = cur_sd_ep;
        }
        uint32_t delay = loader_delay(s, &last_ptp_exec, &ptp_hot);
        if (loop_yield) {
            (void)fx_port_task_delay_ticks(1u);
        } else if (lw->initialized) {
            uint32_t expired = 0u;
            if (fx_worker_wait_step(lw, loop_ticket, delay, &expired) != FX_OK)
                (void)fx_port_task_delay_ticks(delay);
        } else {
            (void)fx_port_task_delay_ticks(delay);
        }
    }
}

void fx_port_ensure_loader_started(FxPortState *s) {
    if (!s) return;
    uint32_t zero = 0u;
    if (!atomic_compare_exchange_strong_explicit(&s->loader_started, &zero, 1u,
            memory_order_acq_rel, memory_order_acquire))
        return;
    s->loader_start = fx_load_ticks_now();
    void *stack = fx_port_allocate(65536u + 16u);
    /* Resume can start directory lookup before task_start returns. */
    atomic_store_explicit(&s->task_stack, stack, memory_order_release);
    FxResult started = stack
        ? fx_port_task_start(&s->task, loader, s, (void *)(((uintptr_t)stack + 15u) & ~(uintptr_t)15u), 65536u)
        : FX_BUDGET;
    if (stack && started != FX_OK && s->task.id < 1) {
        atomic_store_explicit(&s->task_stack, 0, memory_order_release);
        s->task.stack = 0u;
        s->task.stack_bytes = 0u;
        fx_port_release(stack);
    } else if (stack) {
        /* A created task owns its stack even when resume failed. */
        FxSharedAccounts *acc = fx_port_core_accounts(s);
        if (atomic_load_explicit(&acc->ready, memory_order_acquire))
            fx_retained_account(fx_shared_loader_account(acc), &s->stack_accounted, 65536u + 16u);
    }
    if (started != FX_OK) {
        FxStartupService *startup = fx_port_core_startup(s);
        atomic_store_explicit(&s->task_start_error, (uint32_t)started, memory_order_release);
        atomic_store(&startup->error, (uint32_t)started);
        atomic_store(&startup->phase, FX_STARTUP_IO_ERROR);
        atomic_store_explicit(&s->boot_settled, 1u, memory_order_release);
    }
}

#if defined(FX_CARD_PORT_INPUTS) && !defined(FX_Z63_SHUTDOWN_CLEANUP)
static FxResult wait_boot_ready(void) {
    FxPortState *s = fx_port_state();
    if (!s) return FX_STATE;
    FxStartupService *startup = fx_port_core_startup(s);
    uint32_t start_err = atomic_load_explicit(&s->task_start_error, memory_order_acquire);
    if (start_err) return (FxResult)start_err;
    uint64_t start = 0u, hz = 0u;
    __asm__ volatile("mrs %0,cntpct_el0; mrs %1,cntfrq_el0" : "=r"(start), "=r"(hz));
    uint64_t budget = hz ? (hz * 8u) : 0u;
    for (uint32_t step = 0u; step < 4000u; ++step) {
        /* R95: Cancel/abort takes strict precedence over boot_settled. */
        if (fx_startup_service_shutting_down(startup) || fx_card_port_boot_aborted())
            return FX_INTERRUPTED;
        if (atomic_load_explicit(&s->boot_settled, memory_order_acquire)) {
            start_err = atomic_load_explicit(&s->task_start_error, memory_order_acquire);
            return start_err ? (FxResult)start_err : FX_OK;
        }
        if (budget) {
            uint64_t cur = 0u;
            __asm__ volatile("mrs %0,cntpct_el0" : "=r"(cur));
            if (cur - start >= budget) return FX_TIMEOUT;
        }
        if (fx_port_task_delay_ticks(2u) != FX_OK) return FX_IO;
    }
    return FX_TIMEOUT;
}

#endif
#ifdef FX_CARD_PORT_INPUTS
FxResult fx_port_card_port_attach(void) {
    FxPortState *s = fx_port_ensure_early_state();
    if (!s) return FX_BUDGET;
#ifdef FX_Z63_SHUTDOWN_CLEANUP
    /* A mount may precede APP_READY. In that case dispatch owns deferred startup. */
    if (!fx_z63_app_ready()) return FX_OK;
    if (fx_card_port_boot_aborted()) return FX_INTERRUPTED;
    try_install_menu_if_alive();
    fx_port_ensure_loader_started(s);
    /* The loader task now owns all card work. Release the outer attach barrier. */
    if (fx_card_port_boot_aborted()) return FX_INTERRUPTED;
    return (FxResult)atomic_load_explicit(&s->task_start_error, memory_order_acquire);
#else
    fx_port_ensure_loader_started(s);
    FxResult r = wait_boot_ready();
    try_install_menu_if_alive();
    return r;
#endif
}
#endif

#ifdef FX_Z63_SHUTDOWN_CLEANUP
static void z63_shutdown_cleanup(void) {
    FxPortState *s = fx_port_state();
    FxStartupService *startup = s ? fx_port_core_startup(s) : 0;
    uint32_t ep = startup ? fx_startup_service_begin_shutdown(startup) : 0u;
    fx_card_port_notify_shutdown();
    fx_card_port_quiesce();
    /* Only the loader may run backend.stop(), including feature and card cleanup. */
    if (s) {
        FxWorkerWait *lw = fx_port_core_loader_wait(s);
        if (lw->initialized) fx_worker_wait_signal(lw);
    }
    if (s && atomic_load(&s->loader_started) && !atomic_load(&s->task_start_error)) {
        /* The loader owns undo even if a card request outlives this bounded wait. */
        for (uint32_t i = 0u; i < 300u && !fx_z63_loader_exited(); ++i)
            if (fx_port_task_delay_ticks(5u) != FX_OK) break;
        fx_startup_service_end_cleanup(startup, ep);
        return;
    }
    int idle = fx_card_port_wait_attach_idle(300u) && s == fx_port_state();
    if (s) fx_startup_service_end_cleanup(startup, ep);
    if (!s || !atomic_load(&s->loader_started) || atomic_load(&s->task_start_error))
        fx_card_port_uninstall(idle && (!s || fx_port_menu_uninstall(s)));
}
#endif

uint64_t fx_port_system_dispatch(void *message, uint32_t sync) {
    uint32_t event = message ? *(const uint32_t *)((const uint8_t *)message + 32u) : UINT32_MAX;
#ifdef FX_Z63_SHUTDOWN_CLEANUP
    /* Forward the event immediately. Only the loader drains workers, never Sysc. */
    if (fx_port_loss_event(message, event)) media_lost(fx_z63_app_ready() ? fx_port_state() : 0);
    if (fx_port_media_removed() && event != FX_PORT_EVT_SHUTDOWN)
        return fx_port_hal()->comm.system_original(message, sync);
#endif
    if (event == FX_PORT_EVT_SHUTDOWN) {
#ifdef FX_Z63_SHUTDOWN_CLEANUP
        z63_shutdown_cleanup();
#else
#ifdef FX_CARD_PORT_INPUTS
        fx_card_port_notify_shutdown();
#endif
        FxPortState *s = fx_port_state();
        if (s) {
            FxStartupService *startup = fx_port_core_startup(s);
            uint32_t ep = fx_startup_service_begin_shutdown(startup);
            if (atomic_load_explicit(&s->loader_started, memory_order_acquire) &&
                !atomic_load_explicit(&s->task_start_error, memory_order_acquire)) {
                for (uint32_t i = 0u; i < 60u && !fx_startup_service_shutdown_completed(startup, ep); ++i) {
                    if (!fx_sd_same_active(&startup->shutdown_epoch, ep)) break;
                    (void)fx_port_task_delay_ticks(33u);
                }
            }
            fx_startup_service_end_cleanup(startup, ep);
        }
#endif
    } else if (event == FX_PORT_EVT_SHUTDOWN_CANCEL) {
#ifdef FX_CARD_PORT_INPUTS
        fx_card_port_cancel_shutdown();
#endif
        FxPortState *s = fx_port_state();
        if (s) {
            FxStartupService *startup = fx_port_core_startup(s);
            if (fx_startup_service_shutting_down(startup))
                (void)fx_startup_service_cancel_shutdown(startup);
            /* R96-97: resume already-opened Module Manager on SHUTDOWN_CANCEL. */
            FxNativeModules *m = atomic_load_explicit(&s->management, memory_order_acquire);
            if (m) fx_module_manager_resume(&m->manager);
        }
    }
#ifdef FX_CARD_PORT_INPUTS
    if (event == FX_PORT_EVT_CREATE_2ND || event == FX_PORT_EVT_INIT_2ND ||
        event == FX_PORT_EVT_ALL_APP_READY || event == FX_PORT_EVT_APP_READY_SYNC ||
        event == FX_PORT_EVT_APP_READY)
        fx_card_port_wait_boot();
    uint64_t r = fx_port_hal()->comm.system_original(message, sync);
#ifdef FX_Z63_SHUTDOWN_CLEANUP
    if (event == FX_PORT_EVT_APP_READY && !fx_card_port_boot_aborted()) {
        FxPortState *s = fx_port_ensure_early_state();
        try_install_menu_if_alive();
        if (!fx_card_port_boot_aborted()) fx_port_ensure_loader_started(s);
    }
#else
    if (event == FX_PORT_EVT_ALL_APP_READY || event == FX_PORT_EVT_APP_READY_SYNC ||
        event == FX_PORT_EVT_APP_READY)
        try_install_menu_if_alive();
#endif
#else
    uint64_t r = fx_port_hal()->comm.system_original(message, sync);
    if (event == FX_PORT_EVT_APP_READY)
        fx_port_try_install_menu();
#endif
    if (event == FX_PORT_EVT_CARD_MOUNT && fx_port_primary_media_event(message, event) && !fx_port_media_removed()) {
        FxPortState *s = fx_port_state();
        if (s) atomic_store(&fx_port_core_startup(s)->inspect_requested, 1u);
    }
    return r;
}
