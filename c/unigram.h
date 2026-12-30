#ifndef UG_UNIGRAM_H
#define UG_UNIGRAM_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ug_model ug_model;
typedef enum { UG_OK, UG_INVALID, UG_LIMIT, UG_NOMEM } ug_status;

/* Length-delimited input. NULL is allowed only for zero-length data.
   Output pointers are required. Free arrays with free(), models with ug_free().
   Empty results may be NULL. No NUL terminator is added. */
ug_status ug_load(const uint8_t *wire, size_t n, ug_model **out);
void ug_free(ug_model *model);
size_t ug_size(const ug_model *model);
ug_status ug_encode(const ug_model *model, const uint8_t *data, size_t n,
                    uint16_t **ids, size_t *count, uint64_t *score);
ug_status ug_decode(const ug_model *model, const uint16_t *ids, size_t count,
                    uint8_t **data, size_t *n);

#ifdef __cplusplus
}
#endif
#endif
