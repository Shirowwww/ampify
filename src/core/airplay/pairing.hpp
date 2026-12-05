#pragma once

// AirPlay 2 pairing over HTTP on the control connection, as pyatv does it (protocols/airplay/auth/hap.py,
// hap_transient.py, auth/hap_srp.py):
// - transient pair-setup (X-Apple-HKP: 4, PIN 3939, M1 to M4, no keys kept): HomePods; the SRP key K is the secret.
// - pair-setup with the PIN the Apple TV shows (X-Apple-HKP: 3, M1 to M6): gives long-term credentials.
// - pair-verify with those credentials (M1 to M4): the X25519 shared secret is the secret.
// Each step is a request to send; the caller sends it, then hands the response to Answer().

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>

#include "crypto.hpp"
#include "rtsp.hpp"

namespace ampify::airplay {

// pyatv's HapCredentials, stored as its text "ltpk:ltsk:atv_id:client_id" (hexadecimal), so pyatv's can be used too.
struct Credentials {
    Bytes ltpk;      // the device's Ed25519 public key
    Bytes ltsk;      // our Ed25519 seed
    Bytes atvId;     // the device's pairing identifier
    Bytes clientId;  // ours

    std::string ToText() const;
    static std::optional<Credentials> FromText(std::string_view text);
};

struct PairingRequest {
    std::string path;  // "/pair-pin-start", "/pair-setup" or "/pair-verify"
    Bytes body;
};

// The bytes of a pairing request with pyatv's headers. `hkp` is 3 (with a PIN) or 4 (transient).
Bytes FormatPairingRequest(const PairingRequest& request, int hkp);

// Keys of one connection, derived from the pairing's secret: HKDF-SHA512(secret, salt, info).
struct ChannelKeys {
    Bytes output;
    Bytes input;
};
ChannelKeys DeriveKeys(std::string_view secret, std::string_view salt, std::string_view outputInfo,
                       std::string_view inputInfo);

class PairSetup {
public:
    enum class Step { Started, WaitingForPin, Done, Failed };

    PairSetup(bool transient, RandomSource random);

    int hkp() const { return m_transient ? 4 : 3; }
    PairingRequest Begin();
    // The next request, or nothing when the setup waits for the PIN, is done or failed (see step() and error()).
    std::optional<PairingRequest> Answer(const HttpMessage& response);
    std::optional<PairingRequest> SubmitPin(std::string_view pin);

    Step step() const { return m_step; }
    const std::string& error() const { return m_error; }
    const Bytes& secret() const { return m_sessionKey; }       // transient: what the channel keys derive from
    const Credentials& credentials() const { return m_credentials; }  // PIN setup, once Done

private:
    std::optional<PairingRequest> Fail(std::string error);
    std::optional<PairingRequest> ProofRequest(std::string_view pin);
    PairingRequest ExchangeRequest();
    std::optional<PairingRequest> ReadExchange(std::string_view sealed);

    bool m_transient;
    RandomSource m_random;
    int m_stage = 0;  // the M number of the last request sent (0: pair-pin-start)
    Step m_step = Step::Started;
    std::string m_error;
    Bytes m_salt;
    Bytes m_serverPublic;
    Bytes m_sessionKey;
    Bytes m_seed;       // our Ed25519 seed
    Bytes m_pairingId;  // our identifier, a UUID as text
    Credentials m_credentials;
};

class PairVerify {
public:
    enum class Step { Started, Done, Failed };

    PairVerify(Credentials credentials, RandomSource random);

    PairingRequest Begin();
    std::optional<PairingRequest> Answer(const HttpMessage& response);

    Step step() const { return m_step; }
    const std::string& error() const { return m_error; }
    const Bytes& secret() const { return m_shared; }

private:
    std::optional<PairingRequest> Fail(std::string error);
    std::optional<PairingRequest> Prove(const std::map<uint8_t, Bytes>& items);

    Credentials m_credentials;
    Bytes m_secret;
    Bytes m_public;
    Bytes m_shared;
    int m_stage = 1;
    Step m_step = Step::Started;
    std::string m_error;
};

}  // namespace ampify::airplay
