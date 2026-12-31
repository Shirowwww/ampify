#pragma once

// What `ampify report` asks Windows itself. Read with Windows' own calls: PowerShell took half a second for each part,
// and nothing came out where a policy blocks it.

#include <string>

namespace ampify::cli {

// Windows' version, the languages, the screens and the text scale, one per line.
std::string WindowsText();

// The graphics memory Apple Music holds, one line for its own ("dedicated", the card's) and the PC's ("shared", all that an
// integrated card has). Empty when it is not running or Windows does not count it.
std::string VideoMemoryText();

// The crashes and hangs of Apple Music or Ampify in Windows' event log over the last 14 days, newest first, 30 at most.
std::string CrashesText();

}  // namespace ampify::cli
