#pragma once
#include <cstdint>
namespace dashmods {
const char *active();
const char *selected();
const char *status();
void cycle();
uint32_t mesh_offset(int block);
}
