#pragma once

// Commands sent to Apple's engine (AMPLibraryAgent.exe) the way Apple Music's own window sends them:
// AMP.Core.IAMPLibrary.MediaAppExecAgentCommandAsync, which takes one text. The engine answers "library not open"
// (9039) to a connection of our own, so the kernel uses the window's, met the first time the window sends a command.

#include <string>

namespace ampify::win {

// Starts looking for the window's connection, once, in AppleMusic.exe. What the window sends goes through untouched
// and unread. False with `failure` when that cannot work here, such as in a version whose layout is not known.
bool FollowAgentConnection(std::string& failure);

// Sends `command` (src/core/player/engine_queue.hpp) and returns the engine's answer; empty with `failure` when it
// could not be asked. Waits for the answer, `limitMs` at most: any thread but the interface one. The engine may still
// carry out a command it did not answer in time.
inline constexpr unsigned long kAgentAnswerLimitMs = 3000;
std::string SendAgentCommand(const std::string& command, std::string& failure, unsigned long limitMs = kAgentAnswerLimitMs);

}  // namespace ampify::win
