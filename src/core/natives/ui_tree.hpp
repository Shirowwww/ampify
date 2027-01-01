#pragma once

// The interface trees an element gives, for the natives of Ampify.ui and of Ampify.React.

#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "../api/bridge.hpp"
#include "../base/text_util.hpp"
#include "../kit/kit_layout.hpp"
#include "../ui/picture.hpp"
#include "../ui/ui_model.hpp"
#include "image_source.hpp"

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
        // The Marketplace, known as kit.run knows it, shows the previews `ampify market --json` passes on: they are
        // already kept to the catalog's hosts.
        if (IsFirstParty(ext->id()) && ext->manifest().HasPermission("kit.manage")) return tree;
        const std::vector<std::string> hosts = ext->manifest().NetworkHosts();
        return WithoutRefusedImages(*std::move(tree), [&](const std::string& source) {
            if (IsOwnPicture(ext, source)) return false;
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

    // A picture Ampify.picture drew for the element, also when the user's profile is on a network share.
    static bool IsOwnPicture(ScriptExtension* ext, const std::string& source) {
        PictureHost* painter = HostOf(ext).Capability<PictureHost>();
        return painter && Utf8ToPath(source).parent_path() == painter->PicturesFolder(ext->id());
    }
};

}  // namespace ampify::natives
