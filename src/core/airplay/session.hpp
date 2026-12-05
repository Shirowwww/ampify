#pragma once

// A remote-control session with an AirPlay 2 device, pyatv's "MRP over AirPlay" (protocols/airplay/ap2_session.py,
// mrp_connection.py, mrp/protocol.py): pairing on the control connection, then encrypted RTSP SETUP of the event
// channel, RECORD, SETUP of a data stream (type 130), and MRP messages on that stream. Driven by bytes in and out:
// the host owns the three TCP connections and the clock.

#include <optional>
#include <string>
#include <string_view>

#include "hap.hpp"
#include "mrp.hpp"
#include "pairing.hpp"
#include "rtsp.hpp"

namespace ampify::airplay {

enum class Channel { Control, Events, Data };

class SessionHost {
public:
    virtual ~SessionHost() = default;
    virtual void Send(Channel channel, const Bytes& bytes) = 0;
    // Connect to the device's `port` for `channel`, then call Session::Opened (or Fail on an error).
    virtual void Open(Channel channel, uint16_t port) = 0;
};

struct SessionIdentity {
    std::string name = "Ampify";  // shown by the device as the remote's name
    std::string localIp;          // of the control connection, in the RTSP URI
    RandomSource random;
};

// Also drives the PIN pair-setup of an Apple TV on its own control connection: Pairer below.
class Session {
public:
    // Without credentials: transient pairing (HomePod). With them: pair-verify (Apple TV).
    Session(std::optional<Credentials> credentials, SessionIdentity identity, SessionHost& host);

    void Start();
    void Received(Channel channel, std::string_view bytes);
    void Opened(Channel channel);
    // Every few hundred ms: sends POST /feedback every 2 s once set up, as pyatv's keep-alive does.
    void Tick(double nowSeconds);
    void Fail(std::string error);

    bool Command(mrp::Command command);
    bool SetVolume(double zeroToOne);

    bool ready() const { return m_stage == Stage::Ready; }
    bool failed() const { return m_stage == Stage::Failed; }
    const std::string& error() const { return m_error; }
    const NowPlaying& nowPlaying() const { return m_state.now(); }
    // True once after the now-playing state or the volume changed.
    bool TakeChanged();

private:
    enum class Stage { Pairing, SetupEvents, OpeningEvents, Record, SetupData, OpeningData, DeviceInfo, Ready, Failed };

    void OnControl(const HttpMessage& message);
    void OnPairing(const HttpMessage& message);
    void OnSetup(const HttpMessage& message);
    void OnEvents(const HttpMessage& message);
    void OnData(const DataFrame& frame);
    void SendRtsp(std::string_view method, std::string_view uri, const Bytes& body);
    void SendMessage(const Bytes& message);
    void SendSetupData();
    void SendControl(const Bytes& plain);

    std::optional<PairSetup> m_setup;
    std::optional<PairVerify> m_verify;
    SessionIdentity m_identity;
    SessionHost& m_host;
    Stage m_stage = Stage::Pairing;
    std::string m_error;
    Bytes m_secret;
    std::string m_pairingId;
    std::optional<HapCipher> m_control, m_events, m_data;
    Bytes m_controlIn, m_eventsIn, m_dataIn;
    int m_cseq = 0;
    int m_pendingFeedback = 0;
    uint32_t m_sessionId = 0;
    std::string m_dacpId;
    uint32_t m_activeRemote = 0;
    uint64_t m_seed = 0;
    uint64_t m_sendSeqno = 0;
    std::string m_deviceInfoId;
    double m_nextFeedback = 0;
    double m_setupDeadline = 0;
    MrpState m_state;
    bool m_changed = false;
};

// The PIN pair-setup of an Apple TV: Start() makes the TV show a PIN, SubmitPin() finishes, credentials() keeps.
class Pairer {
public:
    Pairer(RandomSource random, SessionHost& host) : m_setup(false, std::move(random)), m_host(host) {}

    void Start();
    void Received(std::string_view bytes);
    bool SubmitPin(std::string_view pin);

    bool waitingForPin() const { return m_setup.step() == PairSetup::Step::WaitingForPin; }
    bool done() const { return m_setup.step() == PairSetup::Step::Done; }
    bool failed() const { return m_setup.step() == PairSetup::Step::Failed || !m_error.empty(); }
    std::string error() const { return m_error.empty() ? m_setup.error() : m_error; }
    const Credentials& credentials() const { return m_setup.credentials(); }

private:
    void Send(const std::optional<PairingRequest>& request);

    PairSetup m_setup;
    SessionHost& m_host;
    Bytes m_in;
    std::string m_error;
};

}  // namespace ampify::airplay
