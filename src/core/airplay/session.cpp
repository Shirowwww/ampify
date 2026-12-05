#include "session.hpp"

#include <algorithm>

#include "plist.hpp"

namespace ampify::airplay {

namespace {

constexpr double kFeedbackSeconds = 2.0;  // pyatv's FEEDBACK_INTERVAL, what iOS uses
constexpr double kSetupSeconds = 15.0;
constexpr int kMaxUnansweredFeedback = 3;
constexpr int kHttpOk = 200;
constexpr int kNeedsPairing = 470;
constexpr int64_t kDataStreamType = 130;
constexpr char kClientTypeUuid[] = "1910A70F-DBC0-4242-AF95-115DB30604E1";
constexpr char kUserAgent[] = "AirPlay/550.10";
// The identity the SETUP announces, as pyatv's InfoSettings but with Ampify's own locally administered addresses.
constexpr char kModel[] = "iPhone10,6";
constexpr char kDeviceId[] = "FF:61:6D:70:66:79";
constexpr char kMacAddress[] = "02:61:6D:70:66:79";

uint64_t RandomNumber(const RandomSource& random, int bytes) {
    Bytes raw = random(static_cast<size_t>(bytes));
    uint64_t value = 0;
    for (char c : raw) value = (value << 8) | static_cast<uint8_t>(c);
    return value;
}

std::string UpperHex(uint64_t value) {
    static constexpr char kDigits[] = "0123456789ABCDEF";
    std::string out;
    do {
        out.insert(out.begin(), kDigits[value & 0x0F]);
        value >>= 4;
    } while (value != 0);
    return out;
}

std::string Lower(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
    return text;
}

}  // namespace

Session::Session(std::optional<Credentials> credentials, SessionIdentity identity, SessionHost& host)
    : m_identity(std::move(identity)), m_host(host) {
    const RandomSource& random = m_identity.random;
    if (credentials) {
        m_verify.emplace(*credentials, random);
    } else {
        m_setup.emplace(true, random);
    }
    m_pairingId = Lower(NewUuid(random));
    m_sessionId = static_cast<uint32_t>(RandomNumber(random, 4));
    m_dacpId = UpperHex(RandomNumber(random, 8));
    m_activeRemote = static_cast<uint32_t>(RandomNumber(random, 4));
    m_seed = RandomNumber(random, 8) >> 1;  // pyatv's seed is any 64-bit number; a plist integer holds 63 bits here
    m_sendSeqno = 0x100000000ULL + RandomNumber(random, 4);
}

void Session::Start() {
    PairingRequest first = m_setup ? m_setup->Begin() : m_verify->Begin();
    m_host.Send(Channel::Control, FormatPairingRequest(first, m_setup ? m_setup->hkp() : 3));
}

void Session::Fail(std::string error) {
    if (m_stage == Stage::Failed) return;
    m_stage = Stage::Failed;
    m_error = std::move(error);
}

void Session::Received(Channel channel, std::string_view bytes) {
    if (m_stage == Stage::Failed) return;
    std::optional<HapCipher>& cipher = channel == Channel::Control ? m_control : channel == Channel::Events ? m_events : m_data;
    Bytes& buffer = channel == Channel::Control ? m_controlIn : channel == Channel::Events ? m_eventsIn : m_dataIn;
    if (cipher) {
        std::optional<Bytes> plain = cipher->Decrypt(bytes);
        if (!plain) return Fail("the device's encryption did not match");
        buffer += *plain;
    } else {
        buffer.append(bytes);
    }
    bool broken = false;
    while (m_stage != Stage::Failed) {
        if (channel == Channel::Data) {
            std::optional<DataFrame> frame = TakeDataFrame(buffer, &broken);
            if (!frame) break;
            OnData(*frame);
            continue;
        }
        std::optional<HttpMessage> message = TakeMessage(buffer, &broken);
        if (!message) break;
        if (channel == Channel::Control) OnControl(*message);
        else OnEvents(*message);
    }
    if (broken) Fail("the device sent a broken message");
}

void Session::OnControl(const HttpMessage& message) {
    if (m_stage == Stage::Pairing) return OnPairing(message);
    if (m_stage == Stage::Ready && m_pendingFeedback > 0) {
        --m_pendingFeedback;  // pyatv ignores what the feedback answers, as long as it answers
        return;
    }
    OnSetup(message);
}

void Session::OnPairing(const HttpMessage& message) {
    std::optional<PairingRequest> next = m_setup ? m_setup->Answer(message) : m_verify->Answer(message);
    if (next) return m_host.Send(Channel::Control, FormatPairingRequest(*next, m_setup ? m_setup->hkp() : 3));
    bool done = m_setup ? m_setup->step() == PairSetup::Step::Done : m_verify->step() == PairVerify::Step::Done;
    if (!done) return Fail(m_setup ? m_setup->error() : m_verify->error());
    m_secret = m_setup ? m_setup->secret() : m_verify->secret();
    ChannelKeys keys = DeriveKeys(m_secret, "Control-Salt", "Control-Write-Encryption-Key", "Control-Read-Encryption-Key");
    m_control.emplace(keys.output, keys.input);
    m_stage = Stage::SetupEvents;
    Plist info = Plist::Dict({{"isRemoteControlOnly", Plist::Bool(true)},
                              {"osName", Plist::String("iPhone OS")},
                              {"sourceVersion", Plist::String("550.10")},
                              {"timingProtocol", Plist::String("None")},
                              {"model", Plist::String(kModel)},
                              {"deviceID", Plist::String(kDeviceId)},
                              {"osVersion", Plist::String("14.7.1")},
                              {"osBuildVersion", Plist::String("18G82")},
                              {"macAddress", Plist::String(kMacAddress)},
                              {"sessionUUID", Plist::String(NewUuid(m_identity.random))},
                              {"name", Plist::String(m_identity.name)}});
    SendRtsp("SETUP", "rtsp://" + m_identity.localIp + "/" + std::to_string(m_sessionId), EncodePlist(info));
}

void Session::OnSetup(const HttpMessage& message) {
    if (message.Status() == kNeedsPairing) return Fail("the device asks to be paired first");
    if (message.Status() != kHttpOk) return Fail("the device answered " + std::to_string(message.Status()));
    std::optional<Plist> body = message.body.empty() ? std::nullopt : DecodePlist(message.body);
    if (m_stage == Stage::SetupEvents) {
        const Plist* port = body ? body->Find("eventPort") : nullptr;
        if (!port || port->type != Plist::Type::Integer || port->integer <= 0 || port->integer > 65535) {
            return Fail("the device gave no event port");
        }
        m_stage = Stage::OpeningEvents;
        return m_host.Open(Channel::Events, static_cast<uint16_t>(port->integer));
    }
    if (m_stage == Stage::Record) return SendSetupData();
    if (m_stage == Stage::SetupData) {
        const Plist* streams = body ? body->Find("streams") : nullptr;
        const Plist* port = streams && !streams->items.empty() ? streams->items[0].Find("dataPort") : nullptr;
        if (!port || port->type != Plist::Type::Integer || port->integer <= 0 || port->integer > 65535) {
            return Fail("the device gave no data port");
        }
        m_stage = Stage::OpeningData;
        return m_host.Open(Channel::Data, static_cast<uint16_t>(port->integer));
    }
}

void Session::SendSetupData() {
    m_stage = Stage::SetupData;
    Plist stream = Plist::Dict({{"controlType", Plist::Int(2)},
                                {"channelID", Plist::String(NewUuid(m_identity.random))},
                                {"seed", Plist::Int(static_cast<int64_t>(m_seed))},
                                {"clientUUID", Plist::String(NewUuid(m_identity.random))},
                                {"type", Plist::Int(kDataStreamType)},
                                {"wantsDedicatedSocket", Plist::Bool(true)},
                                {"clientTypeUUID", Plist::String(kClientTypeUuid)}});
    SendRtsp("SETUP", "rtsp://" + m_identity.localIp + "/" + std::to_string(m_sessionId),
             EncodePlist(Plist::Dict({{"streams", Plist::Array({stream})}})));
}

void Session::Opened(Channel channel) {
    if (channel == Channel::Events && m_stage == Stage::OpeningEvents) {
        // Read and write swapped: the event connection belongs to the device (pyatv's note in ap2_session.py).
        ChannelKeys keys = DeriveKeys(m_secret, "Events-Salt", "Events-Read-Encryption-Key", "Events-Write-Encryption-Key");
        m_events.emplace(keys.output, keys.input);
        m_stage = Stage::Record;
        SendRtsp("RECORD", "rtsp://" + m_identity.localIp + "/" + std::to_string(m_sessionId), {});
    } else if (channel == Channel::Data && m_stage == Stage::OpeningData) {
        ChannelKeys keys = DeriveKeys(m_secret, "DataStream-Salt" + std::to_string(m_seed),
                                      "DataStream-Output-Encryption-Key", "DataStream-Input-Encryption-Key");
        m_data.emplace(keys.output, keys.input);
        m_stage = Stage::DeviceInfo;
        m_deviceInfoId = NewUuid(m_identity.random);
        SendMessage(mrp::DeviceInfo(m_identity.name, m_pairingId, m_deviceInfoId, NewUuid(m_identity.random)));
    }
}

void Session::OnEvents(const HttpMessage& message) {
    if (!m_events) return;
    std::string protocol = message.firstLine.substr(message.firstLine.rfind(' ') + 1);
    Headers headers{{"Content-Length", "0"}, {"Audio-Latency", "0"}};
    if (std::string server = message.Header("Server"); !server.empty()) headers.emplace_back("Server", server);
    if (std::string cseq = message.Header("CSeq"); !cseq.empty()) headers.emplace_back("CSeq", cseq);
    m_host.Send(Channel::Events, m_events->Encrypt(FormatResponse(protocol, kHttpOk, "OK", headers)));
}

void Session::OnData(const DataFrame& frame) {
    if (!m_data) return;
    if (frame.type == "sync") m_host.Send(Channel::Data, m_data->Encrypt(EncodeDataFrame({"rply", "", frame.seqno, {}})));
    if (frame.payload.empty()) return;
    for (const Bytes& message : UnwrapMessages(frame.payload)) {
        std::string identifier;
        unsigned change = m_state.Handle(message, &identifier);
        if (change & (MrpState::kNowPlaying | MrpState::kVolume)) m_changed = true;
        if (m_stage != Stage::DeviceInfo || identifier != m_deviceInfoId) continue;
        // pyatv's MrpProtocol.start: the first message must be DEVICE_INFO, then these three.
        SendMessage(mrp::SetConnectionState(NewUuid(m_identity.random)));
        SendMessage(mrp::ClientUpdatesConfig(NewUuid(m_identity.random), NewUuid(m_identity.random)));
        SendMessage(mrp::GetKeyboardSession(NewUuid(m_identity.random), NewUuid(m_identity.random)));
        m_stage = Stage::Ready;
        m_changed = true;
    }
}

void Session::SendRtsp(std::string_view method, std::string_view uri, const Bytes& body) {
    Headers headers{{"CSeq", std::to_string(m_cseq++)},
                    {"DACP-ID", m_dacpId},
                    {"Active-Remote", std::to_string(m_activeRemote)},
                    {"Client-Instance", m_dacpId}};
    if (!body.empty()) headers.emplace_back("Content-Type", "application/x-apple-binary-plist");
    SendControl(FormatRequest(method, uri, "RTSP/1.0", kUserAgent, headers, body));
}

void Session::SendControl(const Bytes& plain) { m_host.Send(Channel::Control, m_control->Encrypt(plain)); }

// pyatv sends every message with the same sequence number (DataStreamChannel.send_protobuf); so do we.
void Session::SendMessage(const Bytes& message) {
    DataFrame frame{"sync", "comm", m_sendSeqno, WrapMessage(message)};
    m_host.Send(Channel::Data, m_data->Encrypt(EncodeDataFrame(frame)));
}

void Session::Tick(double nowSeconds) {
    if (m_stage == Stage::Failed) return;
    if (m_stage != Stage::Ready) {
        if (m_setupDeadline == 0) m_setupDeadline = nowSeconds + kSetupSeconds;
        if (nowSeconds >= m_setupDeadline) Fail("the device did not finish the setup in time");
        return;
    }
    if (nowSeconds < m_nextFeedback) return;
    if (m_pendingFeedback >= kMaxUnansweredFeedback) return Fail("the device stopped answering");
    SendRtsp("POST", "/feedback", {});
    ++m_pendingFeedback;
    m_nextFeedback = nowSeconds + kFeedbackSeconds;
}

bool Session::Command(mrp::Command command) {
    if (!ready()) return false;
    SendMessage(mrp::SendCommand(command, NewUuid(m_identity.random), NewUuid(m_identity.random)));
    return true;
}

bool Session::SetVolume(double zeroToOne) {
    if (!ready() || m_state.deviceUid().empty()) return false;
    float volume = static_cast<float>(std::clamp(zeroToOne, 0.0, 1.0));
    SendMessage(mrp::SetVolume(m_state.deviceUid(), volume, NewUuid(m_identity.random)));
    return true;
}

bool Session::TakeChanged() {
    bool changed = m_changed;
    m_changed = false;
    return changed;
}

void Pairer::Start() { Send(m_setup.Begin()); }

void Pairer::Received(std::string_view bytes) {
    m_in.append(bytes);
    bool broken = false;
    while (std::optional<HttpMessage> message = TakeMessage(m_in, &broken)) Send(m_setup.Answer(*message));
    if (broken) m_error = "the device sent a broken message";
}

bool Pairer::SubmitPin(std::string_view pin) {
    std::optional<PairingRequest> request = m_setup.SubmitPin(pin);
    if (!request) return false;
    Send(request);
    return true;
}

void Pairer::Send(const std::optional<PairingRequest>& request) {
    if (request) m_host.Send(Channel::Control, FormatPairingRequest(*request, m_setup.hkp()));
}

}  // namespace ampify::airplay
