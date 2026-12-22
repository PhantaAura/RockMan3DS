#ifndef STAGE_COMMON_GTE_H
#define STAGE_COMMON_GTE_H

#include "psyq/inline_c.h"

#define STCOM_GTE_SET_MATRIX(p) do { gte_SetRotMatrix((const void *)(p)); gte_SetTransMatrix((const void *)(p)); } while (0)
#define STCOM_GTE_LDV0(p)       gte_ldv0((const void *)(p))
#define STCOM_GTE_RTV0TR()      gte_rt()
#define STCOM_GTE_STLVNL(p)     gte_stlvnl((void *)(p))
#define STCOM_GTE_RTPS()        gte_rtps()
#define STCOM_GTE_STSXY(p)      gte_stsxy((void *)(p))

#endif /* STAGE_COMMON_GTE_H */
