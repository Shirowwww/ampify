// A word of Apple's lyrics kept on one row (src/core/ui/lyrics_words.*).

#include <string>
#include <vector>

#include "../../src/core/ui/lyrics_words.hpp"
#include "../test.hpp"

using Words = std::vector<std::u16string>;

TEST_CASE(LyricsWords_AHyphenOrASpaceInsideAWordNoLongerBreaks) {
    CHECK(ampify::UnbreakableWord(u"semi-dark,") == u"semi\u2011dark,");
    CHECK(ampify::UnbreakableWord(u"a bit") == u"a\u00A0bit");
    CHECK(ampify::UnbreakableWord(u"-dark") == u"\u2011dark");
    CHECK(ampify::UnbreakableWord(u"semi-") == u"semi-");  // the next word may go down a row
    CHECK(ampify::UnbreakableWord(u"plain") == u"plain");
    const std::u16string tooLong = u"one-two-three-four-five";
    CHECK(ampify::UnbreakableWord(tooLong) == tooLong);
}

TEST_CASE(LyricsWords_TheLineAndItsWordsChangeTogether) {
    const Words words{u"Down", u"the", u"semi-dark,", u"a bit", u"slow"};
    const auto whole = ampify::KeepWordsWhole(u"Down the semi-dark, a bit slow", words);
    CHECK(whole.has_value());
    CHECK(whole->line == u"Down the semi\u2011dark, a\u00A0bit slow");
    CHECK((whole->words == Words{u"Down", u"the", u"semi\u2011dark,", u"a\u00A0bit", u"slow"}));
    CHECK(!ampify::KeepWordsWhole(whole->line, whole->words).has_value());  // done once
}

TEST_CASE(LyricsWords_AWordMissingFromTheLineKeepsItsText) {
    CHECK(!ampify::KeepWordsWhole(u"Down the road", Words{u"semi-dark"}).has_value());
    CHECK(!ampify::KeepWordsWhole(u"", Words{u"semi-dark"}).has_value());
    CHECK(!ampify::KeepWordsWhole(u"na-na na-na", Words{}).has_value());
    const auto twice = ampify::KeepWordsWhole(u"na-na na-na", Words{u"na-na", u"na-na"});
    CHECK(twice && twice->line == u"na\u2011na na\u2011na");  // each word at its own place
}

TEST_CASE(LyricsWords_BackgroundWordsChangeOnTheirOwnAndOnlyOnce) {
    const Words words{u"uh-huh", u"yeah", u"oh no"};
    const Words whole = ampify::UnbreakableWords(words);
    CHECK((whole == Words{u"uh\u2011huh", u"yeah", u"oh\u00A0no"}));
    CHECK(ampify::UnbreakableWords(whole) == whole);
    CHECK(ampify::UnbreakableWords(Words{}).empty());
}
