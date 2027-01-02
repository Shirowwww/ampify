#include "../../src/core/player/quality_line.hpp"
#include "../test.hpp"

using ampify::QualityLineWithBits;

TEST_CASE(QualityLine_TakesApplesOwnFormWithTheBits) {
    CHECK(QualityLineWithBits("44.1 kHz ALAC", "%1$S kHz ALAC", "%2$S-bit %1$S kHz ALAC", 24) == "24-bit 44.1 kHz ALAC");
    // French: no-break spaces, the bits before the rate
    CHECK(QualityLineWithBits("ALAC 44,1\xC2\xA0kHz", "ALAC %1$S\xC2\xA0kHz", "ALAC %2$S\xC2\xA0""bits/%1$S\xC2\xA0kHz", 16) ==
          "ALAC 16\xC2\xA0""bits/44,1\xC2\xA0kHz");
    // Slovenian and Greek: the bits after the rate
    CHECK(QualityLineWithBits("192 kHz ALAC", "%1$S kHz ALAC", "%1$S kHz (%2$S-bitni ALAC)", 24) == "192 kHz (24-bitni ALAC)");
    CHECK(QualityLineWithBits("96 kHz ALAC", "%1$S kHz ALAC", "ALAC %1$S kHz %2$S bit", 24) == "ALAC 96 kHz 24 bit");
}

TEST_CASE(QualityLine_LeavesAnyOtherLineAlone) {
    const char* shortForm = "%1$S kHz ALAC";
    const char* longForm = "%2$S-bit %1$S kHz ALAC";
    CHECK(!QualityLineWithBits("44.1 kHz ALAC", shortForm, longForm, 0));           // bits not known
    CHECK(!QualityLineWithBits("24-bit 192 kHz ALAC", shortForm, longForm, 24));    // Apple says them
    CHECK(!QualityLineWithBits("Lossless", shortForm, longForm, 24));
    CHECK(!QualityLineWithBits(" kHz ALAC", shortForm, longForm, 24));              // no rate
    CHECK(!QualityLineWithBits("", shortForm, longForm, 24));
    CHECK(!QualityLineWithBits("44.1 kHz ALAC", "", "", 24));                        // Apple's forms not found
    CHECK(!QualityLineWithBits("44.1 kHz ALAC", shortForm, "%1$S kHz ALAC", 24));   // a form without the bits
}
