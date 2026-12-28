#include "mix_plan.hpp"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <tuple>
#include <utility>

namespace ampify::automix {

namespace {

constexpr double kLeadMargin = 1.5;      // seconds of lead whatever the plan: the stretch's look-ahead and some air
constexpr double kSpatialSlack = 0.6;    // the lead asked for above it (MixSession::kLeadSlack), and the stream's last blocks
constexpr double kHoldMargin = 1.5;      // seconds the deck holds beyond the lead: a seek lands where it lands
constexpr double kStretchLatency = 0.3;  // what the stretch reads ahead of what it plays, at most
constexpr double kEchoFloor = 0.01;      // an echo's repeats are over 40 dB down
constexpr double kMaxEchoRing = 8;

double Smoothstep(double x) {
    x = std::clamp(x, 0.0, 1.0);
    return x * x * (3 - 2 * x);
}

// Squared gains move linearly: a crossfade from (1, 0) to (0, 1) keeps a^2 + b^2 = 1, the equal-power law.
double Between(double from, double to, double s) { return std::sqrt(from * from + (to * to - from * from) * s); }

bool InUnit(double value) { return std::isfinite(value) && value >= 0 && value <= 1; }

// Seconds of real time the deck plays A for, from CarryFrom to the last key.
double CarriedSeconds(const MixPlan& plan) {
    if (plan.keys.empty()) return 0;
    return RampSeconds(plan) + SecondsBetween(plan, plan.keys.front().at, plan.keys.back().at);
}

}  // namespace

Gains GainsAt(const std::vector<GainKey>& keys, double at) {
    if (keys.empty()) return {};
    auto of = [](const GainKey& key) {
        return Gains{key.a, key.b, key.aLow, key.bLow, key.aFilter, key.bFilter, key.aMuffle, key.bThin};
    };
    if (!(at > keys.front().at)) return of(keys.front());
    if (at >= keys.back().at) return of(keys.back());
    auto next = std::upper_bound(keys.begin(), keys.end(), at, [](double t, const GainKey& k) { return t < k.at; });
    const GainKey& to = *next;
    const GainKey& from = *(next - 1);
    double span = to.at - from.at;
    double x = span > 0 ? std::clamp((at - from.at) / span, 0.0, 1.0) : 1;
    double s = Smoothstep(x);
    auto along = [](double p, double q, double t) { return p + (q - p) * t; };
    return {Between(from.a, to.a, s),            Between(from.b, to.b, s),
            along(from.aLow, to.aLow, s),        along(from.bLow, to.bLow, s),
            along(from.aFilter, to.aFilter, s),  along(from.bFilter, to.bFilter, s),
            along(from.aMuffle, to.aMuffle, x),  along(from.bThin, to.bThin, x)};
}

bool Stretches(const MixPlan& plan) { return plan.rate != 1; }

bool Glides(const MixPlan& plan) { return plan.glideTo != 0 && Stretches(plan); }

double Pace::At(double songSeconds) const {
    return seconds > 0 ? from + (1 - from) * std::clamp(songSeconds / seconds, 0.0, 1.0) : 1;
}

Pace NextPace(const MixPlan& plan) {
    if (!Glides(plan) || plan.keys.empty()) return {};
    return {1 / plan.rate, (plan.glideTo - plan.keys.front().at) / plan.rate};
}

double SpeedAt(const MixPlan& plan, double aTime) {
    if (!Glides(plan) || plan.keys.empty()) return plan.rate;
    const double from = plan.keys.front().at;
    if (!(plan.glideTo > from)) return plan.rate;
    return 1 + (plan.rate - 1) * std::clamp((aTime - from) / (plan.glideTo - from), 0.0, 1.0);
}

// While the speed moves evenly over A's time, A's time runs exponentially over the listener's.
double SecondsBetween(const MixPlan& plan, double from, double to) {
    if (!Glides(plan) || plan.keys.empty()) return (to - from) / plan.rate;
    const double turn = std::clamp(plan.glideTo, from, to);
    const double bend = (plan.rate - 1) / (plan.glideTo - plan.keys.front().at);
    // log1p of what the speed gains, not the log of a ratio: at almost one tempo that ratio rounds to 1.
    return std::log1p(bend * (turn - from) / SpeedAt(plan, from)) / bend + (to - turn) / plan.rate;
}

double TimeAfter(const MixPlan& plan, double aTime, double seconds) {
    if (!Glides(plan) || plan.keys.empty()) return aTime + seconds * plan.rate;
    const double left = aTime < plan.glideTo ? SecondsBetween(plan, aTime, plan.glideTo) : 0;
    if (seconds >= left) return std::max(aTime, plan.glideTo) + (seconds - left) * plan.rate;
    const double bend = (plan.rate - 1) / (plan.glideTo - plan.keys.front().at);
    return aTime + SpeedAt(plan, aTime) * std::expm1(bend * seconds) / bend;
}

bool Cuts(const MixPlan& plan) { return plan.keys.size() == 2 && plan.keys[0].at == plan.keys[1].at; }

// Anything but 0 asks for one: a delay or length that is not a time is refused by Check, not ignored.
bool Echoes(const MixPlan& plan) { return plan.echo.delay != 0; }

bool Loops(const MixPlan& plan) { return plan.loop.length != 0; }

bool Gates(const MixPlan& plan) { return !plan.gate.beats.empty(); }

bool VoicesOut(const MixPlan& plan) { return plan.voiceOut.to != plan.voiceOut.from; }

double VoiceOutAt(const VoiceOut& voiceOut, double aTime) {
    if (!(voiceOut.to > voiceOut.from) || !(aTime > voiceOut.from)) return 1;
    const double x = std::min(1.0, (aTime - voiceOut.from) / (voiceOut.to - voiceOut.from));
    const double smooth = x * x * (3 - 2 * x);
    return 1 - smooth * (1 - voiceOut.keep);
}

double GateAt(const MixPlan& plan, double aTime) {
    if (!Gates(plan)) return 0;
    return aTime >= plan.gate.beats.front() - kStabRise && aTime < plan.gate.until ? 1 : 0;
}

double StabAt(const Gate& gate, double aTime) {
    // The last beat at or before the stab's rise: a stab rises just before its beat.
    auto next = std::upper_bound(gate.beats.begin(), gate.beats.end(), aTime + kStabRise);
    if (next == gate.beats.begin()) return 0;
    const double beat = *(next - 1);
    if (aTime < beat) return std::clamp((aTime - (beat - kStabRise)) / kStabRise, 0.0, 1.0);
    if (aTime <= beat + gate.on) return 1;
    return std::clamp(1 - (aTime - beat - gate.on) / kStabFall, 0.0, 1.0);
}

bool Reverbs(const MixPlan& plan) { return plan.reverb.send != 0; }

double ReverbSendAt(const MixPlan& plan, double aTime) {
    const ReverbSend& reverb = plan.reverb;
    if (!Reverbs(plan) || !(reverb.to > reverb.from)) return 0;
    return reverb.send * std::clamp((aTime - reverb.from) / (reverb.to - reverb.from), 0.0, 1.0);
}

double EchoSendAt(const MixPlan& plan, double aTime) {
    const Echo& echo = plan.echo;
    if (!Echoes(plan) || aTime < echo.from || aTime >= echo.to) return 0;
    return echo.rises ? (aTime - echo.from) / (echo.to - echo.from) : 1;
}

double EchoReturnAt(const MixPlan& plan, double aTime) {
    const Echo& echo = plan.echo;
    if (!Echoes(plan)) return 0;
    auto along = [&](double from, double to) { return std::clamp((aTime - from) / (to - from), 0.0, 1.0); };
    const double grown = echo.growTo == 0 ? 1 : along(echo.growFrom, echo.growTo);
    return echo.fadeTo == 0 ? grown : grown * (1 - along(echo.fadeFrom, echo.fadeTo));
}

double EchoAfter(const MixPlan& plan) {
    if (!Echoes(plan) || plan.keys.empty() || plan.echo.fadeTo != 0) return 0;
    const Echo& echo = plan.echo;
    // Each repeat is `feedback` of the one before: that many repeats until they are under the floor, and the first.
    // A louder echo takes longer to get there: the floor is the default level's.
    const double floor = kEchoFloor * kEchoLevel / echo.level;
    const double repeats = echo.feedback > 0 ? 1 + std::ceil(std::log(floor) / std::log(echo.feedback)) : 1;
    const double ring = std::min(echo.delay * repeats, kMaxEchoRing);
    return std::max(0.0, ring - SecondsBetween(plan, echo.to, plan.keys.back().at));
}

// The next song's effects go out after the last key, which the deck must be there for.
double RemixAfter(const MixPlan& plan) { return plan.remix && !NoEffects(plan.remix->next) ? kRemixOutSeconds : 0; }

double CarryFrom(const MixPlan& plan) {
    double first = plan.keys.empty() ? 0 : plan.keys.front().at;
    return Stretches(plan) && !Glides(plan) ? std::min(plan.rateFrom, first) : first;
}

double RampSeconds(const MixPlan& plan) {
    if (plan.keys.empty()) return 0;
    // The speed goes from 1 to rate evenly: on average (1 + rate) / 2 over the ramp.
    return 2 * (plan.keys.front().at - CarryFrom(plan)) / (1 + plan.rate);
}

double SwitchTime(const MixPlan& plan) { return CarryFrom(plan) + RampSeconds(plan); }

double NextTimeAt(const MixPlan& plan, double aTime) {
    double start = plan.keys.empty() ? 0 : plan.keys.front().at;
    return plan.bStart + (aTime - start) / plan.rate;
}

namespace {

// A faster A reads more than a second of song per second: the lead melts by that much.
double Eaten(const MixPlan& plan) {
    if (Glides(plan)) return std::max(0.0, plan.keys.back().at - plan.keys.front().at - CarriedSeconds(plan));
    return std::max(0.0, plan.rate - 1) * CarriedSeconds(plan);
}

// A slower A reads less than it receives: what waits grows by that much.
double Kept(const MixPlan& plan) {
    if (Glides(plan)) return std::max(0.0, CarriedSeconds(plan) - (plan.keys.back().at - plan.keys.front().at));
    return std::max(0.0, 1 - plan.rate) * CarriedSeconds(plan);
}

// A roll starts where the loop (or the roll) before it comes round to its start, give or take Apple's milliseconds.
constexpr double kTurnSlack = 0.002;

std::string CheckRolls(const MixPlan& plan) {
    const std::vector<LoopRoll>& rolls = plan.loop.rolls;
    if (rolls.empty()) return {};
    if (!Loops(plan)) return "only a loop rolls";
    if (rolls.size() > kMaxLoopRolls) return "too many rolls";
    double at = plan.loop.from;
    double length = plan.loop.length;
    for (const LoopRoll& roll : rolls) {
        if (!std::isfinite(roll.at) || !std::isfinite(roll.length)) return "a roll is not a time";
        if (!(roll.length >= kMinRollSeconds)) return "a roll must be 0.03 seconds long or more";
        if (!(roll.length < length)) return "each roll must be shorter than the one before";
        const double turns = (roll.at - at) / length;
        if (!(turns >= 1 - kTurnSlack) || std::abs(turns - std::round(turns)) * length > kTurnSlack) {
            return "a roll must start on a turn of the loop or the roll before";
        }
        if (!(roll.at < plan.keys.back().at)) return "a roll must start within the mix";
        at = roll.at;
        length = roll.length;
    }
    return {};
}

std::string CheckGate(const MixPlan& plan) {
    if (!Gates(plan)) return {};
    const Gate& gate = plan.gate;
    if (Cuts(plan)) return "a cut has no gate";
    if (gate.beats.size() > kMaxGateBeats) return "too many stabs";
    for (size_t i = 0; i < gate.beats.size(); i++) {
        if (!std::isfinite(gate.beats[i])) return "a stab is not a time";
        if (i > 0 && !(gate.beats[i] > gate.beats[i - 1])) return "the stabs are not in time order";
    }
    if (!(gate.beats.front() >= plan.keys.front().at && gate.beats.back() < plan.keys.back().at)) {
        return "the stabs must fall within the mix";
    }
    if (!(gate.on >= kMinStabSeconds && gate.on <= kMaxStabSeconds)) return "a stab must last 0.02 to 2 seconds";
    for (size_t i = 1; i < gate.beats.size(); i++) {
        if (gate.beats[i] - gate.beats[i - 1] < gate.on + kStabFall + kStabRise) {
            return "a stab must be over before the next one rises";
        }
    }
    if (!InUnit(gate.duck)) return "the gate's duck must be between 0 and 1";
    if (!(gate.until > gate.beats.front() && gate.until <= plan.keys.back().at)) {
        return "the gate must end after its first stab and within the mix";
    }
    return {};
}

std::string CheckCurves(const MixPlan& plan) {
    const Curves& curves = plan.curves;
    const double first = plan.keys.front().at, last = plan.keys.back().at;
    auto fits = [&](const Curve& curve, double least, double most) { return CurveFits(curve, first, last, least, most); };
    if (!fits(curves.a, 0, 1) || !fits(curves.b, 0, 1)) return "a volume curve does not fit the mix";
    for (const Curve* pass : {&curves.aLowPass, &curves.bLowPass, &curves.aHighPass, &curves.bHighPass}) {
        if (!fits(*pass, kMinPassHz, kMaxPassHz)) return "a filter's curve does not fit the mix";
    }
    if (Cuts(plan) && !(curves.a.empty() && curves.b.empty() && curves.aLowPass.empty() && curves.bLowPass.empty() &&
                        curves.aHighPass.empty() && curves.bHighPass.empty())) {
        return "a cut has no curves";
    }
    if (!curves.a.empty() && curves.a.back().value != 0) return "A's volume curve must end at 0";
    if (!curves.b.empty() && curves.b.back().value != 1) return "B's volume curve must end at 1";
    if (!curves.bLowPass.empty() && curves.bLowPass.back().value != kMaxPassHz) return "B's low-pass must end open";
    if (!curves.bHighPass.empty() && curves.bHighPass.back().value != kMinPassHz) return "B's high-pass must end open";
    return {};
}

}  // namespace

double LeadFor(const MixPlan& plan) {
    return kLeadMargin + Eaten(plan) + (Stretches(plan) ? kStretchLatency : 0);
}

double SpatialEndRoom(const MixPlan& plan) {
    return kLeadMargin + kSpatialSlack + Kept(plan) + (Stretches(plan) ? kStretchLatency : 0);
}

double MostLead(const MixPlan& plan) { return LeadFor(plan) + kHoldMargin; }

double HoldFor(const MixPlan& plan) { return MostLead(plan) + Kept(plan); }

std::string Check(const MixPlan& plan, double aDuration, double bDuration) {
    if (plan.next.empty()) return "the plan names no next song";
    if (plan.keys.size() < 2) return "a plan needs two keys or more";
    if (plan.keys.size() > kMaxKeys) return "too many keys";
    for (size_t i = 0; i < plan.keys.size(); i++) {
        const GainKey& key = plan.keys[i];
        if (!std::isfinite(key.at) || key.at < 0) return "a key has no valid time";
        if (!InUnit(key.a) || !InUnit(key.b)) return "a key's volumes must be between 0 and 1";
        if (!InUnit(key.aLow) || !InUnit(key.bLow)) return "a key's lows must be between 0 and 1";
        if (!InUnit(key.aFilter) || !InUnit(key.bFilter) || !InUnit(key.aMuffle) || !InUnit(key.bThin)) {
            return "a key's filters must be between 0 and 1";
        }
        if (i > 0 && key.at < plan.keys[i - 1].at) return "the keys are not in time order";
    }
    const GainKey& first = plan.keys.front();
    const GainKey& last = plan.keys.back();
    if (first.a != 1 || first.b != 0) return "the first key must have A at 1 and B at 0";
    if (last.a != 0 || last.b != 1) return "the last key must leave A at 0 and B at 1";
    if (last.bLow != 1) return "the last key must leave B its lows";
    if (last.bFilter != 0 || last.bThin != 0) return "the last key must leave B unfiltered";
    const bool cut = Cuts(plan);
    if (last.at <= first.at && !cut) return "the mix has no length";
    if (cut && Stretches(plan)) return "a cut leaves A's speed alone";
    if (last.at - first.at > kMaxMixSeconds) return "the mix is longer than 60 seconds";
    if (!std::isfinite(plan.bStart) || plan.bStart < 0) return "B's start is not a time";
    if (plan.glideTo != 0) {
        if (!(plan.rate >= kMinGlideRate && plan.rate <= kMaxGlideRate)) return "a glide's rate must be between 0.7 and 1.4";
        if (!(plan.glideTo > first.at && plan.glideTo <= last.at)) return "the glide must end within the mix";
        if (Loops(plan) || Gates(plan)) return "a glide has neither a loop nor a gate";
    } else if (!(plan.rate >= 1 - kMaxRateGap && plan.rate <= 1 + kMaxRateGap)) {
        return "the rate must be between 0.9 and 1.1";
    }
    if (Stretches(plan) && !Glides(plan)) {
        if (!std::isfinite(plan.rateFrom) || plan.rateFrom < 0) return "rateFrom is not a time";
        if (plan.rateFrom >= first.at) return "rateFrom must come before the first key";
        if (first.at - plan.rateFrom > kMaxRampSeconds) return "rateFrom is more than 30 seconds before the first key";
    }
    // A loop needs the second player only until it has the loop: A may end long before the mix does.
    const bool loops = Loops(plan);
    if (aDuration > 0 && last.at >= aDuration && !loops) return "the mix goes past the end of the song";
    // The deck plays A up to the last key from what the second player gave before its pause; a stretch reads further.
    const double endRoom = kGhostEndMargin + (Stretches(plan) ? kStretchLatency : 0);
    if (aDuration > 0 && !cut && !loops && aDuration - last.at < endRoom) {
        return "the mix ends too close to the end of the song";
    }
    if (aDuration > 0 && loops && aDuration - first.at < kGhostEndMargin) {
        return "the mix starts too close to the end of the song";
    }
    if (bDuration > 0 && NextTimeAt(plan, last.at) >= bDuration) return "the next song would end during the mix";
    if (Echoes(plan)) {
        const Echo& echo = plan.echo;
        if (cut) return "a cut has no echo";
        if (!(echo.delay >= kMinEchoDelay && echo.delay <= kMaxEchoDelay)) {
            return "the echo's delay must be between 0.05 and 2 seconds";
        }
        if (!(echo.feedback >= 0 && echo.feedback <= kMaxEchoFeedback)) {
            return "the echo's feedback must be between 0 and 0.9";
        }
        if (!(echo.level > 0 && echo.level <= kMaxEchoLevel)) return "the echo's level must be over 0, 2 at most";
        if (!(echo.from >= first.at && echo.from < echo.to && echo.to <= last.at)) {
            return "the echo must start and end within the mix";
        }
        if (echo.lowPass != 0 && !(echo.lowPass >= kMinPassHz && echo.lowPass <= kMaxPassHz)) {
            return "the echo's low-pass must be between 10 and 20000 Hz";
        }
        if (echo.fadeTo != 0 && !(echo.fadeFrom >= echo.from && echo.fadeTo > echo.fadeFrom && echo.fadeTo <= last.at)) {
            return "the echo must fade within the mix";
        }
        if (echo.growTo != 0 && !(echo.growFrom >= echo.from && echo.growTo > echo.growFrom && echo.growTo <= last.at)) {
            return "the echo must grow within the mix";
        }
    }
    if (loops) {
        const Loop& loop = plan.loop;
        if (cut) return "a cut has no loop";
        if (!(loop.length >= kMinLoopSeconds && loop.length <= kMaxLoopSeconds)) {
            return "the loop must be between 0.2 and 8 seconds long";
        }
        if (!(loop.from >= first.at && loop.from < last.at)) return "the loop must start within the mix";
        if (aDuration > 0 && loop.from + loop.length + kLoopRoom > aDuration) {
            return "the loop ends too close to the end of the song";
        }
    }
    if (const std::string why = CheckRolls(plan); !why.empty()) return why;
    if (const std::string why = CheckGate(plan); !why.empty()) return why;
    if (const std::string why = CheckCurves(plan); !why.empty()) return why;
    if (plan.remix) {
        if (cut) return "a cut has no effects";
        if (const std::string why = CheckRemix(*plan.remix, first.at, last.at); !why.empty()) return why;
        // While its speed moves, the next song's beats come in from the player already stretched.
        if (Glides(plan) && KeepsTime(plan.remix->next)) {
            return "with glideTo, the next song takes filters and a reverb only";
        }
    }
    if (VoicesOut(plan)) {
        const VoiceOut& voice = plan.voiceOut;
        if (cut) return "a cut has no voice to turn down";
        if (!(voice.from >= first.at && voice.from < voice.to && voice.to <= last.at)) {
            return "the voice must start and end turning down within the mix";
        }
        if (!InUnit(voice.keep)) return "the voice kept must be between 0 and 1";
    }
    if (Reverbs(plan)) {
        const ReverbSend& reverb = plan.reverb;
        if (cut) return "a cut has no reverb";
        if (!(reverb.from >= first.at && reverb.from < reverb.to && reverb.to <= last.at)) {
            return "the reverb must start and be full within the mix";
        }
        if (!InUnit(reverb.send)) return "the reverb's send must be between 0 and 1";
    }
    return {};
}

std::optional<MixPlan> PlanFromJson(const Json& json, std::string* error) {
    auto fail = [&](const char* why) -> std::optional<MixPlan> {
        if (error) *error = why;
        return std::nullopt;
    };
    if (!json.IsObject()) return fail("the plan must be an object");
    MixPlan plan;
    const Json* next = json.Find("next");
    if (!next || !next->AsString()) return fail("next must be the next song's name from Ampify.automix.state()");
    plan.next = *next->AsString();
    const Json* bStart = json.Find("bStart");
    if (!bStart || !bStart->AsNumber()) return fail("bStart must be a number of seconds");
    plan.bStart = *bStart->AsNumber();
    if (const Json* rate = json.Find("rate")) {
        if (!rate->AsNumber()) return fail("rate must be a number");
        plan.rate = *rate->AsNumber();
    }
    if (const Json* rateFrom = json.Find("rateFrom")) {
        if (!rateFrom->AsNumber()) return fail("rateFrom must be a number of seconds");
        plan.rateFrom = *rateFrom->AsNumber();
    }
    if (const Json* glideTo = json.Find("glideTo")) {
        if (!glideTo->AsNumber()) return fail("glideTo must be a number of seconds");
        plan.glideTo = *glideTo->AsNumber();
    }
    // Optional objects of numbers, each named field required.
    auto readNumbers = [&](const char* name, std::initializer_list<std::pair<const char*, double*>> fields) {
        const Json* object = json.Find(name);
        if (!object) return true;
        if (!object->IsObject()) return false;
        for (const auto& [field, into] : fields) {
            const Json* value = object->Find(field);
            if (!value || !value->AsNumber()) return false;
            *into = *value->AsNumber();
        }
        return true;
    };
    if (!readNumbers("echo", {{"from", &plan.echo.from},
                              {"to", &plan.echo.to},
                              {"delay", &plan.echo.delay},
                              {"feedback", &plan.echo.feedback}})) {
        return fail("echo must be {from, to, delay, feedback}, all numbers");
    }
    if (const Json* echo = json.Find("echo"); echo && echo->Find("level")) {
        const Json* level = echo->Find("level");
        if (!level->AsNumber()) return fail("the echo's level must be a number");
        plan.echo.level = *level->AsNumber();
    }
    if (const Json* echo = json.Find("echo")) {
        if (const Json* rises = echo->Find("rises")) plan.echo.rises = rises->AsBool() && *rises->AsBool();
        if (const Json* lowPass = echo->Find("lowPass")) {
            if (!lowPass->AsNumber()) return fail("the echo's lowPass must be a number");
            plan.echo.lowPass = *lowPass->AsNumber();
        }
        const std::tuple<const char*, double*, double*> spans[] = {{"fade", &plan.echo.fadeFrom, &plan.echo.fadeTo},
                                                                   {"grow", &plan.echo.growFrom, &plan.echo.growTo}};
        for (const auto& [name, from, to] : spans) {
            const Json* given = echo->Find(name);
            if (!given) continue;
            const Json::Array* span = given->AsArray();
            if (!span || span->size() != 2 || !(*span)[0].AsNumber() || !(*span)[1].AsNumber() || *(*span)[1].AsNumber() == 0) {
                return fail("the echo's fade and grow must be [from, to], both numbers");
            }
            *from = *(*span)[0].AsNumber();
            *to = *(*span)[1].AsNumber();
        }
    }
    if (!readNumbers("loop", {{"from", &plan.loop.from}, {"length", &plan.loop.length}})) {
        return fail("loop must be {from, length}, both numbers");
    }
    if (!readNumbers("voiceOut", {{"from", &plan.voiceOut.from},
                                  {"to", &plan.voiceOut.to},
                                  {"keep", &plan.voiceOut.keep}})) {
        return fail("voiceOut must be {from, to, keep}, all numbers");
    }
    if (!readNumbers("reverb", {{"from", &plan.reverb.from},
                                {"to", &plan.reverb.to},
                                {"send", &plan.reverb.send}})) {
        return fail("reverb must be {from, to, send}, all numbers");
    }
    auto numberAt = [](const Json::Array& list, size_t i) { return *list[i].AsNumber(); };
    auto allNumbers = [](const Json::Array& list) {
        return std::all_of(list.begin(), list.end(), [](const Json& n) { return n.AsNumber() != nullptr; });
    };
    if (const Json* loop = json.Find("loop"); loop && loop->Find("rolls")) {
        const Json::Array* rolls = loop->Find("rolls")->AsArray();
        if (!rolls || rolls->size() > kMaxLoopRolls) return fail("the loop's rolls must be [[at, length], ...]");
        for (const Json& roll : *rolls) {
            const Json::Array* pair = roll.AsArray();
            if (!pair || pair->size() != 2 || !allNumbers(*pair)) return fail("the loop's rolls must be [[at, length], ...]");
            plan.loop.rolls.push_back({numberAt(*pair, 0), numberAt(*pair, 1)});
        }
    }
    if (const Json* gate = json.Find("gate")) {
        const Json* beats = gate->IsObject() ? gate->Find("beats") : nullptr;
        const Json::Array* list = beats ? beats->AsArray() : nullptr;
        if (!list || list->size() > kMaxGateBeats || !allNumbers(*list) ||
            !readNumbers("gate", {{"on", &plan.gate.on}, {"duck", &plan.gate.duck}, {"until", &plan.gate.until}})) {
            return fail("gate must be {beats: [times], on, duck, until}, all numbers");
        }
        for (size_t i = 0; i < list->size(); i++) plan.gate.beats.push_back(numberAt(*list, i));
    }
    if (const Json* curves = json.Find("curves")) {
        if (!curves->IsObject()) return fail("curves must be an object");
        const std::pair<const char*, Curve*> lines[] = {
            {"volume", &plan.curves.a},          {"nextVolume", &plan.curves.b},
            {"lowPass", &plan.curves.aLowPass},   {"nextLowPass", &plan.curves.bLowPass},
            {"highPass", &plan.curves.aHighPass}, {"nextHighPass", &plan.curves.bHighPass}};
        for (const auto& [name, into] : lines) {
            const Json* line = curves->Find(name);
            if (!line) continue;
            if (!ReadCurve(*line, *into)) {
                return fail("each of the curves must be [[at, value], [at, value, power], ...], 16 points at most");
            }
        }
    }
    if (const Json* remix = json.Find("remix"); remix && !ReadRemix(*remix, plan.remix.emplace())) {
        return fail("remix must be {tempo, current, next}, with each effect's fields as documented");
    }
    const Json* keys = json.Find("keys");
    if (!keys || !keys->AsArray()) return fail("keys must be an array of [at, a, b] or longer keys");
    for (const Json& key : *keys->AsArray()) {
        const Json::Array* numbers = key.AsArray();
        const size_t size = numbers ? numbers->size() : 0;
        bool valid = (size == 3 || size == 5 || size == 7 || size == 9) &&
                     std::all_of(numbers->begin(), numbers->end(), [](const Json& n) { return n.AsNumber() != nullptr; });
        if (!valid) {
            return fail("each key must be [at, a, b], [at, a, b, aLow, bLow], [at, a, b, aLow, bLow, aFilter, bFilter] "
                        "or [at, a, b, aLow, bLow, aFilter, bFilter, aMuffle, bThin], all numbers");
        }
        auto number = [&](size_t i) { return *(*numbers)[i].AsNumber(); };
        GainKey point{number(0), number(1), number(2)};
        if (size >= 5) {
            point.aLow = number(3);
            point.bLow = number(4);
        }
        if (size >= 7) {
            point.aFilter = number(5);
            point.bFilter = number(6);
        }
        if (size == 9) {
            point.aMuffle = number(7);
            point.bThin = number(8);
        }
        plan.keys.push_back(point);
        if (plan.keys.size() > kMaxKeys) return fail("too many keys");
    }
    return plan;
}

}  // namespace ampify::automix
