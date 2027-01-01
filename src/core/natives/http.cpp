// Natives of the module http (src/core/prelude/http.cpp). Permission: network:<host>, for each https host. get goes
// through Host::HttpGet; post through the optional HttpPostHost and open through BrowserHost
// (src/core/natives/http.hpp), with the same URL rules; gifFromVideo and webpFromVideo get the video as get does, then LoopHost
// (src/core/extensions/image_host.hpp) makes the GIF.
// The checks run here, on the JavaScript thread; the request runs on the element's HttpWorker and the answer comes
// back as dispatch.http (ScriptExtension::SubmitHttp).

#include <algorithm>
#include <cctype>
#include <chrono>
#include <functional>
#include <map>
#include <mutex>
#include <string_view>
#include <vector>

#include "../api/bridge.hpp"
#include "../api/module.hpp"
#include "../base/base64.hpp"
#include "../base/form_data.hpp"
#include "../extensions/image_host.hpp"
#include "../extensions/permissions.hpp"
#include "../base/json.hpp"
#include "../base/text_util.hpp"
#include "http.hpp"

namespace ampify {

static constexpr std::string_view kHttps = "https://";

bool IsArtworkAddress(const std::string& url) {
    const std::string host = HttpsHost(url);
    // A plain name only: "evil.com\.mzstatic.com" ends with Apple's, but Windows reads its host as evil.com.
    return IsHostName(host) && (host == "mzstatic.com" || host.ends_with(".mzstatic.com"));
}

std::string HttpsHost(const std::string& url) {
    if (url.compare(0, kHttps.size(), kHttps) != 0) return {};
    size_t end = url.find_first_of("/?#", kHttps.size());
    std::string host = url.substr(kHttps.size(), end == std::string::npos ? std::string::npos : end - kHttps.size());
    if (host.empty() || host.find_first_of("@:[") != std::string::npos) return {};
    return ToLowerAscii(host);
}

// `path`, from its first '/', without its . and .. segments: a server gets the address they lead to.
static std::string WithoutDotSegments(std::string_view path) {
    std::string out;
    for (size_t at = 0; at < path.size();) {
        const size_t next = std::min(path.find('/', at + 1), path.size());
        const std::string_view segment = path.substr(at, next - at);  // with the '/' before it
        const bool up = segment == "/..";
        if (up && !out.empty()) out.resize(out.rfind('/'));
        if (!up && segment != "/.") {
            out += segment;
        } else if (next == path.size()) {
            out += '/';
        }
        at = next;
    }
    return out;
}

std::string SameHostRedirect(const std::string& url, const std::string& location) {
    const std::string host = HttpsHost(url);
    const std::string to = location.substr(0, location.find('#'));
    if (host.empty() || to.empty()) return {};
    const size_t mark = to.find_first_of(":/?");
    const bool hasScheme = mark != std::string::npos && to[mark] == ':';
    if (hasScheme || to.starts_with("//")) {
        std::string absolute = hasScheme ? to : "https:" + to;
        // The port https has anyway, which HttpsHost refuses as it does any other.
        constexpr std::string_view kDefaultPort = ":443";
        const size_t hostEnd = std::min(absolute.find_first_of("/?", kHttps.size()), absolute.size());
        if (std::string_view(absolute).substr(0, hostEnd).ends_with(kDefaultPort)) {
            absolute.erase(hostEnd - kDefaultPort.size(), kDefaultPort.size());
        }
        return HttpsHost(absolute) == host ? absolute : std::string();
    }
    const std::string base = url.substr(0, url.find_first_of("?#"));
    const size_t path = std::min(base.find('/', kHttps.size()), base.size());
    if (to.front() == '/') return base.substr(0, path) + to;
    if (to.front() == '?') return base + to;
    const std::string folder = path == base.size() ? "/" : base.substr(path, base.rfind('/') + 1 - path);
    const size_t query = std::min(to.find('?'), to.size());
    return base.substr(0, path) + WithoutDotSegments(folder + to.substr(0, query)) + to.substr(query);
}

}  // namespace ampify

