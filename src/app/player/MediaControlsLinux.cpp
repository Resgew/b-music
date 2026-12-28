#include "app/player/MediaControlsBackend.h"

#include <dlfcn.h>
#include <unistd.h>

#include <cstdint>
#include <algorithm>
#include <cmath>
#include <iterator>
#include <string>
#include <vector>

namespace MediaControls::Backend {

    namespace {
        struct Connection;
        struct Message;

        struct Iter {
            void* space[16];
        };

        using Handler = int (*)(Connection*, Message*, void*);

        struct VTable {
            void (*unregister)(Connection*, void*);
            Handler message;
            void (*pad1)(void*);
            void (*pad2)(void*);
            void (*pad3)(void*);
            void (*pad4)(void*);
        };

        constexpr int BUS_SESSION = 0;
        constexpr int METHOD_CALL = 1;
        constexpr int HANDLED = 0;
        constexpr int NOT_HANDLED = 1;
        constexpr int DATA_REMAINS = 0;
        constexpr unsigned int DO_NOT_QUEUE = 4;
        constexpr int PRIMARY_OWNER = 1;

        const char* const OBJECT_PATH = "/org/mpris/MediaPlayer2";
        const char* const ROOT = "org.mpris.MediaPlayer2";
        const char* const PLAYER = "org.mpris.MediaPlayer2.Player";
        const char* const PROPERTIES = "org.freedesktop.DBus.Properties";
        const char* const INTROSPECTABLE = "org.freedesktop.DBus.Introspectable";
        const char* const BUS_NAME = "org.mpris.MediaPlayer2.bmusic";
        const char* const NO_TRACK = "/org/mpris/MediaPlayer2/TrackList/NoTrack";

        const char* const INTROSPECTION =
                "<node>"
                "<interface name=\"org.freedesktop.DBus.Introspectable\">"
                "<method name=\"Introspect\"><arg name=\"data\" direction=\"out\" type=\"s\"/></method>"
                "</interface>"
                "<interface name=\"org.freedesktop.DBus.Properties\">"
                "<method name=\"Get\"><arg direction=\"in\" type=\"s\"/><arg direction=\"in\" type=\"s\"/>"
                "<arg direction=\"out\" type=\"v\"/></method>"
                "<method name=\"GetAll\"><arg direction=\"in\" type=\"s\"/><arg direction=\"out\" type=\"a{sv}\"/>"
                "</method>"
                "<method name=\"Set\"><arg direction=\"in\" type=\"s\"/><arg direction=\"in\" type=\"s\"/>"
                "<arg direction=\"in\" type=\"v\"/></method>"
                "<signal name=\"PropertiesChanged\"><arg type=\"s\"/><arg type=\"a{sv}\"/><arg type=\"as\"/></signal>"
                "</interface>"
                "<interface name=\"org.mpris.MediaPlayer2\">"
                "<method name=\"Raise\"/><method name=\"Quit\"/>"
                "<property name=\"CanQuit\" type=\"b\" access=\"read\"/>"
                "<property name=\"CanRaise\" type=\"b\" access=\"read\"/>"
                "<property name=\"HasTrackList\" type=\"b\" access=\"read\"/>"
                "<property name=\"Identity\" type=\"s\" access=\"read\"/>"
                "<property name=\"DesktopEntry\" type=\"s\" access=\"read\"/>"
                "<property name=\"SupportedUriSchemes\" type=\"as\" access=\"read\"/>"
                "<property name=\"SupportedMimeTypes\" type=\"as\" access=\"read\"/>"
                "</interface>"
                "<interface name=\"org.mpris.MediaPlayer2.Player\">"
                "<method name=\"Next\"/><method name=\"Previous\"/><method name=\"Pause\"/>"
                "<method name=\"PlayPause\"/><method name=\"Stop\"/><method name=\"Play\"/>"
                "<method name=\"Seek\"><arg direction=\"in\" type=\"x\"/></method>"
                "<method name=\"SetPosition\"><arg direction=\"in\" type=\"o\"/><arg direction=\"in\" type=\"x\"/>"
                "</method>"
                "<method name=\"OpenUri\"><arg direction=\"in\" type=\"s\"/></method>"
                "<signal name=\"Seeked\"><arg type=\"x\"/></signal>"
                "<property name=\"PlaybackStatus\" type=\"s\" access=\"read\"/>"
                "<property name=\"Rate\" type=\"d\" access=\"readwrite\"/>"
                "<property name=\"Metadata\" type=\"a{sv}\" access=\"read\"/>"
                "<property name=\"Volume\" type=\"d\" access=\"readwrite\"/>"
                "<property name=\"Position\" type=\"x\" access=\"read\"/>"
                "<property name=\"MinimumRate\" type=\"d\" access=\"read\"/>"
                "<property name=\"MaximumRate\" type=\"d\" access=\"read\"/>"
                "<property name=\"CanGoNext\" type=\"b\" access=\"read\"/>"
                "<property name=\"CanGoPrevious\" type=\"b\" access=\"read\"/>"
                "<property name=\"CanPlay\" type=\"b\" access=\"read\"/>"
                "<property name=\"CanPause\" type=\"b\" access=\"read\"/>"
                "<property name=\"CanSeek\" type=\"b\" access=\"read\"/>"
                "<property name=\"CanControl\" type=\"b\" access=\"read\"/>"
                "</interface>"
                "</node>";

