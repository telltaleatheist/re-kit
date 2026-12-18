#pragma once

// The disc module (target rekit_disc): disc images (.iso, .bin, .img, a Nero .nrg) and cue sheets as sources, in a
// picked file, on a drive or inside archives, with a cue's audio tracks listed (Found::audio). rekit/disc.h reads them.
//
// Target rekit registers it by itself. A game on rekit_core that reads discs links rekit_disc and calls this once at
// start; one that doesn't carries no disc reading, and a disc image the player picks is refused with
// kCantReadMessage (rekit/sources.h).
namespace rekit {

void register_disc_images();

}  // namespace rekit