namespace ampify::natives {

namespace {

constexpr size_t kMaxPostBody = 64 * 1024;
constexpr size_t kMaxHeaderValue = 1024;
constexpr std::chrono::seconds kOpenInterval{10};

// An image for a status picture: Discord shows it at 120 pixels at most, and a long or large one outgrows the hosts.
constexpr double kMaxLoopSide = 480;
constexpr double kMaxGifFps = 25;
constexpr double kMaxGifSeconds = 30;
// A WebP weighs a third of the GIF, or less: the whole loop fits, at the video's own pace.
constexpr double kMaxWebpFps = 30;
constexpr double kMaxWebpSeconds = 60;
// A host's answer stops at 8 MB (src/win/system/win_host.cpp): a video that long was cut, and would make a short GIF.
constexpr size_t kMaxVideoBytes = 8 * 1024 * 1024;

constexpr size_t kMaxFormBody = 8 * 1024 * 1024;
constexpr size_t kMaxFormJsonOverhead = 64 * 1024;  // field names, quotes and keys around the values

// A field name or a file name: letters, digits and . _ - only (and [ ] in a field name, as in "files[]"), so that
// it never breaks the part's header.
bool IsFormName(const std::string& name, size_t limit, bool brackets = false) {
    return !name.empty() && name.size() <= limit && std::all_of(name.begin(), name.end(), [brackets](char c) {
        return std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '_' || c == '-' ||
               (brackets && (c == '[' || c == ']'));
    });
}

// "image/jpeg", "text/plain"...: type/subtype in lower case.
bool IsMediaType(const std::string& type) {
    size_t slash = type.find('/');
    if (slash == std::string::npos || slash == 0 || slash + 1 == type.size() || type.size() > 100) return false;
    return std::all_of(type.begin(), type.end(), [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '/' || c == '.' || c == '+' || c == '-';
    });
}

// The fields of Ampify.http.postForm, checked. On error returns nullopt and fills `error` in English.
std::optional<std::vector<FormField>> FormFields(const std::string& json, std::string* error) {
    std::optional<Json> given = Json::Parse(json);
    if (!given || !given->AsObject() || given->AsObject()->empty()) {
        *error = "postForm expects an object of fields";
        return std::nullopt;
    }
    std::vector<FormField> fields;
    for (const auto& [name, value] : *given->AsObject()) {
        if (!IsFormName(name, 64, true)) {
            *error = "field name refused: " + name + " (letters, digits, . _ - [ ] only)";
            return std::nullopt;
        }
        if (const std::string* text = value.AsString()) {
            fields.push_back({name, *text, "", ""});
            continue;
        }
        const Json* filename = value.Find("filename");
        const Json* type = value.Find("type");
        const Json* data = value.Find("base64");
        const std::string* file = filename ? filename->AsString() : nullptr;
        const std::string* media = type ? type->AsString() : nullptr;
        const std::string* encoded = data ? data->AsString() : nullptr;
        std::optional<std::string> bytes = encoded ? Base64Decode(*encoded) : std::nullopt;
        if (!value.AsObject() || !file || !IsFormName(*file, 100) || (media && !IsMediaType(*media)) || !bytes) {
            *error = "field " + name + " must be a text or { filename, type, base64 } with a plain file name";
            return std::nullopt;
        }
        fields.push_back({name, std::move(*bytes), *file, media ? *media : ""});
    }
    return fields;
}

// A multipart boundary found in none of the values. Unique, not secret: it only has to split the parts.
std::string UniqueBoundary(const std::vector<FormField>& fields) {
    for (uint64_t seed = static_cast<uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count());;
         seed = seed * 6364136223846793005ULL + 1442695040888963407ULL) {
        std::string boundary = "ampify-" + std::to_string(seed);
        bool clash = std::any_of(fields.begin(), fields.end(), [&](const FormField& field) {
            return field.value.find(boundary) != std::string::npos;
        });
        if (!clash) return boundary;
    }
}

// The headers an element may set on a request. Host, length, cookies and the like stay with the host; origin lets an
// API that only answers its own site (Apple Music's, with the token of its web player) answer an element.
bool IsAllowedHeader(const std::string& name) {
    return name == "content-type" || name == "authorization" || name == "accept" || name == "origin";
}

// One character per byte, U+0000 to U+00FF: how a script reads an answer that is not a text.
std::string OneCharacterPerByte(std::string_view bytes) {
    std::string text;
    text.reserve(bytes.size() * 2);
    for (const char byte : bytes) AppendUtf8(text, static_cast<unsigned char>(byte));
    return text;
}

struct HttpNatives : ScriptBridge {
    // The https URL of argument 0 when its host is declared in the manifest. Otherwise throws, through `failure`.
    static std::optional<std::string> CheckedUrl(JSContext* ctx, ScriptExtension* ext, int argc, JSValueConst* argv,
                                                 JSValue* failure) {
        std::string url = String(ctx, argc, argv, 0).value_or("");
        std::string host = HttpsHost(url);
        if (host.empty()) {
            *failure = Throw(ctx, "TypeError", "only https:// URLs are allowed");
            return std::nullopt;
        }
        std::vector<std::string> allowed = ext->manifest().NetworkHosts();
        if (std::find(allowed.begin(), allowed.end(), host) == allowed.end()) {
            *failure = Throw(ctx, "PermissionDenied",
                             "missing permission: network:" + host + " (declare it in manifest.json)");
            return std::nullopt;
        }
        return url;
    }