        const char* const ROOT_NAMES[] = {"CanQuit",           "CanRaise",     "HasTrackList",
                                          "Identity",          "DesktopEntry", "SupportedUriSchemes",
                                          "SupportedMimeTypes"};
        const char* const PLAYER_NAMES[] = {"PlaybackStatus", "Rate",        "Metadata",  "Volume",        "Position",
                                            "MinimumRate",    "MaximumRate", "CanGoNext", "CanGoPrevious", "CanPlay",
                                            "CanPause",       "CanSeek",     "CanControl"};

        struct Api {
            void* library = nullptr;
            Connection* (*busGet)(int, void*) = nullptr;
            void (*exitOnDisconnect)(Connection*, std::uint32_t) = nullptr;
            int (*requestName)(Connection*, const char*, unsigned int, void*) = nullptr;
            std::uint32_t (*registerPath)(Connection*, const char*, const VTable*, void*) = nullptr;
            std::uint32_t (*readWrite)(Connection*, int) = nullptr;
            int (*dispatch)(Connection*) = nullptr;
            std::uint32_t (*send)(Connection*, Message*, std::uint32_t*) = nullptr;
            void (*closeConnection)(Connection*) = nullptr;
            void (*unrefConnection)(Connection*) = nullptr;
            int (*messageType)(Message*) = nullptr;
            const char* (*interfaceOf)(Message*) = nullptr;
            const char* (*memberOf)(Message*) = nullptr;
            Message* (*methodReturn)(Message*) = nullptr;
            Message* (*error)(Message*, const char*, const char*) = nullptr;
            Message* (*signal)(const char*, const char*, const char*) = nullptr;
            void (*unrefMessage)(Message*) = nullptr;
            std::uint32_t (*iterInit)(Message*, Iter*) = nullptr;
            int (*argType)(Iter*) = nullptr;
            void (*getBasic)(Iter*, void*) = nullptr;
            std::uint32_t (*next)(Iter*) = nullptr;
            void (*recurse)(Iter*, Iter*) = nullptr;
            void (*initAppend)(Message*, Iter*) = nullptr;
            std::uint32_t (*appendBasic)(Iter*, int, const void*) = nullptr;
            std::uint32_t (*openContainer)(Iter*, int, const char*, Iter*) = nullptr;
            std::uint32_t (*closeContainer)(Iter*, Iter*) = nullptr;
        };

        Api api;
        Connection* connection = nullptr;
        VTable table{};

        template <typename T>
        bool bind(T& slot, const char* name) {
            slot = reinterpret_cast<T>(dlsym(api.library, name));
            return slot != nullptr;
        }

