#pragma once

// A FakeHost that also offers the optional kit services (POST, Discord, icon menu, MIDI, remote control, output
// files, library file) and records every call, plus a fixture that runs an element against it. Shared by the module tests of
// those services.

#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "../src/core/extensions/image_host.hpp"
#include "../src/core/extensions/manifest.hpp"
#include "../src/core/natives/discord.hpp"
#include "../src/core/natives/fs.hpp"
#include "../src/core/natives/http.hpp"
#include "../src/core/natives/library.hpp"
#include "../src/core/natives/midi.hpp"
#include "../src/core/natives/remote.hpp"
#include "../src/core/natives/tray.hpp"
#include "../src/core/kit/output_files.hpp"
#include "../src/core/library/playlist_writer.hpp"
#include "../src/core/extensions/script_extension.hpp"
#include "fake_host.hpp"
#include "support.hpp"

namespace ampify::test {

struct ServiceHost : FakeHost, HttpPostHost, BrowserHost, DiscordHost, TrayHost, MidiHost, RemoteHost, OutputFilesHost,
                     ArtworkHost, LibraryHost, PlaylistHost, LoopHost, OpenFileHost {
    struct LoopCall {
        std::string video;
        LoopHost::Options options;
    };
    struct Post {
        std::string url;
        std::string body;
        HttpHeaders headers;
    };
    struct ShownActivity {
        std::string elementId;
        std::string clientId;
        discord::Activity activity;
    };

    std::vector<Post> posts;
    std::vector<Post> headedGets;  // GETs that carried headers, with an empty body
    std::vector<Post> sent;        // PUT, PATCH and DELETE: url is "<method> <url>"
    std::vector<std::string> openedPages;
    HttpResponse postResponse{201, "sent"};
    std::vector<ShownActivity> activities;
    std::vector<std::string> clearedActivities;
    std::map<std::string, std::vector<TrayItem>> trayMenus;
    std::vector<std::string> trayRemoved;
    std::vector<std::string> midiSubscribers;
    std::vector<std::string> midiUnsubscribed;
    std::map<std::string, std::string> remoteStates;
    std::vector<std::string> remoteRemoved;
    std::filesystem::path outputRoot;
    std::filesystem::path libraryFile;
    std::filesystem::path playlistOwners;
    std::function<std::string(const std::string& command, std::string& failure)> engine;  // called from a worker thread
    std::vector<LoopCall> loopCalls;
    std::optional<OpenFileHost::File> pickedFile;  // nothing: the user closes the window
    std::string openError;
    std::vector<std::string> askedTypes;
    std::optional<ArtworkHost::File> artwork;  // read from a worker thread, set by the test between reads

    std::optional<ArtworkHost::File> CurrentArtwork() override {
        std::lock_guard<std::mutex> lock(httpMutex);
        return artwork;
    }

    HttpResponse HttpPost(const std::string& url, const std::string& body, const HttpHeaders& headers) override {
        std::lock_guard<std::mutex> lock(httpMutex);  // called from a worker thread
        posts.push_back({url, body, headers});
        return postResponse;
    }
    HttpResponse HttpSend(const std::string& method, const std::string& url, const std::string& body,
                          const HttpHeaders& headers) override {
        std::lock_guard<std::mutex> lock(httpMutex);  // called from a worker thread
        sent.push_back({method + " " + url, body, headers});
        return postResponse;
    }
    HttpResponse HttpGetWithHeaders(const std::string& url, const HttpHeaders& headers) override {
        std::lock_guard<std::mutex> lock(httpMutex);  // called from a worker thread
        headedGets.push_back({url, "", headers});
        return postResponse;
    }
    bool OpenInBrowser(const std::string& url) override {
        openedPages.push_back(url);
        return true;
    }
    bool SetActivity(const std::string& elementId, const std::string& clientId,
                     const discord::Activity& activity) override {
        activities.push_back({elementId, clientId, activity});
        return true;
    }
    void ClearActivity(const std::string& elementId) override { clearedActivities.push_back(elementId); }
    bool SetTrayMenu(const std::string& elementId, const std::vector<TrayItem>& items) override {
        trayMenus[elementId] = items;
        return true;
    }
    void RemoveTrayMenu(const std::string& elementId) override {
        trayRemoved.push_back(elementId);
        trayMenus.erase(elementId);
    }
    bool SubscribeMidi(const std::string& elementId) override {
        midiSubscribers.push_back(elementId);
        return true;
    }
    void UnsubscribeMidi(const std::string& elementId) override { midiUnsubscribed.push_back(elementId); }
    std::vector<std::string> MidiDevices() override { return {"Test keyboard"}; }
    bool PublishRemoteState(const std::string& elementId, const std::string& json) override {
        remoteStates[elementId] = json;
        return true;
    }
    void RemoveRemoteState(const std::string& elementId) override {
        remoteRemoved.push_back(elementId);
        remoteStates.erase(elementId);
    }
    bool WriteOutputText(const std::string& elementId, const std::string& name, const std::string& text,
                         std::string* error) override {
        return WriteOutputFile(outputRoot, elementId, name, text, error);
    }
    std::filesystem::path LibraryFile() override { return libraryFile; }
    std::filesystem::path ArtworkFile(uint64_t persistentId) override {
        return persistentId == 0x0123456789ABCDEFull ? libraryFile.parent_path() / "cover.jpeg" : std::filesystem::path();
    }
    std::string AskEngine(const std::string& command, std::string& failure) override {
        return engine ? engine(command, failure) : std::string();
    }
    std::filesystem::path PlaylistOwnersFile() override { return playlistOwners; }
    std::optional<OpenFileHost::File> OpenFile(const OpenFileHost::Options& options, std::string* error) override {
        std::lock_guard<std::mutex> lock(httpMutex);  // called from a worker thread
        askedTypes = options.types;
        *error = openError;
        return pickedFile;
    }
    // An empty video stands for one the host cannot read.
    std::optional<std::string> LoopFromVideo(const std::string& video, const LoopHost::Options& options,
                                            std::string* error) override {
        std::lock_guard<std::mutex> lock(httpMutex);  // called from a worker thread
        loopCalls.push_back({video, options});
        if (video.empty()) {
            *error = "no video stream";
            return std::nullopt;
        }
        return std::string("GIF89a");
    }

    void* QueryCapability(std::string_view name) override {
        if (void* found = Offer<HttpPostHost>(name, this)) return found;
        if (void* found = Offer<BrowserHost>(name, this)) return found;
        if (void* found = Offer<DiscordHost>(name, this)) return found;
        if (void* found = Offer<TrayHost>(name, this)) return found;
        if (void* found = Offer<MidiHost>(name, this)) return found;
        if (void* found = Offer<RemoteHost>(name, this)) return found;
        if (void* found = Offer<OutputFilesHost>(name, this)) return found;
        if (void* found = Offer<ArtworkHost>(name, this)) return found;
        if (void* found = Offer<LibraryHost>(name, this)) return found;
        if (void* found = Offer<PlaylistHost>(name, this)) return found;
        if (void* found = Offer<OpenFileHost>(name, this)) return found;
        if (void* found = Offer<LoopHost>(name, this)) return found;
        return FakeHost::QueryCapability(name);
    }
};

// Runs elements against a host of type H (ServiceHost, or a plain FakeHost to check the hosts without a service).
template <class H = ServiceHost>
struct ServiceFixture : ElementFixture<H> {
    std::unique_ptr<ScriptExtension> Make(const std::string& id, const std::string& main,
                                          const std::string& permissions = "") {
        return ElementFixture<H>::Make({.id = id, .permissions = permissions}, main);
    }
};

}  // namespace ampify::test
