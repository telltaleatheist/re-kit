#include "rekit/family.h"

namespace rekit {

namespace {
const Family* g_family = &kBattleTechFamily;
}

const Family& family() { return *g_family; }
void use_family(const Family& f) { g_family = &f; }

}  // namespace rekit