        bool load() {
            if (api.library != nullptr) {
                return true;
            }
            api.library = dlopen("libdbus-1.so.3", RTLD_NOW | RTLD_LOCAL);
            if (api.library == nullptr) {
                return false;
            }
            bool ready = bind(api.busGet, "dbus_bus_get_private") &&
                    bind(api.exitOnDisconnect, "dbus_connection_set_exit_on_disconnect") &&
                    bind(api.requestName, "dbus_bus_request_name") &&
                    bind(api.registerPath, "dbus_connection_register_object_path") &&
                    bind(api.readWrite, "dbus_connection_read_write") &&
                    bind(api.dispatch, "dbus_connection_dispatch") && bind(api.send, "dbus_connection_send") &&
                    bind(api.closeConnection, "dbus_connection_close") &&
                    bind(api.unrefConnection, "dbus_connection_unref") &&
                    bind(api.messageType, "dbus_message_get_type") &&
                    bind(api.interfaceOf, "dbus_message_get_interface") &&
                    bind(api.memberOf, "dbus_message_get_member") &&
                    bind(api.methodReturn, "dbus_message_new_method_return") &&
                    bind(api.error, "dbus_message_new_error") && bind(api.signal, "dbus_message_new_signal") &&
                    bind(api.unrefMessage, "dbus_message_unref") && bind(api.iterInit, "dbus_message_iter_init") &&
                    bind(api.argType, "dbus_message_iter_get_arg_type") &&
                    bind(api.getBasic, "dbus_message_iter_get_basic") && bind(api.next, "dbus_message_iter_next") &&
                    bind(api.recurse, "dbus_message_iter_recurse") &&
                    bind(api.initAppend, "dbus_message_iter_init_append") &&
                    bind(api.appendBasic, "dbus_message_iter_append_basic") &&
                    bind(api.openContainer, "dbus_message_iter_open_container") &&
                    bind(api.closeContainer, "dbus_message_iter_close_container");
            if (!ready) {
                dlclose(api.library);
                api.library = nullptr;
            }
            return ready;
        }

        void putString(Iter* iter, const std::string& value, int type = 's') {
            const char* text = value.c_str();
            api.appendBasic(iter, type, &text);
        }

        void putBool(Iter* iter, bool value) {
            std::uint32_t flag = value ? 1 : 0;
            api.appendBasic(iter, 'b', &flag);
        }

        void putDouble(Iter* iter, double value) {
            api.appendBasic(iter, 'd', &value);
        }

        void putInt64(Iter* iter, std::int64_t value) {
            api.appendBasic(iter, 'x', &value);
        }

        void putStrings(Iter* iter, const std::vector<std::string>& values) {
            Iter array;
            api.openContainer(iter, 'a', "s", &array);
            for (const std::string& value : values) {
                putString(&array, value);
            }
            api.closeContainer(iter, &array);
        }

        std::int64_t micros(double seconds) {
            return (std::int64_t) (seconds * 1000000.0);
        }

        std::string trackPath() {
            const Track& track = shownTrack();
            if (track.id == 0 && track.title.empty()) {
                return NO_TRACK;
            }
            return (track.video ? "/org/mpris/MediaPlayer2/video/" : "/org/mpris/MediaPlayer2/track/") +
                    std::to_string(track.id > 0 ? track.id : 0);
        }

        bool hasTrack() {
            const Track& track = shownTrack();
            return track.id != 0 || !track.title.empty();
        }

        const char* statusName(Status status) {
            switch (status) {
                case Status::Playing:
                case Status::Changing: return "Playing";
                case Status::Paused: return "Paused";
                default: return "Stopped";
            }
        }

        void entry(Iter* dict, const char* key, const char* signature, auto&& write) {
            Iter item;
            api.openContainer(dict, 'e', nullptr, &item);
            putString(&item, key);
            Iter variant;
            api.openContainer(&item, 'v', signature, &variant);
            write(&variant);
            api.closeContainer(&item, &variant);
            api.closeContainer(dict, &item);
        }

