#pragma once

// The interface trees an element gives, for the natives of Ampify.ui and of Ampify.React.

#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "../api/bridge.hpp"
#include "../base/settings_keys.hpp"
#include "../kit/kit_layout.hpp"
#include "../ui/ui_model.hpp"
#include "http.hpp"
#include "image_source.hpp"
#include "release_facts.hpp"

namespace ampify::natives {

struct UiTreeBridge : ScriptBridge {
    // Parses the tree that the element built with JSON.stringify, and checks its shape. On failure, `failure`
    // holds the exception to return. An attribute no node reads is no failure, older elements have some: the journal
    // names it once, so that a slip of the pen is not looked for on screen. The same for an image the element may not
    // show, which is taken out.
    static std::optional<Json> TreeOf(JSContext* ctx, const std::string& text, JSValue* failure) {
        std::string error;
        std::optional<Json> tree = Json::Parse(text, &error);
        if (!tree || !ValidateTree(*tree, &error)) {
            *failure = Throw(ctx, "TypeError", "interface refused: " + error);
            return std::nullopt;
        }
        ScriptExtension* ext = Owner(ctx);
        for (const std::string& name : UnknownAttributes(*tree)) NoteOnce(ext, "unknown attribute, ignored: " + name);
        const std::vector<std::string> hosts = ImageHosts(ext);
        return WithoutRefusedImages(*std::move(tree), [&](const std::string& source) {
            const std::string refusal = ImageRefusal(HostOf(ext), source, hosts);
            if (!refusal.empty()) NoteOnce(ext, "image not shown, " + refusal);
            return !refusal.empty();
        });
    }

private:
    static constexpr std::size_t kMostNotes = 20;  // for an element that makes names up as it goes
    struct Notes {
        std::set<std::string> written;
    };

    static void NoteOnce(ScriptExtension* ext, const std::string& note) {
        std::set<std::string>& written = State<Notes>(ext).written;
        if (written.size() >= kMostNotes || !written.insert(note).second) return;
        JournalOf(ext).Write("[" + ext->id() + "] ui: " + note);
    }

    // The hosts the element declares. The Marketplace shows the previews of the catalogs too: Ampify's, and the one the
    // user chose.
    static std::vector<std::string> ImageHosts(ScriptExtension* ext) {
        std::vector<std::string> hosts = ext->manifest().NetworkHosts();
        if (!IsFirstParty(ext->id())) return hosts;
        hosts.push_back(HttpsHost(std::string(kDefaultCatalogUrl)));
        hosts.push_back(HttpsHost(HostOf(ext).ReadSetting(kCatalogUrlKey).value_or("")));
        return hosts;
    }
};

}  // namespace ampify::natives