    // The headers of argument `index`, an object of lowercase names built by the prelude, each one checked. Otherwise
    // throws, through `failure`.
    static std::optional<HttpHeaders> CheckedHeaders(JSContext* ctx, int argc, JSValueConst* argv, int index,
                                                     JSValue* failure) {
        HttpHeaders headers;
        std::optional<Json> given = Json::Parse(String(ctx, argc, argv, index).value_or("{}"));
        if (!given || !given->AsObject()) {
            *failure = Throw(ctx, "TypeError", "headers must be an object");
            return std::nullopt;
        }
        for (const auto& [name, value] : *given->AsObject()) {
            if (!IsAllowedHeader(name)) {
                *failure = Throw(ctx, "TypeError",
                                 "header not allowed: " + name + " (content-type, authorization, accept, origin)");
                return std::nullopt;
            }
            const std::string* text = value.AsString();
            if (!text || text->size() > kMaxHeaderValue ||
                text->find_first_of(std::string("\r\n\0", 3)) != std::string::npos) {
                *failure = Throw(ctx, "TypeError", "header value refused: " + name);
                return std::nullopt;
            }
            headers.emplace_back(name, *text);
        }
        return headers;
    }

    // Starts the request off the JavaScript thread and returns its id; the prelude resolves the promise when
    // dispatch.http gets the answer. Over the cap, throws instead of queuing.
    static JSValue Start(JSContext* ctx, ScriptExtension* ext, std::function<HttpResponse()> request) {
        uint32_t id = SubmitHttp(ext, std::move(request));
        return RequestStarted(ctx, id);
    }

    // The same, for an answer the script asked for as bytes when argument `index` is true.
    static JSValue StartRead(JSContext* ctx, ScriptExtension* ext, int argc, JSValueConst* argv, int index,
                             std::function<HttpResponse()> request) {
        if (argc <= index || !JS_ToBool(ctx, argv[index])) return Start(ctx, ext, std::move(request));
        return Start(ctx, ext, [request = std::move(request)] {
            HttpResponse answer = request();
            if (answer.status != 0) answer.text = OneCharacterPerByte(answer.text);
            return answer;
        });
    }

    // native.httpGet(url, headersJson, binary): with headers, through the host's HttpPostHost service.
    AMPIFY_NATIVE(HttpGet) {
        ScriptExtension* ext = Owner(ctx);
        JSValue failure = JS_UNDEFINED;
        std::optional<std::string> url = CheckedUrl(ctx, ext, argc, argv, &failure);
        if (!url) return failure;
        std::optional<HttpHeaders> headers = CheckedHeaders(ctx, argc, argv, 1, &failure);
        if (!headers) return failure;
        if (headers->empty()) {
            Host* host = &HostOf(ext);
            return StartRead(ctx, ext, argc, argv, 2, [host, target = *url] { return host->HttpGet(target); });
        }
        HttpPostHost* sender = HostOf(ext).Capability<HttpPostHost>();
        if (!sender) return Start(ctx, ext, [] { return HttpResponse{0, "headers are not supported by this host"}; });
        return StartRead(ctx, ext, argc, argv, 2, [sender, target = *url, headers = std::move(*headers)] {
            return sender->HttpGetWithHeaders(target, headers);
        });
    }

