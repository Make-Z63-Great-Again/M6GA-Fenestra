#ifndef FX_Z63_MS_REWRITE_PORT_H
#define FX_Z63_MS_REWRITE_PORT_H

#include <stdint.h>

/* A confirmation either failed, queued a legacy event, or already committed
 * the encoder choice. Only the last case supersedes late UI restores. */
enum { FX_VIDEO_MENU_REFUSED, FX_VIDEO_MENU_EVENT, FX_VIDEO_MENU_COMMITTED };
int fx_z63_video_menu_rate(uint32_t owner, uint32_t generation, uint32_t index);
int fx_z63_video_menu_grade(uint32_t owner, uint32_t generation, uint32_t grade);

/* Current synchronous grade lease (generation:owner), zero if unbound. */
uint64_t fx_z63_video_grade_binding(void);
/* The caller's live stack object identifies one synchronous native selection. */
int fx_z63_video_grade_begin(const void *ticket);
int fx_z63_video_grade_reserved(uint32_t owner, uint32_t generation, uint32_t grade, const void *ticket);
void fx_z63_video_grade_end(const void *ticket);

int fx_z63_video_menu_nraw(uint32_t owner, uint32_t generation, uint32_t pick);

void fx_z63_rewrite_tick(void);
void fx_z63_rewrite_shutdown(void);
void fx_z63_rewrite_resume(void);

#endif