        void putMetadata(Iter* iter) {
            const Track& track = shownTrack();
            Iter dict;
            api.openContainer(iter, 'a', "{sv}", &dict);
            entry(&dict, "mpris:trackid", "o", [](Iter* value) { putString(value, trackPath(), 'o'); });
            if (hasTrack()) {
                double length = shownTimeline().duration > 0.0 ? shownTimeline().duration : track.duration;
                entry(&dict, "mpris:length", "x", [length](Iter* value) { putInt64(value, micros(length)); });
                entry(&dict, "xesam:title", "s", [&track](Iter* value) { putString(value, track.title); });
                entry(&dict, "xesam:artist", "as", [&track](Iter* value) { putStrings(value, track.artists); });
                entry(&dict, "xesam:album", "s", [&track](Iter* value) { putString(value, track.album); });
                if (track.cover && !track.cover->fileUri.empty()) {
                    entry(&dict, "mpris:artUrl", "s", [&track](Iter* value) { putString(value, track.cover->fileUri); });
                }
            }
            api.closeContainer(iter, &dict);
        }

        const char* signatureOf(const std::string& name) {
            if (name == "Identity" || name == "DesktopEntry" || name == "PlaybackStatus") {
                return "s";
            }
            if (name == "SupportedUriSchemes" || name == "SupportedMimeTypes") {
                return "as";
            }
            if (name == "Rate" || name == "Volume" || name == "MinimumRate" || name == "MaximumRate") {
                return "d";
            }
            if (name == "Metadata") {
                return "a{sv}";
            }
            if (name == "Position") {
                return "x";
            }
            return "b";
        }

        bool known(const std::string& owner, const std::string& name) {
            if (owner == ROOT) {
                for (const char* item : ROOT_NAMES) {
                    if (name == item) {
                        return true;
                    }
                }
            } else if (owner == PLAYER) {
                for (const char* item : PLAYER_NAMES) {
                    if (name == item) {
                        return true;
                    }
                }
            }
            return false;
        }

        void putValue(Iter* iter, const std::string& name) {
            if (name == "CanQuit" || name == "CanRaise" || name == "HasTrackList") {
                putBool(iter, false);
            } else if (name == "Identity") {
                putString(iter, "B Music");
            } else if (name == "DesktopEntry") {
                putString(iter, "b-music");
            } else if (name == "SupportedUriSchemes" || name == "SupportedMimeTypes") {
                putStrings(iter, {});
            } else if (name == "PlaybackStatus") {
                putString(iter, statusName(shownTimeline().status));
            } else if (name == "Rate") {
                putDouble(iter, shownTimeline().rate);
            } else if (name == "Metadata") {
                putMetadata(iter);
            } else if (name == "Volume") {
                putDouble(iter, volume());
            } else if (name == "Position") {
                putInt64(iter, micros(position()));
            } else if (name == "MinimumRate") {
                putDouble(iter, 0.5);
            } else if (name == "MaximumRate") {
                putDouble(iter, 2.0);
            } else if (name == "CanControl") {
                putBool(iter, true);
            } else if (name == "CanGoNext" || name == "CanGoPrevious") {
                putBool(iter, hasTrack() && !shownTrack().video);
            } else {
                putBool(iter, hasTrack());
            }
        }

        void putVariant(Iter* iter, const std::string& name) {
            Iter variant;
            api.openContainer(iter, 'v', signatureOf(name), &variant);
            putValue(&variant, name);
            api.closeContainer(iter, &variant);
        }

        void putProperties(Iter* iter, const std::vector<std::string>& names) {
            Iter dict;
            api.openContainer(iter, 'a', "{sv}", &dict);
            for (const std::string& name : names) {
                Iter item;
                api.openContainer(&dict, 'e', nullptr, &item);
                putString(&item, name);
                putVariant(&item, name);
                api.closeContainer(&dict, &item);
            }
            api.closeContainer(iter, &dict);
        }

