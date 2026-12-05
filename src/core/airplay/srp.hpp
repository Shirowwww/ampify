#pragma once

// The client side of SRP-6a as HAP pair-setup uses it: the 3072-bit group of RFC 5054 (g = 5), SHA-512, user
// "Pair-Setup" and the PIN as password. The hashing follows srptools 1.0.1, which pyatv uses against Apple devices:
// k = H(N | PAD(g)), u = H(PAD(A) | PAD(B)), x = H(s | H(I ":" P)), K = H(S), M1 = H(H(N) ^ H(g), H(I), s, A, B, K),
// M2 = H(A, M1, K), numbers without leading zero bytes unless padded.

#include <optional>
#include <string_view>

#include "crypto.hpp"

namespace ampify::airplay {

struct SrpProof {
    Bytes publicKey;    // A, sent in M3
    Bytes proof;        // M1, sent in M3
    Bytes sessionKey;   // K, 64 bytes: the secret the keys derive from
    Bytes serverProof;  // M2, what the device should answer in M4
};

// `secret` is the client's random a (32 bytes); `salt` and `serverPublic` (B) come from M2. Nothing when B is not a
// valid public key (zero, or not below N).
std::optional<SrpProof> SrpClient(std::string_view secret, std::string_view user, std::string_view pin,
                                  std::string_view salt, std::string_view serverPublic);

}  // namespace ampify::airplay
