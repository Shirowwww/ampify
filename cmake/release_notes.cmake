# Reads the newest sections of CHANGELOG.md, from "## <version>" down, and writes release_notes.hpp into the facts folder,
# so the kernel shows what changed after an update without a file on disk, the releases a person skipped included. A
# release with no section yet gives an empty text: the kernel then shows no panel.

set(AMPIFY_CHANGELOG "${CMAKE_CURRENT_SOURCE_DIR}/CHANGELOG.md")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${AMPIFY_CHANGELOG}")

# MSVC refuses a single string literal over 16380 bytes (C2026): the text goes in pieces cut at line ends, which the
# compiler joins.
set(AMPIFY_NOTES_PIECE_BYTES 8000)

# About twenty releases. Older ones stay out, whole: the kernel carries this text.
set(AMPIFY_NOTES_MOST_BYTES 30000)

function(ampify_newest_sections out version)
    file(READ "${AMPIFY_CHANGELOG}" text)
    # The same bytes from a checkout with CRLF line ends as from one with LF.
    string(REPLACE "\r" "" text "\n${text}")
    string(FIND "${text}" "\n## ${version} " start)
    set(kept "")
    if(NOT start EQUAL -1)
        math(EXPR start "${start} + 1")
        string(SUBSTRING "${text}" ${start} -1 text)
        while(NOT text STREQUAL "")
            string(FIND "${text}" "\n## " end)
            if(end EQUAL -1)
                set(section "${text}")
                set(text "")
            else()
                math(EXPR end "${end} + 1")
                string(SUBSTRING "${text}" 0 ${end} section)
                string(SUBSTRING "${text}" ${end} -1 text)
            endif()
            string(LENGTH "${kept}${section}" bytes)
            if(bytes GREATER AMPIFY_NOTES_MOST_BYTES AND NOT kept STREQUAL "")
                break()
            endif()
            string(APPEND kept "${section}")
        endwhile()
        string(STRIP "${kept}" kept)
    endif()
    set(${out} "${kept}" PARENT_SCOPE)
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

ampify_newest_sections(ampify_notes "${PROJECT_VERSION}")
string(FIND "${ampify_notes}" ")md\"" ampify_notes_closing)
if(NOT ampify_notes_closing EQUAL -1)
    message(FATAL_ERROR "release notes: CHANGELOG.md must not hold the text )md\" (it would end the C++ literal)")
endif()
ampify_notes_literals(ampify_notes_pieces "${ampify_notes}")
set(ampify_notes_header "// Written by cmake/release_notes.cmake from CHANGELOG.md: edit that file, not this one.\n")
string(APPEND ampify_notes_header "#pragma once\n\n#include <string_view>\n\nnamespace ampify {\n\n")
string(APPEND ampify_notes_header "// The newest sections of CHANGELOG.md, this release's first; empty when it has none.\n")
string(APPEND ampify_notes_header "inline constexpr std::string_view kReleaseNotes =\n${ampify_notes_pieces};\n")

# The highlights of this release and of those before it, for the people who skipped them (facts/whats_new.json,
# src/core/kit/release_screen.hpp).
set(AMPIFY_SCREEN "${CMAKE_CURRENT_SOURCE_DIR}/facts/whats_new.json")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${AMPIFY_SCREEN}")
file(READ "${AMPIFY_SCREEN}" ampify_screen)
string(REPLACE "\r" "" ampify_screen "${ampify_screen}")
ampify_notes_literals(ampify_screen_pieces "${ampify_screen}")
string(APPEND ampify_notes_header "\n// facts/whats_new.json.\n")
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
