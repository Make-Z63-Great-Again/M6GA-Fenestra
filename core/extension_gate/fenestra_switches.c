#include "fenestra_switches.h"
#include <string.h>
void fx_module_switches_init(FxModuleSwitches *s, FxModuleSwitch *items, size_t cap) { if (!s) return; s->items=items; s->count=0; s->capacity=cap; }
static int find(const FxModuleSwitches *s,const char *id) { if (!s||!id) return -1; for(size_t i=0;i<s->count;i++) if(s->items[i].id && strcmp(s->items[i].id,id)==0) return (int)i; return -1; }
int fx_module_switches_set(FxModuleSwitches *s,const char *id,int enabled) { int i=find(s,id); if(i<0) return -1; s->items[i].enabled=enabled?1u:0u; return 0; }
int fx_module_switches_enabled(const FxModuleSwitches *s,const char *id,int fallback) { int i=find(s,id); return i<0 ? fallback : s->items[i].enabled!=0; }
size_t fx_module_switches_migrate_mask(FxModuleSwitches *s,uint32_t mask,const char *const *ids,size_t n) { size_t migrated=0; if(!s||!ids) return 0; for(size_t bit=0;bit<n && bit<32;bit++) if(ids[bit] && find(s,ids[bit])>=0) { if(mask & (UINT32_C(1)<<bit)) { fx_module_switches_set(s,ids[bit],1); migrated++; } } return migrated; }
