#pragma once

#include <flutter_linux/flutter_linux.h>
#include <gio/gio.h>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>

#include <string>
#include <vector>

#include "engine/core/engine_core.h"

namespace engine {

// Initialized once on the GL thread, then owned by GTK. Capture the installed
// snapshot under sceneMutex, but never hold that lock for a live file write.
class WorkshopStore {
public:
    void Restore(EngineCore& core) {
        if (!Read(path_, original_, exists_)) return;
        writable_ = true;
        if (!Load(original_, core)) {
            damaged_ = exists_;
            std::string backup;
            bool found = false;
            if (!writable_ || !Read(path_ + ".bak", backup, found)) {
                writable_ = false;
                return;
            }
            if (found) Load(backup, core);
        }
        // Also migrate unversioned library/reference files and recover backups.
        if (writable_ && !Save(core.WorkshopState())) g_warning("Could not initialize workshop");
    }

    FlValue* Get() const {
        return fl_value_new_string(document_.c_str());
    }

    bool Save(const std::string& state, const char* patch = nullptr) {
        if (!writable_ || state.empty()) return false;
        if (!patch && state == lastState_) return true;
        g_autoptr(FlJsonMessageCodec) codec = fl_json_message_codec_new();
        g_autoptr(FlValue) installed = Decode(codec, state);
        if (!installed || !fl_value_get_length(installed)) return false;
        g_autoptr(FlValue) root = Decode(codec, document_);
        if (!root) return false;
        if (patch) {
            // Never accept installed state from a Flutter library save. Missing
            // keys are unchanged; an explicitly empty string deletes that key's data.
            g_autoptr(FlValue) updates = Decode(codec, patch);
            if (!updates) return false;
            bool any = false;
            for (auto key : {"library", "reference"}) {
                auto* value = fl_value_lookup_string(updates, key);
                if (!value) continue;
                if (fl_value_get_type(value) != FL_VALUE_TYPE_STRING) return false;
                fl_value_set_string(root, key, value);
                any = true;
            }
            if (!any) return false;
        }
        fl_value_set_string_take(root, "schemaVersion", fl_value_new_int(2));
        fl_value_set_string(root, "installed", installed);
        g_autofree gchar* encoded = fl_json_message_codec_encode(codec, root, nullptr);
        if (!encoded || !Commit(encoded)) return false;
        document_ = encoded;
        lastState_ = state;
        return true;
    }

private:
    // Leave room for an entire legacy 512 KiB document plus the installed build.
    static constexpr gsize kMaxBytes = 1024 * 1024;
    const std::string dir_ = std::string(g_get_user_data_dir()) + "/cylinderworks";
    const std::string path_ = dir_ + "/workshop.json";
    std::string document_ = R"({"library":"","reference":""})";
    std::string original_, lastState_;
    bool writable_ = false, exists_ = false, damaged_ = false;

    static FlValue* Decode(FlJsonMessageCodec* codec, const std::string& text) {
        if (text.empty() || text.size() > kMaxBytes || !g_utf8_validate(text.data(), text.size(), nullptr))
            return nullptr;
        g_autoptr(FlValue) value = fl_json_message_codec_decode(codec, text.c_str(), nullptr);
        if (!value || fl_value_get_type(value) != FL_VALUE_TYPE_MAP) return nullptr;
        return g_steal_pointer(&value);
    }

    bool Load(const std::string& text, EngineCore& core) {
        g_autoptr(FlJsonMessageCodec) codec = fl_json_message_codec_new();
        g_autoptr(FlValue) root = Decode(codec, text);
        if (!root) return false;
        auto* version = fl_value_lookup_string(root, "schemaVersion");
        if (version && (fl_value_get_type(version) != FL_VALUE_TYPE_INT ||
                        (fl_value_get_int(version) != 1 && fl_value_get_int(version) != 2))) {
            writable_ = false;  // Never downgrade a newer workshop.
            return false;
        }
        for (auto key : {"library", "reference"}) {
            auto* value = fl_value_lookup_string(root, key);
            if (!value || fl_value_get_type(value) != FL_VALUE_TYPE_STRING) return false;
        }
        // A bad installed block need not cost the user their newest saved runs.
        if (!damaged_ || document_ != original_) document_ = text;
        if (!version || fl_value_get_int(version) == 1) return true;
        auto* installed = fl_value_lookup_string(root, "installed");
        if (!installed || fl_value_get_type(installed) != FL_VALUE_TYPE_MAP) return false;
        g_autofree gchar* json = fl_json_message_codec_encode(codec, installed, nullptr);
        return json && core.RestoreWorkshopState(json);
    }

    static bool Read(const std::string& path, std::string& data, bool& exists) {
        g_autoptr(GFile) file = g_file_new_for_path(path.c_str());
        g_autoptr(GError) error = nullptr;
        g_autoptr(GFileInputStream) stream = g_file_read(file, nullptr, &error);
        exists = stream != nullptr;
        if (!stream) return g_error_matches(error, G_IO_ERROR, G_IO_ERROR_NOT_FOUND);
        std::vector<char> bytes(kMaxBytes + 1);
        gsize size = 0;
        if (!g_input_stream_read_all(G_INPUT_STREAM(stream), bytes.data(), bytes.size(), &size,
                                     nullptr, nullptr) || size > kMaxBytes) return false;
        data.assign(bytes.data(), size);
        return true;
    }

    static bool Write(const std::string& path, const std::string& data) {
#if GLIB_CHECK_VERSION(2, 66, 0)
        return g_file_set_contents_full(path.c_str(), data.data(), data.size(),
            static_cast<GFileSetContentsFlags>(G_FILE_SET_CONTENTS_CONSISTENT | G_FILE_SET_CONTENTS_DURABLE),
            0600, nullptr);
#else
        return g_file_set_contents(path.c_str(), data.data(), data.size(), nullptr);
#endif
    }

    bool Commit(const std::string& data) {
        if (data == original_) return true;
        if (data.size() > kMaxBytes || g_mkdir_with_parents(dir_.c_str(), 0700) != 0) return false;
        // The runner permits multiple instances. Compare and replace under the
        // same directory lock so a stale process cannot erase another's work.
        const int fd = open(dir_.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        if (fd < 0) return false;
        std::string current;
        bool exists = false;
        const bool ok = flock(fd, LOCK_EX | LOCK_NB) == 0 && Read(path_, current, exists) &&
            exists == exists_ && current == original_ &&
            (!exists || Write(path_ + (damaged_ ? ".corrupt" : ".bak"), current)) && Write(path_, data);
        close(fd);
        if (ok) {
            original_ = data;
            exists_ = true;
            damaged_ = false;
        }
        return ok;
    }
};

}  // namespace engine