    // native.httpPost(url, body, headersJson, binary): headersJson is an object of lowercase names, built by the prelude.
    AMPIFY_NATIVE(HttpPost) {
        ScriptExtension* ext = Owner(ctx);
        JSValue failure = JS_UNDEFINED;
        std::optional<std::string> url = CheckedUrl(ctx, ext, argc, argv, &failure);
        if (!url) return failure;
        std::string body = String(ctx, argc, argv, 1).value_or("");
        if (body.size() > kMaxPostBody) return Throw(ctx, "RangeError", "request body too long (64 KB at most)");

        std::optional<HttpHeaders> headers = CheckedHeaders(ctx, argc, argv, 2, &failure);
        if (!headers) return failure;

        HttpPostHost* poster = HostOf(ext).Capability<HttpPostHost>();
        if (!poster) {
            return Start(ctx, ext, [] { return HttpResponse{0, "sending is not supported by this host"}; });
        }
        return StartRead(ctx, ext, argc, argv, 3, [poster, target = *url, body = std::move(body), headers = std::move(*headers)] {
            return poster->HttpPost(target, body, headers);
        });
    }

    // native.httpSend(method, url, body, headersJson): PUT, PATCH or DELETE, under the rules of post.
    AMPIFY_NATIVE(HttpSend) {
        ScriptExtension* ext = Owner(ctx);
        std::string method = String(ctx, argc, argv, 0).value_or("");
        if (method != "PUT" && method != "PATCH" && method != "DELETE") {
            return Throw(ctx, "TypeError", "http: unknown method " + method + " (PUT, PATCH or DELETE)");
        }
        JSValue failure = JS_UNDEFINED;
        std::optional<std::string> url = CheckedUrl(ctx, ext, argc - 1, argv + 1, &failure);
        if (!url) return failure;
        std::string body = String(ctx, argc, argv, 2).value_or("");
        if (body.size() > kMaxPostBody) return Throw(ctx, "RangeError", "request body too long (64 KB at most)");
        std::optional<HttpHeaders> headers = CheckedHeaders(ctx, argc, argv, 3, &failure);
        if (!headers) return failure;
        HttpPostHost* sender = HostOf(ext).Capability<HttpPostHost>();
        if (!sender) {
            return Start(ctx, ext, [] { return HttpResponse{0, "sending is not supported by this host"}; });
        }
        return Start(ctx, ext, [sender, method, target = *url, body = std::move(body), headers = std::move(*headers)] {
            return sender->HttpSend(method, target, body, headers);
        });
    }

    // native.httpPostForm(url, fieldsJson): a multipart/form-data POST, for an upload service. fieldsJson maps each
    // name to a text, or to { filename, type, base64 } for a file.
    AMPIFY_NATIVE(HttpPostForm) {
        ScriptExtension* ext = Owner(ctx);
        JSValue failure = JS_UNDEFINED;
        std::optional<std::string> url = CheckedUrl(ctx, ext, argc, argv, &failure);
        if (!url) return failure;
        std::string json = String(ctx, argc, argv, 1).value_or("");
        // Refused before decoding: base64 is 4/3 of the bytes, so a larger text cannot give a form within the limit.
        if (json.size() > kMaxFormBody / 3 * 4 + kMaxFormJsonOverhead) {
            return Throw(ctx, "RangeError", "form too large (8 MB at most)");
        }
        std::string error;
        std::optional<std::vector<FormField>> fields = FormFields(json, &error);
        if (!fields) return Throw(ctx, "TypeError", error);
        std::string boundary = UniqueBoundary(*fields);
        std::string body = MultipartBody(*fields, boundary);
        if (body.size() > kMaxFormBody) return Throw(ctx, "RangeError", "form too large (8 MB at most)");

        HttpPostHost* poster = HostOf(ext).Capability<HttpPostHost>();
        if (!poster) {
            return Start(ctx, ext, [] { return HttpResponse{0, "sending is not supported by this host"}; });
        }
        HttpHeaders headers{{"content-type", "multipart/form-data; boundary=" + boundary}};
        return Start(ctx, ext, [poster, target = *url, body = std::move(body), headers = std::move(headers)] {
            return poster->HttpPost(target, body, headers);
        });
    }

