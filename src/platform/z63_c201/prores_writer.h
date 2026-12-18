#ifndef FENESTRA_Z63_PRO_RES_WRITER_H
#define FENESTRA_Z63_PRO_RES_WRITER_H

#include <stdint.h>

#define FX_Z63_PRO_RES_TEMPLATE_LEN 86u
#define FX_Z63_PRO_RES_NAME_LEN_OFF 50u
#define FX_Z63_PRO_RES_NAME_OFF 51u
#define FX_Z63_PRO_RES_NAME_BYTES 31u

uint32_t fx_z63_prores_writer_type_value(uint32_t grade);
void fx_z63_prores_writer_type(volatile uint32_t *type_field, uint32_t grade);
int fx_z63_prores_writer_template(const uint8_t *stock, uint8_t *out,
                                  uint32_t length, uint32_t grade);
uint32_t fx_z63_prores_writer_nctg(uint32_t grade, uint32_t file_type,
                                   uint32_t current_class);
uint32_t fx_z63_prores_writer_fourcc(uint32_t fourcc);

#endif