        std::vector<std::string> allOf(const std::string& owner) {
            std::vector<std::string> names;
            if (owner == ROOT) {
                names.assign(std::begin(ROOT_NAMES), std::end(ROOT_NAMES));
            } else if (owner == PLAYER) {
                names.assign(std::begin(PLAYER_NAMES), std::end(PLAYER_NAMES));
            }
            return names;
        }

        void deliver(Message* message) {
            if (message == nullptr) {
                return;
            }
            api.send(connection, message, nullptr);
            api.unrefMessage(message);
        }

        void changed(const std::vector<std::string>& names) {
            if (connection == nullptr) {
                return;
            }
            Message* message = api.signal(OBJECT_PATH, PROPERTIES, "PropertiesChanged");
            if (message == nullptr) {
                return;
            }
            Iter iter;
            api.initAppend(message, &iter);
            putString(&iter, PLAYER);
            putProperties(&iter, names);
            putStrings(&iter, {});
            deliver(message);
        }

        std::vector<std::string> strings(Message* message, int count) {
            std::vector<std::string> out;
            Iter iter;
            if (!api.iterInit(message, &iter)) {
                return out;
            }
            for (int i = 0; i < count; i++) {
                if (api.argType(&iter) != 's') {
                    break;
                }
                const char* text = nullptr;
                api.getBasic(&iter, &text);
                out.emplace_back(text != nullptr ? text : "");
                if (!api.next(&iter)) {
                    break;
                }
            }
            return out;
        }

        bool int64At(Message* message, int index, std::int64_t& value) {
            Iter iter;
            if (!api.iterInit(message, &iter)) {
                return false;
            }
            for (int i = 0; i < index; i++) {
                if (!api.next(&iter)) {
                    return false;
                }
            }
            if (api.argType(&iter) != 'x') {
                return false;
            }
            api.getBasic(&iter, &value);
            return true;
        }

        void setProperty(Message* message) {
            Iter iter;
            if (!api.iterInit(message, &iter)) {
                return;
            }
            std::string names[2];
            for (std::string& name : names) {
                if (api.argType(&iter) != 's') {
                    return;
                }
                const char* text = nullptr;
                api.getBasic(&iter, &text);
                name = text != nullptr ? text : "";
                api.next(&iter);
            }
            if (api.argType(&iter) != 'v') {
                return;
            }
            Iter variant;
            api.recurse(&iter, &variant);
            if (api.argType(&variant) != 'd') {
                return;
            }
            double value = 0.0;
            api.getBasic(&variant, &value);
            if (names[1] == "Rate") {
                post(Command::Rate, value);
            } else if (names[1] == "Volume") {
                post(Command::Volume, value);
            }
        }

        int handle(Connection*, Message* message, void*) {
            if (api.messageType(message) != METHOD_CALL) {
                return NOT_HANDLED;
            }
            const char* ownerText = api.interfaceOf(message);
            const char* memberText = api.memberOf(message);
            std::string owner = ownerText != nullptr ? ownerText : "";
            std::string member = memberText != nullptr ? memberText : "";
            Message* reply = nullptr;
            if (owner == INTROSPECTABLE && member == "Introspect") {
                reply = api.methodReturn(message);
                Iter iter;
                api.initAppend(reply, &iter);
                putString(&iter, INTROSPECTION);
            } else if (owner == PROPERTIES && member == "Get") {
                std::vector<std::string> args = strings(message, 2);
                if (args.size() == 2 && known(args[0], args[1])) {
                    reply = api.methodReturn(message);
                    Iter iter;
                    api.initAppend(reply, &iter);
                    putVariant(&iter, args[1]);
                } else {
                    reply = api.error(message, "org.freedesktop.DBus.Error.UnknownProperty", "Unknown property");
                }
            } else if (owner == PROPERTIES && member == "GetAll") {
                std::vector<std::string> args = strings(message, 1);
                reply = api.methodReturn(message);
                Iter iter;
                api.initAppend(reply, &iter);
                putProperties(&iter, allOf(args.empty() ? std::string() : args[0]));
            } else if (owner == PROPERTIES && member == "Set") {
                setProperty(message);
                reply = api.methodReturn(message);
            } else if (owner == ROOT) {
                reply = api.methodReturn(message);
            } else if (owner == PLAYER) {
                std::int64_t value = 0;
                if (member == "Play") {
                    post(Command::Play);
                } else if (member == "Pause") {
                    post(Command::Pause);
                } else if (member == "PlayPause") {
                    post(Command::Toggle);
                } else if (member == "Stop") {
                    post(Command::Stop);
                } else if (member == "Next") {
                    post(Command::Next);
                } else if (member == "Previous") {
                    post(Command::Previous);
                } else if (member == "Seek" && int64At(message, 0, value)) {
                    post(Command::Seek, position() + (double) value / 1000000.0);
                } else if (member == "SetPosition" && int64At(message, 1, value)) {
                    post(Command::Seek, (double) value / 1000000.0);
                }
                reply = api.methodReturn(message);
            } else {
                return NOT_HANDLED;
            }
            deliver(reply);
            return HANDLED;
        }
    }

