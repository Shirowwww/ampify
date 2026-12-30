#pragma once

// `ampify_tests --serve-cli`: the commands of `ampify`, one after the other in this process, for tools/test_cli.py. Starting
// a program costs Windows 50 to 800 ms, and that file runs some 300 commands.

namespace ampify::test {

// Reads one request a line on the standard input, {"arguments": [...], "input": "...", "folder": "...", "environment":
// {"NAME": "value"}}, and answers {"code": 0, "out": "...", "err": "..."} on the standard output, until the input ends.
int ServeCli();

}  // namespace ampify::test
