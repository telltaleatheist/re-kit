#pragma once
#include <string>

// The parts the Windows helper scripts share (update.cpp).
namespace rekit::script {

bool safe(const std::string& s);           // no % or ": the script can carry it
std::string wait_for(unsigned long pid);   // its start: until the game's process has gone
std::string finish(const std::string& restart);  // its last lines: the game started again ("" not), the script removed

}  // namespace rekit::script