    bool open(void*) {
        if (!load()) {
            return false;
        }
        connection = api.busGet(BUS_SESSION, nullptr);
        if (connection == nullptr) {
            return false;
        }
        api.exitOnDisconnect(connection, 0);
        if (api.requestName(connection, BUS_NAME, DO_NOT_QUEUE, nullptr) != PRIMARY_OWNER) {
            std::string spare = std::string(BUS_NAME) + ".instance" + std::to_string((long) getpid());
            api.requestName(connection, spare.c_str(), DO_NOT_QUEUE, nullptr);
        }
        table.message = &handle;
        if (!api.registerPath(connection, OBJECT_PATH, &table, nullptr)) {
            api.closeConnection(connection);
            api.unrefConnection(connection);
            connection = nullptr;
            return false;
        }
        return true;
    }

    void track(const Track&) {
        changed({"Metadata", "CanGoNext", "CanGoPrevious", "CanPlay", "CanPause", "CanSeek"});
    }

    void timeline(const Timeline&, bool seeked) {
        changed({"PlaybackStatus", "Rate", "Metadata"});
        if (seeked && connection != nullptr) {
            Message* message = api.signal(OBJECT_PATH, PLAYER, "Seeked");
            if (message != nullptr) {
                Iter iter;
                api.initAppend(message, &iter);
                putInt64(&iter, micros(position()));
                deliver(message);
            }
        }
    }

    void pump() {
        if (connection == nullptr) {
            return;
        }
        api.readWrite(connection, 0);
        while (api.dispatch(connection) == DATA_REMAINS) {
        }
    }

    void progress(const Timeline& timeline) {
        if (!connection) return;
        Message* message = api.signal("/com/canonical/Unity/LauncherEntry", "com.canonical.Unity.LauncherEntry", "Update");
        if (!message) return;
        Iter iter;
        api.initAppend(message, &iter);
        putString(&iter, "application://b-music.desktop");
        Iter dict;
        api.openContainer(&iter, 'a', "{sv}", &dict);
        bool visible = timeline.status != Status::Stopped && std::isfinite(timeline.duration) && timeline.duration > 0.0;
        double fraction = visible && std::isfinite(timeline.position)
                ? std::clamp(timeline.position / timeline.duration, 0.0, 1.0) : 0.0;
        entry(&dict, "progress-visible", "b", [visible](Iter* value) { putBool(value, visible); });
        entry(&dict, "progress", "d", [fraction](Iter* value) { putDouble(value, fraction); });
        api.closeContainer(&iter, &dict);
        deliver(message);
    }

    void close() {
        if (connection == nullptr) {
            return;
        }
        progress({});
        api.readWrite(connection, 0);
        api.closeConnection(connection);
        api.unrefConnection(connection);
        connection = nullptr;
    }
}
