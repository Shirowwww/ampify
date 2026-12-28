# Reads this release's section of CHANGELOG.md (from "## <version>" to the next "## ") and writes release_notes.hpp
# into the facts folder, so the kernel shows what changed after an update without a file on disk. A release with no
# section yet gives an empty text: the kernel then shows no panel.

set(AMPIFY_CHANGELOG "${CMAKE_CURRENT_SOURCE_DIR}/CHANGELOG.md")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${AMPIFY_CHANGELOG}")

# MSVC refuses a single string literal over 16380 bytes (C2026): the text goes in pieces cut at line ends, which the
# compiler joins.
set(AMPIFY_NOTES_PIECE_BYTES 8000)

function(ampify_release_section out version)
    file(READ "${AMPIFY_CHANGELOG}" text)
    # The same bytes from a checkout with CRLF line ends as from one with LF.
    string(REPLACE "\r" "" text "\n${text}")
    string(FIND "${text}" "\n## ${version} " start)
    if(start EQUAL -1)
        set(${out} "" PARENT_SCOPE)
        return()
    endif()
    string(SUBSTRING "${text}" ${start} -1 text)
    string(SUBSTRING "${text}" 1 -1 text)  # the line end before the heading
    string(FIND "${text}" "\n" heading)
    if(heading EQUAL -1)  # the heading alone, last in the file
        set(${out} "" PARENT_SCOPE)
        return()
    endif()
    string(SUBSTRING "${text}" ${heading} -1 text)
    string(FIND "${text}" "\n## " next)
    if(NOT next EQUAL -1)
        string(SUBSTRING "${text}" 0 ${next} text)
    endif()
    string(STRIP "${text}" text)
    set(${out} "${text}" PARENT_SCOPE)
endfunction()

# The text as adjacent raw literals of AMPIFY_NOTES_PIECE_BYTES at most, each cut after a line end.
function(ampify_notes_literals out text)
    set(pieces "")
    while(NOT text STREQUAL "")
        string(LENGTH "${text}" bytes)
        set(cut ${bytes})
        if(bytes GREATER AMPIFY_NOTES_PIECE_BYTES)
            string(SUBSTRING "${text}" 0 ${AMPIFY_NOTES_PIECE_BYTES} head)
            string(FIND "${head}" "\n" cut REVERSE)
            if(cut EQUAL -1)
                message(FATAL_ERROR "release notes: a line of CHANGELOG.md is over ${AMPIFY_NOTES_PIECE_BYTES} bytes")
            endif()
            math(EXPR cut "${cut} + 1")
        endif()
        string(SUBSTRING "${text}" 0 ${cut} piece)
        string(SUBSTRING "${text}" ${cut} -1 text)
        string(APPEND pieces "    R\"md(${piece})md\"\n")
    endwhile()
    if(pieces STREQUAL "")
        set(pieces "    \"\"\n")
    endif()
    set(${out} "${pieces}" PARENT_SCOPE)
endfunction()

ampify_release_section(ampify_notes "${PROJECT_VERSION}")
string(FIND "${ampify_notes}" ")md\"" ampify_notes_closing)
if(NOT ampify_notes_closing EQUAL -1)
    message(FATAL_ERROR "release notes: CHANGELOG.md must not hold the text )md\" (it would end the C++ literal)")
endif()
ampify_notes_literals(ampify_notes_pieces "${ampify_notes}")
set(ampify_notes_header "// Written by cmake/release_notes.cmake from CHANGELOG.md: edit that file, not this one.\n")
string(APPEND ampify_notes_header "#pragma once\n\n#include <string_view>\n\nnamespace ampify {\n\n")
string(APPEND ampify_notes_header "// This release's section of CHANGELOG.md, without its heading; empty when it has none.\n")
string(APPEND ampify_notes_header "inline constexpr std::string_view kReleaseNotes =\n${ampify_notes_pieces};\n")

# The release's highlights (facts/whats_new.json, src/core/kit/release_screen.hpp), only while they are this release's.
set(AMPIFY_SCREEN "${CMAKE_CURRENT_SOURCE_DIR}/facts/whats_new.json")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${AMPIFY_SCREEN}")
file(READ "${AMPIFY_SCREEN}" ampify_screen)
string(REPLACE "\r" "" ampify_screen "${ampify_screen}")
string(JSON ampify_screen_version GET "${ampify_screen}" version)
if(NOT ampify_screen_version STREQUAL PROJECT_VERSION)
    set(ampify_screen "")
endif()
ampify_notes_literals(ampify_screen_pieces "${ampify_screen}")
string(APPEND ampify_notes_header "\n// facts/whats_new.json; empty when it is about another release.\n")
string(APPEND ampify_notes_header "inline constexpr std::string_view kReleaseScreen =\n${ampify_screen_pieces};\n")
string(APPEND ampify_notes_header "\n}  // namespace ampify\n")

# Rewritten only when its text changes, so a configure run rebuilds nothing by itself.
set(ampify_notes_path "${AMPIFY_FACTS_INCLUDE}/release_notes.hpp")
set(ampify_notes_old "")
if(EXISTS "${ampify_notes_path}")
    file(READ "${ampify_notes_path}" ampify_notes_old)
endif()
if(NOT ampify_notes_old STREQUAL ampify_notes_header)
    file(WRITE "${ampify_notes_path}" "${ampify_notes_header}")
endif()
