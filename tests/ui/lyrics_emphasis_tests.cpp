// apple.lyricsEmphasis (src/core/ui/lyrics_emphasis.*, issue #16): which lines keep Apple's glow on words sung long.

#include <string>

#include "../../src/core/ui/lyrics_emphasis.hpp"
#include "../test.hpp"

using ampify::KeepsEmphasis;
using ampify::LyricsEmphasis;

TEST_CASE(LyricsEmphasis_ReadsItsThreeValues) {
    CHECK(ampify::ParseLyricsEmphasis("auto") == LyricsEmphasis::Auto);
    CHECK(ampify::ParseLyricsEmphasis("always") == LyricsEmphasis::Always);
    CHECK(ampify::ParseLyricsEmphasis("never") == LyricsEmphasis::Never);
    CHECK(!ampify::ParseLyricsEmphasis("off"));
    CHECK(!ampify::ParseLyricsEmphasis(""));
}

TEST_CASE(LyricsEmphasis_AutoLeavesChineseAndJapaneseLinesWithoutIt) {
    CHECK(KeepsEmphasis(LyricsEmphasis::Auto, u"Never gonna give you up"));
    CHECK(KeepsEmphasis(LyricsEmphasis::Auto, u"Ça plane pour moi"));
    CHECK(KeepsEmphasis(LyricsEmphasis::Auto, u"사랑해 너를"));            // Korean is written in spaced words
    CHECK(!KeepsEmphasis(LyricsEmphasis::Auto, u"我爱你"));                // Chinese
    CHECK(!KeepsEmphasis(LyricsEmphasis::Auto, u"夜に駆ける"));            // kanji and hiragana
    CHECK(!KeepsEmphasis(LyricsEmphasis::Auto, u"カタカナ"));              // katakana alone
    CHECK(!KeepsEmphasis(LyricsEmphasis::Auto, u"I love you 永远"));       // one Han word is enough
    CHECK(!KeepsEmphasis(LyricsEmphasis::Auto, u"\U00020000"));           // an ideograph beyond the BMP
    CHECK(KeepsEmphasis(LyricsEmphasis::Auto, u"「 」"));                  // CJK punctuation alone is no text
}

TEST_CASE(LyricsEmphasis_AlwaysAndNeverIgnoreTheText) {
    CHECK(KeepsEmphasis(LyricsEmphasis::Always, u"我爱你"));
    CHECK(!KeepsEmphasis(LyricsEmphasis::Never, u"Never gonna give you up"));
}
