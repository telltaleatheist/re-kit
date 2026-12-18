// Target rekit: the whole kit, every module registered before a walk (source_modules.h).
#include "rekit/disc_images.h"
#include "source_modules.h"

namespace rekit::detail {
void default_modules() { register_disc_images(); }
}  // namespace rekit::detail