    // native.httpLoop(url, side, fps, seconds, quality): downloads the video at url, under the rules of get, and has the
    // host's LoopHost turn it into an image that loops: a WebP of that quality, or a GIF when no quality is given. The
    // answer's text is { type, base64 }, a file for postForm.
    AMPIFY_NATIVE(HttpLoop) {
        ScriptExtension* ext = Owner(ctx);
        JSValue failure = JS_UNDEFINED;
        std::optional<std::string> url = CheckedUrl(ctx, ext, argc, argv, &failure);
        if (!url) return failure;
        auto within = [](double value, double low, double high) {
            return static_cast<uint32_t>(std::clamp(value != value ? low : value, low, high));  // NaN: the lowest
        };
        LoopHost::Options options;
        const bool webp = argc > 4 && !JS_IsUndefined(argv[4]);
        options.format = webp ? LoopHost::Format::Webp : LoopHost::Format::Gif;
        options.side = within(Number(ctx, argc, argv, 1), 16, kMaxLoopSide);
        options.fps = within(Number(ctx, argc, argv, 2), 1, webp ? kMaxWebpFps : kMaxGifFps);
        options.maxMs = within(Number(ctx, argc, argv, 3), 1, webp ? kMaxWebpSeconds : kMaxGifSeconds) * 1000;
        if (webp) options.quality = within(Number(ctx, argc, argv, 4), 0, 100);
        options.stopped = StoppedSinceNow(ext);
        LoopHost* maker = HostOf(ext).Capability<LoopHost>();
        if (!maker) return Start(ctx, ext, [] { return HttpResponse{0, "looping images are not made by this host"}; });
        Host* host = &HostOf(ext);
        return Start(ctx, ext, [host, maker, target = *url, options] {
            HttpResponse video = host->HttpGet(target);
            if (video.status != 200) {
                return HttpResponse{0, video.status == 0 ? video.text
                                                         : "the video answered " + std::to_string(video.status)};
            }
            if (video.text.size() >= kMaxVideoBytes) return HttpResponse{0, "the video is over 8 MB"};
            std::string error;
            std::optional<std::string> bytes = maker->LoopFromVideo(video.text, options, &error);
            if (!bytes) return HttpResponse{0, error.empty() ? "the video could not be read" : error};
            const char* type = options.format == LoopHost::Format::Webp ? "image/webp" : "image/gif";
            return HttpResponse{200, Json(Json::Object{{"type", Json(type)}, {"base64", Json(Base64Encode(*bytes))}})
                                         .Dump()};
        });
    }

    // native.httpOpen(url): true when the browser shows the page. Within kOpenInterval of the element's last page,
    // or on a host without a browser, false. An Apple Music link opens in Apple Music, through the music: scheme it
    // registers: in the browser, it only offered to open Apple Music.
    AMPIFY_NATIVE(HttpOpen) {
        ScriptExtension* ext = Owner(ctx);
        JSValue failure = JS_UNDEFINED;
        std::optional<std::string> url = CheckedUrl(ctx, ext, argc, argv, &failure);
        if (!url) return failure;
        constexpr std::string_view kAppleMusic = "https://music.apple.com/";
        if (url->rfind(kAppleMusic, 0) == 0) url = "music://music.apple.com/" + url->substr(kAppleMusic.size());
        BrowserHost* browser = HostOf(ext).Capability<BrowserHost>();
        if (!browser) return JS_FALSE;
        static std::mutex mutex;  // elements run on their own threads
        static std::map<std::string, std::chrono::steady_clock::time_point> lastOpened;
        auto now = std::chrono::steady_clock::now();
        {
            std::lock_guard<std::mutex> lock(mutex);
            auto last = lastOpened.find(ext->id());
            if (last != lastOpened.end() && now - last->second < kOpenInterval) return JS_FALSE;
            lastOpened[ext->id()] = now;
        }
        return JS_NewBool(ctx, browser->OpenInBrowser(*url));
    }
};

}  // namespace

void DefineHttp(api::NativeScope& scope) {
    scope.Function("httpGet", HttpNatives::HttpGet, 3);
    scope.Function("httpPost", HttpNatives::HttpPost, 4);
    scope.Function("httpSend", HttpNatives::HttpSend, 4);
    scope.Function("httpPostForm", HttpNatives::HttpPostForm, 2);
    scope.Function("httpOpen", HttpNatives::HttpOpen, 1);
    scope.Function("httpLoop", HttpNatives::HttpLoop, 5);
}

}  // namespace ampify::natives
