#include "pairing.hpp"

#include <algorithm>
#include <cctype>

#include "hap.hpp"
#include "mrp.hpp"
#include "srp.hpp"

namespace ampify::airplay {

namespace {

constexpr std::string_view kUser = "Pair-Setup";
constexpr std::string_view kTransientPin = "3939";
constexpr int kHttpOk = 200;
constexpr int kNeedsPairing = 470;
constexpr uint8_t kAuthenticationError = 0x02;

std::string Hex(std::string_view bytes) {
    static constexpr char kDigits[] = "0123456789abcdef";
    std::string out;
    for (char c : bytes) {
        out.push_back(kDigits[static_cast<uint8_t>(c) >> 4]);
        out.push_back(kDigits[static_cast<uint8_t>(c) & 0x0F]);
    }
    return out;
}

std::optional<Bytes> Unhex(std::string_view hex) {
    if (hex.size() % 2 != 0) return std::nullopt;
    auto digit = [](char c) {
        if (c >= '0' && c <= '9') return c - '0';
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
    };
    Bytes out;
    for (size_t i = 0; i < hex.size(); i += 2) {
        int high = digit(hex[i]);
        int low = digit(hex[i + 1]);
        if (high < 0 || low < 0) return std::nullopt;
        out.push_back(static_cast<char>(high * 16 + low));
    }
    return out;
}

Bytes Byte(uint8_t value) { return Bytes(1, static_cast<char>(value)); }

// The TLV items of a 200 answer, or why the step failed.
std::optional<std::map<uint8_t, Bytes>> ReadAnswer(const HttpMessage& response, std::string* error) {
    if (response.Status() == kNeedsPairing) {
        *error = "the device asks to be paired first";
        return std::nullopt;
    }
    if (response.Status() != kHttpOk) {
        *error = "the device answered " + std::to_string(response.Status());
        return std::nullopt;
    }
    std::optional<std::map<uint8_t, Bytes>> items = DecodeTlv(response.body);
    if (!items) {
        *error = "the device sent a broken answer";
        return std::nullopt;
    }
    if (auto found = items->find(tlv::kError); found != items->end() && !found->second.empty()) {
        uint8_t code = static_cast<uint8_t>(found->second[0]);
        *error = code == kAuthenticationError ? "wrong PIN" : "the device refused the pairing (error " + std::to_string(code) + ")";
        return std::nullopt;
    }
    return items;
}

}  // namespace

std::string Credentials::ToText() const { return Hex(ltpk) + ":" + Hex(ltsk) + ":" + Hex(atvId) + ":" + Hex(clientId); }

std::optional<Credentials> Credentials::FromText(std::string_view text) {
    Bytes parts[4];
    for (int i = 0; i < 4; ++i) {
        size_t colon = text.find(':');
        if ((i < 3) == (colon == std::string_view::npos)) return std::nullopt;
        std::optional<Bytes> part = Unhex(text.substr(0, colon));
        if (!part || part->empty()) return std::nullopt;
        parts[i] = std::move(*part);
        text = i < 3 ? text.substr(colon + 1) : std::string_view{};
    }
    if (parts[0].size() != 32 || parts[1].size() != 32) return std::nullopt;
    return Credentials{parts[0], parts[1], parts[2], parts[3]};
}

Bytes FormatPairingRequest(const PairingRequest& request, int hkp) {
    Headers headers{{"User-Agent", "AirPlay/320.20"},
                    {"Connection", "keep-alive"},
                    {"X-Apple-HKP", std::to_string(hkp)},
                    {"Content-Type", "application/octet-stream"}};
    return FormatRequest("POST", request.path, "HTTP/1.1", "", headers, request.body);
}

ChannelKeys DeriveKeys(std::string_view secret, std::string_view salt, std::string_view outputInfo,
                       std::string_view inputInfo) {
    return {Hkdf(salt, outputInfo, secret), Hkdf(salt, inputInfo, secret)};
}

PairSetup::PairSetup(bool transient, RandomSource random) : m_transient(transient), m_random(std::move(random)) {}

PairingRequest PairSetup::Begin() {
    m_stage = 0;
    return {"/pair-pin-start", {}};
}

std::optional<PairingRequest> PairSetup::Fail(std::string error) {
    m_step = Step::Failed;
    m_error = std::move(error);
    return std::nullopt;
}

std::optional<PairingRequest> PairSetup::Answer(const HttpMessage& response) {
    if (m_step == Step::Done || m_step == Step::Failed) return std::nullopt;
    if (m_stage == 0) {
        if (response.Status() != kHttpOk) return Fail("the device did not start the pairing (" + std::to_string(response.Status()) + ")");
        m_stage = 1;
        TlvItems items{{tlv::kMethod, Byte(0)}, {tlv::kState, Byte(1)}};
        if (m_transient) items.emplace_back(tlv::kFlags, Byte(tlv::kTransientFlag));
        return PairingRequest{"/pair-setup", EncodeTlv(items)};
    }
    std::string error;
    std::optional<std::map<uint8_t, Bytes>> items = ReadAnswer(response, &error);
    if (!items) return Fail(error);
    if (m_stage == 1) {
        m_salt = (*items)[tlv::kSalt];
        m_serverPublic = (*items)[tlv::kPublicKey];
        if (m_salt.empty() || m_serverPublic.empty()) return Fail("the device sent no salt or key");
        if (m_transient) return ProofRequest(kTransientPin);
        m_step = Step::WaitingForPin;
        return std::nullopt;
    }
    if (m_stage == 3) {
        if (m_transient) {
            m_step = Step::Done;
            return std::nullopt;
        }
        return ExchangeRequest();
    }
    return ReadExchange((*items)[tlv::kEncryptedData]);
}

std::optional<PairingRequest> PairSetup::SubmitPin(std::string_view pin) {
    if (m_step != Step::WaitingForPin) return std::nullopt;
    m_step = Step::Started;
    return ProofRequest(pin);
}

std::optional<PairingRequest> PairSetup::ProofRequest(std::string_view pin) {
    std::optional<SrpProof> proof = SrpClient(m_random(32), kUser, pin, m_salt, m_serverPublic);
    if (!proof) return Fail("the device sent an invalid key");
    m_sessionKey = proof->sessionKey;
    m_stage = 3;
    return PairingRequest{"/pair-setup", EncodeTlv({{tlv::kState, Byte(3)}, {tlv::kPublicKey, proof->publicKey},
                                                   {tlv::kProof, proof->proof}})};
}

PairingRequest PairSetup::ExchangeRequest() {
    m_seed = m_random(32);
    m_pairingId = NewUuid(m_random);
    std::transform(m_pairingId.begin(), m_pairingId.end(), m_pairingId.begin(),
                   [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });
    Bytes publicKey = Ed25519Public(m_seed);
    Bytes signKey = Hkdf("Pair-Setup-Controller-Sign-Salt", "Pair-Setup-Controller-Sign-Info", m_sessionKey);
    Bytes signature = Ed25519Sign(m_seed, signKey + m_pairingId + publicKey);
    Bytes inner = EncodeTlv({{tlv::kIdentifier, m_pairingId}, {tlv::kPublicKey, publicKey}, {tlv::kSignature, signature}});
    Bytes key = Hkdf("Pair-Setup-Encrypt-Salt", "Pair-Setup-Encrypt-Info", m_sessionKey);
    m_stage = 5;
    return {"/pair-setup", EncodeTlv({{tlv::kState, Byte(5)}, {tlv::kEncryptedData, Seal(key, LabelNonce("PS-Msg05"), "", inner)}})};
}

// M6: the device's identifier and long-term key. pyatv does not check the device's signature here; neither do we.
std::optional<PairingRequest> PairSetup::ReadExchange(std::string_view sealed) {
    Bytes key = Hkdf("Pair-Setup-Encrypt-Salt", "Pair-Setup-Encrypt-Info", m_sessionKey);
    std::optional<Bytes> plain = Open(key, LabelNonce("PS-Msg06"), "", sealed);
    std::optional<std::map<uint8_t, Bytes>> items = plain ? DecodeTlv(*plain) : std::nullopt;
    if (!items) return Fail("the device's last pairing message could not be read");
    m_credentials = {(*items)[tlv::kPublicKey], m_seed, (*items)[tlv::kIdentifier], m_pairingId};
    if (m_credentials.ltpk.size() != 32 || m_credentials.atvId.empty()) return Fail("the device sent no long-term key");
    m_step = Step::Done;
    return std::nullopt;
}

PairVerify::PairVerify(Credentials credentials, RandomSource random)
    : m_credentials(std::move(credentials)), m_secret(random(32)), m_public(X25519Public(m_secret)) {}

PairingRequest PairVerify::Begin() {
    m_stage = 1;
    return {"/pair-verify", EncodeTlv({{tlv::kState, Byte(1)}, {tlv::kPublicKey, m_public}})};
}

std::optional<PairingRequest> PairVerify::Fail(std::string error) {
    m_step = Step::Failed;
    m_error = std::move(error);
    return std::nullopt;
}

std::optional<PairingRequest> PairVerify::Answer(const HttpMessage& response) {
    if (m_step != Step::Started) return std::nullopt;
    std::string error;
    std::optional<std::map<uint8_t, Bytes>> items = ReadAnswer(response, &error);
    if (!items) return Fail(error);
    if (m_stage == 1) return Prove(*items);
    m_step = Step::Done;
    return std::nullopt;
}

std::optional<PairingRequest> PairVerify::Prove(const std::map<uint8_t, Bytes>& items) {
    auto field = [&](uint8_t tag) { auto found = items.find(tag); return found == items.end() ? Bytes{} : found->second; };
    Bytes devicePublic = field(tlv::kPublicKey);
    m_shared = X25519Shared(m_secret, devicePublic);
    if (m_shared.empty()) return Fail("the device sent no session key");
    Bytes key = Hkdf("Pair-Verify-Encrypt-Salt", "Pair-Verify-Encrypt-Info", m_shared);
    std::optional<Bytes> plain = Open(key, LabelNonce("PV-Msg02"), "", field(tlv::kEncryptedData));
    std::optional<std::map<uint8_t, Bytes>> inner = plain ? DecodeTlv(*plain) : std::nullopt;
    if (!inner) return Fail("the device's verification could not be read");
    const Bytes& identifier = (*inner)[tlv::kIdentifier];
    if (identifier != m_credentials.atvId) return Fail("another device answered; pair again");
    if (!Ed25519Verify(m_credentials.ltpk, (*inner)[tlv::kSignature], devicePublic + identifier + m_public)) {
        return Fail("the device's signature is wrong; pair again");
    }
    Bytes signature = Ed25519Sign(m_credentials.ltsk, m_public + m_credentials.clientId + devicePublic);
    Bytes proof = EncodeTlv({{tlv::kIdentifier, m_credentials.clientId}, {tlv::kSignature, signature}});
    m_stage = 3;
    return PairingRequest{"/pair-verify", EncodeTlv({{tlv::kState, Byte(3)},
                                                    {tlv::kEncryptedData, Seal(key, LabelNonce("PV-Msg03"), "", proof)}})};
}

}  // namespace ampify::airplay
