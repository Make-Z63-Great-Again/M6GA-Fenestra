/* View Assist for S-Log3 and Log3G10: choosing the display tables, and what the Port calls. */
#ifndef LOG_VIEW_ASSIST_H
#define LOG_VIEW_ASSIST_H
#include <stdbool.h>
#include "log_view_assist_record.h"

/* ---- choice, no side effects ---- */
enum { RWVA_SCENE_OTHER = 0u, RWVA_SCENE_VIDEO = 1u, RWVA_SCENE_PHOTO = 2u };
typedef struct {
    uint32_t scene;          /* RWVA_SCENE_*; playback, menu pictures and anything unknown are OTHER */
    uint32_t view_assist;    /* 1 = on */
    uint32_t log_type;       /* curve really in use */
    uint32_t screen;         /* RWVA_REAR / RWVA_VIEWFINDER */
    uint32_t enabled;        /* 1 = the plugin wants our tables */
    const RwvaSet *user;     /* published user LUT record or 0 */
} RwvaInputs;
/* The set for this Log type and screen, or 0 for the stock tables (N-Log, any unknown value). */
const RwvaSet *rwva_find(uint32_t log_type, uint32_t screen);
/* One record of that set, or 0. */
const void *rwva_record(const RwvaSet *set, uint32_t kind);
const void *rwva_select(uint32_t log_type, uint32_t screen, uint32_t kind);
/* The whole decision of spec section 2; 0 = leave the stock choice alone. */
const RwvaSet *rwva_choose(const RwvaInputs *in);

/* ---- called by the Port ---- */
/* False until every needed firmware fact is confirmed (log_view_assist_firmware.h). */
bool rwva_available(void);
/* Plugin on/off. Off after start. z63.view_assist SYNC -> true, RESTORE / detach / plugin failure -> false;
 * the next tick then brings the stock tables back. The type carried by SYNC is not used: only the curve
 * really in use counts. */
void rwva_enable(bool on);
/* Power-off, PANIC, or before the Port takes its routes away: from now on, until the Port is loaded again,
 * every choice is "stock", the user LUT included, and one upload is requested at once without waiting for the tick.
 * If there is time, keep ticking until rwva_stock_shown() before the routes go: an upload that is running
 * now can overwrite the request, and only a tick repeats it. */
void rwva_shutdown(void);
/* Call from one periodic Port task, at least every 200 ms, also while disabled. When the picture on
 * the screen was made with another choice than the present one, it lets the stock code upload again. */
void rwva_tick(void);
/* z63.view_assist INVALIDATE: one more upload even without a change. */
void rwva_invalidate(void);
/* z63.view_assist QUERY: 1 if this table kind exists for the present Log type and screen. */
uint32_t rwva_query(uint32_t kind);
/* True when the last upload used the stock tables. */
bool rwva_stock_shown(void);
/* True while a user LUT record is published (it may be chosen at any moment) or was used by the last upload. */
bool rwva_in_use(const RwvaSet *record);

/* ---- called by log_view_assist_entry.S ---- */
void rwva_on_full_select(RwRegs *r);
void rwva_on_matrix_select(RwRegs *r);
#endif
