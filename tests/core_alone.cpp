// Links rekit_core with no module beside it, as a game that reads no disc image does: a name of a module used straight
// from the core fails this link. Nothing to run.
#include "rekit/sources.h"

int main() { return rekit::find_source("", {}).game.empty() ? 0 : 1; }
